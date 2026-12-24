package traffic

import (
	"context"
	"io"
	"log/slog"
	"net/http"
	"net/http/httptest"
	"sync/atomic"
	"testing"
	"time"

	"routewise/gateway/internal/cache"
	"routewise/gateway/internal/proxy"
)

func TestBatcherCoalescesAndBumpsVersion(t *testing.T) {
	var hits atomic.Int32
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		hits.Add(1)
		w.WriteHeader(http.StatusOK)
		_, _ = w.Write([]byte(`{"status":"ok"}`))
	}))
	defer srv.Close()

	store := cache.NewMemoryStore(16)
	client := proxy.NewClient([]string{srv.URL}, "int", "adm", 2*time.Second)
	logger := slog.New(slog.NewTextHandler(io.Discard, nil))
	b := NewBatcher(time.Minute, client, store, logger)

	b.Enqueue(Update{Arc: 1, Multiplier: 2.0})
	b.Enqueue(Update{Arc: 1, Multiplier: 3.0}) // coalesces with previous update for arc 1
	b.Flush(context.Background())

	if hits.Load() != 1 {
		t.Fatalf("expected 1 coalesced flush request, got %d", hits.Load())
	}
	if store.Incr(context.Background(), "traffic_version") != 2 {
		t.Fatalf("expected traffic_version to have been incremented to 1 on flush")
	}
}
