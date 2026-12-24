package main

import (
	"flag"
	"fmt"
	"io"
	"math/rand"
	"net/http"
	"sort"
	"sync"
	"sync/atomic"
	"time"
)

func main() {
	baseURL := flag.String("url", "http://127.0.0.1:8090", "Gateway base URL")
	users := flag.Int("users", 1000, "Number of concurrent virtual users")
	duration := flag.Duration("duration", 15*time.Second, "Test duration")
	numNodes := flag.Int("nodes", 3633, "Number of nodes in loaded graph")
	thinkMs := flag.Int("think-ms", 1000, "Average think time in ms (randomized 0.5x-1.5x)")
	flag.Parse()

	transport := &http.Transport{
		MaxIdleConns:        *users * 2,
		MaxIdleConnsPerHost: *users * 2,
		IdleConnTimeout:     30 * time.Second,
	}
	client := &http.Client{
		Transport: transport,
		Timeout:   10 * time.Second,
	}

	var totalOK atomic.Int64
	var totalErr atomic.Int64
	var total429 atomic.Int64
	var total5xx atomic.Int64

	deadline := time.Now().Add(*duration)
	latencies := make([]int64, 0, 50000)
	var latMu sync.Mutex

	var wg sync.WaitGroup
	start := time.Now()
	for vu := 1; vu <= *users; vu++ {
		wg.Add(1)
		go func(id int) {
			defer wg.Done()
			rng := rand.New(rand.NewSource(time.Now().UnixNano() + int64(id)*7919))
			token := fmt.Sprintf("vu-%d", id)
			localLat := make([]int64, 0, 64)

			for time.Now().Before(deadline) {
				src := rng.Intn(*numNodes)
				dst := rng.Intn(*numNodes)
				if dst == src {
					dst = (dst + 1) % *numNodes
				}
				roll := rng.Float64()
				var target string
				if roll < 0.7 {
					dep := rng.Intn(86400)
					target = fmt.Sprintf("%s/api/route?src=%d&dst=%d&dep=%d", *baseURL, src, dst, dep)
				} else if roll < 0.9 {
					target = fmt.Sprintf("%s/api/profile?src=%d&dst=%d", *baseURL, src, dst)
				} else {
					target = fmt.Sprintf("%s/api/interval?src=%d&dst=%d&start=25200&end=36000", *baseURL, src, dst)
				}

				req, _ := http.NewRequest(http.MethodGet, target, nil)
				req.Header.Set("X-Session-Token", token)
				t0 := time.Now()
				resp, err := client.Do(req)
				elapsedUs := time.Since(t0).Microseconds()
				if err != nil {
					totalErr.Add(1)
				} else {
					_, _ = io.Copy(io.Discard, resp.Body)
					_ = resp.Body.Close()
					if resp.StatusCode == http.StatusOK {
						totalOK.Add(1)
						localLat = append(localLat, elapsedUs)
					} else {
						totalErr.Add(1)
						if resp.StatusCode == http.StatusTooManyRequests {
							total429.Add(1)
						} else if resp.StatusCode >= 500 {
							total5xx.Add(1)
						}
					}
				}

				if *thinkMs > 0 {
					sleepDur := time.Duration(float64(*thinkMs)*(0.5+rng.Float64())) * time.Millisecond
					time.Sleep(sleepDur)
				}
			}

			latMu.Lock()
			latencies = append(latencies, localLat...)
			latMu.Unlock()
		}(vu)
	}
	wg.Wait()
	elapsed := time.Since(start)

	okCount := totalOK.Load()
	errCount := totalErr.Load()
	total := okCount + errCount
	rps := float64(total) / elapsed.Seconds()

	sort.Slice(latencies, func(i, j int) bool { return latencies[i] < latencies[j] })
	pct := func(p float64) float64 {
		if len(latencies) == 0 {
			return 0
		}
		idx := int(float64(len(latencies)-1) * p)
		return float64(latencies[idx]) / 1000.0
	}

	fmt.Printf("Duration:   %v\n", elapsed.Round(time.Millisecond))
	fmt.Printf("Users:      %d\n", *users)
	fmt.Printf("Total reqs: %d (%.1f req/s)\n", total, rps)
	fmt.Printf("OK (200):   %d\n", okCount)
	fmt.Printf("Errors:     %d (429=%d, 5xx=%d)\n", errCount, total429.Load(), total5xx.Load())
	fmt.Printf("Latency ms: p50=%.2f  p95=%.2f  p99=%.2f  max=%.2f\n", pct(0.50), pct(0.95), pct(0.99), pct(1.0))
}
