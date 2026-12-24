package metrics

import (
	"fmt"
	"net/http"
	"sync/atomic"
	"time"
)

var latencyBucketsMs = []int64{5, 10, 25, 50, 100, 200, 500, 1000, 2500, 5000}

type Collector struct {
	requestsTotal    atomic.Uint64
	rateLimitedTotal atomic.Uint64
	cacheHitsTotal   atomic.Uint64
	cacheMissesTotal atomic.Uint64
	upstreamErrTotal atomic.Uint64
	status502Total   atomic.Uint64
	status503Total   atomic.Uint64
	latencyCount     atomic.Uint64
	latencySumMs     atomic.Uint64
	latencyBuckets   [10]atomic.Uint64
	latencyInf       atomic.Uint64
}

func NewCollector() *Collector {
	return &Collector{}
}

func (c *Collector) IncRequest()     { c.requestsTotal.Add(1) }
func (c *Collector) IncRateLimited() { c.rateLimitedTotal.Add(1) }
func (c *Collector) IncCacheHit()    { c.cacheHitsTotal.Add(1) }
func (c *Collector) IncCacheMiss()   { c.cacheMissesTotal.Add(1) }
func (c *Collector) IncUpstreamErr() { c.upstreamErrTotal.Add(1) }

func (c *Collector) RecordStatus(code int) {
	switch code {
	case http.StatusTooManyRequests:
		c.rateLimitedTotal.Add(1)
	case http.StatusBadGateway:
		c.status502Total.Add(1)
	case http.StatusServiceUnavailable:
		c.status503Total.Add(1)
	}
}

func (c *Collector) ObserveLatency(d time.Duration) {
	ms := d.Milliseconds()
	if ms < 0 {
		ms = 0
	}
	c.latencyCount.Add(1)
	c.latencySumMs.Add(uint64(ms))
	c.latencyInf.Add(1)
	for i, bound := range latencyBucketsMs {
		if ms <= bound {
			c.latencyBuckets[i].Add(1)
		}
	}
}

type statusRecorder struct {
	http.ResponseWriter
	status int
}

func (sr *statusRecorder) WriteHeader(code int) {
	sr.status = code
	sr.ResponseWriter.WriteHeader(code)
}

func (c *Collector) Middleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		start := time.Now()
		sr := &statusRecorder{ResponseWriter: w, status: http.StatusOK}
		next.ServeHTTP(sr, r)
		c.ObserveLatency(time.Since(start))
		c.RecordStatus(sr.status)
	})
}

func (c *Collector) Handler() http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/plain; version=0.0.4; charset=utf-8")
		fmt.Fprintf(w, "# TYPE routewise_requests_total counter\nroutewise_requests_total %d\n", c.requestsTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_rate_limited_total counter\nroutewise_rate_limited_total %d\n", c.rateLimitedTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_cache_hits_total counter\nroutewise_cache_hits_total %d\n", c.cacheHitsTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_cache_misses_total counter\nroutewise_cache_misses_total %d\n", c.cacheMissesTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_upstream_errors_total counter\nroutewise_upstream_errors_total %d\n", c.upstreamErrTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_status_502_total counter\nroutewise_status_502_total %d\n", c.status502Total.Load())
		fmt.Fprintf(w, "# TYPE routewise_status_503_total counter\nroutewise_status_503_total %d\n", c.status503Total.Load())
		fmt.Fprintf(w, "# TYPE routewise_request_duration_ms histogram\n")
		for i, bound := range latencyBucketsMs {
			fmt.Fprintf(w, "routewise_request_duration_ms_bucket{le=\"%d\"} %d\n", bound, c.latencyBuckets[i].Load())
		}
		fmt.Fprintf(w, "routewise_request_duration_ms_bucket{le=\"+Inf\"} %d\n", c.latencyInf.Load())
		fmt.Fprintf(w, "routewise_request_duration_ms_sum %d\n", c.latencySumMs.Load())
		fmt.Fprintf(w, "routewise_request_duration_ms_count %d\n", c.latencyCount.Load())
	})
}
