package geocode

import (
	"context"
	"net/http"
	"net/http/httptest"
	"sync/atomic"
	"testing"

	"routewise/gateway/internal/cache"
)

func TestSearchUsesCacheAndSequentialFallback(t *testing.T) {
	var photonHits atomic.Int32
	var nomHits atomic.Int32

	photon := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		photonHits.Add(1)
		w.WriteHeader(http.StatusTooManyRequests)
	}))
	defer photon.Close()

	nominatim := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		nomHits.Add(1)
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(`[{"place_id":1,"name":"MG Road","display_name":"MG Road, Bengaluru","lat":"12.975","lon":"77.606"}]`))
	}))
	defer nominatim.Close()

	svc := NewService(photon.URL, nominatim.URL, cache.NewMemoryStore(16))

	res1 := svc.Search(context.Background(), "MG Road", "", "")
	if len(res1) != 1 || res1[0].Name != "MG Road" {
		t.Fatalf("unexpected first result: %+v", res1)
	}
	// Second call must hit cache without calling Photon or Nominatim again.
	res2 := svc.Search(context.Background(), "MG Road", "", "")
	if len(res2) != 1 || photonHits.Load() != 1 || nomHits.Load() != 1 {
		t.Fatalf("expected cache hit; photon=%d nominatim=%d", photonHits.Load(), nomHits.Load())
	}
}
