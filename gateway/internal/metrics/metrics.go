package metrics

import (
	"fmt"
	"net/http"
	"sync/atomic"
)

type Collector struct {
	requestsTotal    atomic.Uint64
	rateLimitedTotal atomic.Uint64
	cacheHitsTotal   atomic.Uint64
	upstreamErrTotal atomic.Uint64
}

func NewCollector() *Collector {
	return &Collector{}
}

func (c *Collector) IncRequest()     { c.requestsTotal.Add(1) }
func (c *Collector) IncRateLimited() { c.rateLimitedTotal.Add(1) }
func (c *Collector) IncCacheHit()    { c.cacheHitsTotal.Add(1) }
func (c *Collector) IncUpstreamErr() { c.upstreamErrTotal.Add(1) }

func (c *Collector) Handler() http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Content-Type", "text/plain; version=0.0.4; charset=utf-8")
		fmt.Fprintf(w, "# TYPE routewise_requests_total counter\nroutewise_requests_total %d\n", c.requestsTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_rate_limited_total counter\nroutewise_rate_limited_total %d\n", c.rateLimitedTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_cache_hits_total counter\nroutewise_cache_hits_total %d\n", c.cacheHitsTotal.Load())
		fmt.Fprintf(w, "# TYPE routewise_upstream_errors_total counter\nroutewise_upstream_errors_total %d\n", c.upstreamErrTotal.Load())
	})
}
