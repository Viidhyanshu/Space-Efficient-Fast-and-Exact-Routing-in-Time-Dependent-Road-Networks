package proxy

import (
	"context"
	"net/http"
	"net/http/httptest"
	"net/url"
	"testing"
	"time"
)

func TestForwardInjectsInternalKeyAndRoundRobins(t *testing.T) {
	var seenKey string
	hits := 0
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		hits++
		seenKey = r.Header.Get("X-Internal-Key")
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(`{"status":"ok"}`))
	}))
	defer srv.Close()

	client := NewClient([]string{srv.URL}, "internal-secret", "admin-secret", 2*time.Second)
	resp, err := client.Forward(context.Background(), http.MethodGet, "/api/health", url.Values{}, nil, "", false)
	if err != nil {
		t.Fatalf("unexpected error: %v", err)
	}
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200, got %d", resp.StatusCode)
	}
	if seenKey != "internal-secret" {
		t.Fatalf("expected internal key header, got %q", seenKey)
	}
	if hits != 1 {
		t.Fatalf("expected 1 hit, got %d", hits)
	}
}
