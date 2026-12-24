package middleware

import (
	"math"
	"net/http"
	"net/http/httptest"
	"net/url"
	"testing"
)

func TestRateLimiterBlocksBurstOverflow(t *testing.T) {
	rl := NewRateLimiter(1, 2)
	h := rl.Wrap(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
	}))

	for i := 0; i < 2; i++ {
		req := httptest.NewRequest(http.MethodGet, "/api/route", nil)
		req.RemoteAddr = "127.0.0.1:1234"
		rec := httptest.NewRecorder()
		h.ServeHTTP(rec, req)
		if rec.Code != http.StatusOK {
			t.Fatalf("request %d: expected 200, got %d", i, rec.Code)
		}
	}

	req := httptest.NewRequest(http.MethodGet, "/api/route", nil)
	req.RemoteAddr = "127.0.0.1:1234"
	rec := httptest.NewRecorder()
	h.ServeHTTP(rec, req)
	if rec.Code != http.StatusTooManyRequests {
		t.Fatalf("expected 429, got %d", rec.Code)
	}
}

func TestValidateCoordsAndTraffic(t *testing.T) {
	valid := url.Values{
		"src_lat": {"12.97"},
		"src_lon": {"77.59"},
		"dst_lat": {"12.98"},
		"dst_lon": {"77.60"},
	}
	if err := ValidateCoordsQuery(valid); err != nil {
		t.Fatalf("unexpected error for valid coords: %v", err)
	}

	invalid := url.Values{
		"src_lat": {"95.0"},
		"src_lon": {"77.59"},
		"dst_lat": {"12.98"},
		"dst_lon": {"77.60"},
	}
	if err := ValidateCoordsQuery(invalid); err == nil {
		t.Fatalf("expected error for out-of-range latitude")
	}

	if err := ValidateTrafficUpdate(TrafficUpdatePayload{Arc: 0, Multiplier: 2.5}); err != nil {
		t.Fatalf("unexpected error for valid traffic update: %v", err)
	}
	if err := ValidateTrafficUpdate(TrafficUpdatePayload{Arc: 0, Multiplier: math.NaN()}); err == nil {
		t.Fatalf("expected error for NaN multiplier")
	}
	if err := ValidateTrafficUpdate(TrafficUpdatePayload{Arc: -1, Multiplier: 2.0}); err == nil {
		t.Fatalf("expected error for negative arc")
	}
}

func TestRequireAdminAndSecurityHeaders(t *testing.T) {
	protected := SecurityHeaders(RequireAdmin("secret")(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.WriteHeader(http.StatusOK)
	})))

	req := httptest.NewRequest(http.MethodPost, "/api/traffic/update", nil)
	rec := httptest.NewRecorder()
	protected.ServeHTTP(rec, req)
	if rec.Code != http.StatusUnauthorized {
		t.Fatalf("expected 401 without key, got %d", rec.Code)
	}
	if rec.Header().Get("X-Content-Type-Options") != "nosniff" {
		t.Fatalf("missing X-Content-Type-Options header")
	}

	req2 := httptest.NewRequest(http.MethodPost, "/api/traffic/update", nil)
	req2.Header.Set("X-API-Key", "secret")
	rec2 := httptest.NewRecorder()
	protected.ServeHTTP(rec2, req2)
	if rec2.Code != http.StatusOK {
		t.Fatalf("expected 200 with valid key, got %d", rec2.Code)
	}
}
