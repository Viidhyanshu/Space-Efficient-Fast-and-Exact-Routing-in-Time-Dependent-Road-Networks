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

	applied := 0
	for k, mult := range batch {
		q := url.Values{}
		if k.graphID != "" {
			q.Set("graph_id", k.graphID)
		}
		payload, _ := json.Marshal(map[string]any{
			"arc":        k.arc,
			"multiplier": mult,
		})
		resp, err := b.upstream.Forward(ctx, http.MethodPost, "/api/traffic/update", q, payload, "application/json", true)
		if err != nil || resp.StatusCode >= 400 {
			b.logger.Warn("traffic flush failed", "arc", k.arc, "graph_id", k.graphID, "error", err)
			continue
		}
		applied++
	}
	if applied > 0 && b.cache != nil {
		ver := b.cache.Incr(ctx, "traffic_version")
		b.logger.Info("traffic batch flushed", "applied", applied, "traffic_version", ver)
	}
}
