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
	urls := b.upstream.UpstreamURLs()
	failedToRequeue := make([]Update, 0)

	for graphID, items := range grouped {
		q := url.Values{}
		if graphID != "" {
			q.Set("graph_id", graphID)
		}
		payload, _ := json.Marshal(map[string]any{
			"updates": items,
		})

		succeeded := 0
		for _, targetURL := range urls {
			if b.sendWithRetry(ctx, targetURL, q, payload, graphID) {
				succeeded++
			}
		}
		if succeeded > 0 {
			applied += len(items)
		} else {
			for _, it := range items {
				failedToRequeue = append(failedToRequeue, Update{
					Arc:        it.Arc,
					Multiplier: it.Multiplier,
					GraphID:    graphID,
				})
			}
		}
	}

	if len(failedToRequeue) > 0 {
		b.mu.Lock()
		for _, u := range failedToRequeue {
			k := updateKey{graphID: u.GraphID, arc: u.Arc}
			if _, exists := b.pending[k]; !exists {
				b.pending[k] = u.Multiplier
			}
		}
		b.mu.Unlock()
	}

	if applied > 0 && b.cache != nil {
		ver := b.cache.Incr(ctx, "traffic_version")
		b.logger.Info("traffic batch flushed", "applied", applied, "traffic_version", ver)
	}
}

func (b *Batcher) sendWithRetry(ctx context.Context, targetURL string, q url.Values, payload []byte, graphID string) bool {
	const maxAttempts = 3
	for attempt := 0; attempt < maxAttempts; attempt++ {
		resp, err := b.upstream.ForwardTo(ctx, targetURL, http.MethodPost, "/api/traffic/batch", q, payload, "application/json", true)
		if err == nil && resp.StatusCode < 400 {
			return true
		}
		if resp != nil && resp.StatusCode >= 400 && resp.StatusCode < 500 {
			b.logger.Warn("traffic batch rejected", "upstream", targetURL, "graph_id", graphID, "status", resp.StatusCode)
			return false
		}
		if attempt+1 < maxAttempts {
			select {
			case <-ctx.Done():
				return false
			case <-time.After(time.Duration(attempt+1) * 150 * time.Millisecond):
			}
		} else {
			b.logger.Warn("traffic batch failed after retries", "upstream", targetURL, "graph_id", graphID, "error", err)
		}
	}
	return false
}
