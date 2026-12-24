package traffic

import (
	"context"
	"encoding/json"
	"log/slog"
	"net/http"
	"net/url"
	"sync"
	"time"

	"routewise/gateway/internal/cache"
	"routewise/gateway/internal/proxy"
)

type Update struct {
	Arc        int
	Multiplier float64
	GraphID    string
}

type updateKey struct {
	graphID string
	arc     int
}

// Batcher coalesces live traffic updates and flushes them periodically to C++ workers
// so concurrent routing reads are never stalled by per-request CCH re-customization.
type Batcher struct {
	mu       sync.Mutex
	pending  map[updateKey]float64
	interval time.Duration
	upstream *proxy.Client
	cache    cache.Store
	logger   *slog.Logger
}

func NewBatcher(interval time.Duration, upstream *proxy.Client, store cache.Store, logger *slog.Logger) *Batcher {
	if interval <= 0 {
		interval = 30 * time.Second
	}
	return &Batcher{
		pending:  make(map[updateKey]float64),
		interval: interval,
		upstream: upstream,
		cache:    store,
		logger:   logger,
	}
}

func (b *Batcher) Enqueue(u Update) int {
	b.mu.Lock()
	defer b.mu.Unlock()
	b.pending[updateKey{graphID: u.GraphID, arc: u.Arc}] = u.Multiplier
	return len(b.pending)
}

func (b *Batcher) Run(ctx context.Context) {
	ticker := time.NewTicker(b.interval)
	defer ticker.Stop()
	for {
		select {
		case <-ctx.Done():
			b.Flush(context.Background())
			return
		case <-ticker.C:
			b.Flush(ctx)
		}
	}
}

func (b *Batcher) Flush(ctx context.Context) {
	b.mu.Lock()
	if len(b.pending) == 0 {
		b.mu.Unlock()
		return
	}
	batch := b.pending
	b.pending = make(map[updateKey]float64)
	b.mu.Unlock()

	type item struct {
		Arc        int     `json:"arc"`
		Multiplier float64 `json:"multiplier"`
	}
	grouped := make(map[string][]item)
	for k, mult := range batch {
		grouped[k.graphID] = append(grouped[k.graphID], item{Arc: k.arc, Multiplier: mult})
	}

	applied := 0
	for graphID, items := range grouped {
		q := url.Values{}
		if graphID != "" {
			q.Set("graph_id", graphID)
		}
		payload, _ := json.Marshal(map[string]any{
			"updates": items,
		})
		resps, err := b.upstream.ForwardAll(ctx, http.MethodPost, "/api/traffic/batch", q, payload, "application/json", true)
		if err != nil {
			b.logger.Warn("traffic batch flush had upstream error", "graph_id", graphID, "count", len(items), "error", err)
		}
		ok := false
		for _, resp := range resps {
			if resp.StatusCode < 400 {
				ok = true
			} else {
				b.logger.Warn("traffic batch rejected", "upstream", resp.Upstream, "graph_id", graphID, "status", resp.StatusCode)
			}
		}
		if ok {
			applied += len(items)
		}
	}
	if applied > 0 && b.cache != nil {
		ver := b.cache.Incr(ctx, "traffic_version")
		b.logger.Info("traffic batch flushed", "applied", applied, "traffic_version", ver)
	}
}
