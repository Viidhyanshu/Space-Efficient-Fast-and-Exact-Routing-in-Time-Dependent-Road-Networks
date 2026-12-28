package main

import (
	"context"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log/slog"
	"net/http"
	"os"
	"os/signal"
	"strconv"
	"strings"
	"sync/atomic"
	"syscall"
	"time"

	"routewise/gateway/internal/cache"
	"routewise/gateway/internal/config"
	"routewise/gateway/internal/geocode"
	"routewise/gateway/internal/metrics"
	"routewise/gateway/internal/middleware"
	"routewise/gateway/internal/proxy"
	"routewise/gateway/internal/session"
	"routewise/gateway/internal/traffic"
)

func main() {
	logger := slog.New(slog.NewJSONHandler(os.Stdout, &slog.HandlerOptions{Level: slog.LevelInfo}))
	slog.SetDefault(logger)

	loadDotEnvIfPresent(".env", "../backend/.env")
	cfg := config.Load()

	var store cache.Store
	if cfg.RedisAddr != "" {
		store = cache.NewRedisStore(cfg.RedisAddr, cfg.RedisPassword, cfg.RedisDB, 2000)
		logger.Info("using Redis cache with in-memory fallback", "redis_addr", cfg.RedisAddr)
	} else {
		store = cache.NewMemoryStore(2000)
		logger.Info("using bounded in-memory LRU cache")
	}

	upstream := proxy.NewClient(cfg.Upstreams, cfg.InternalAPIKey, cfg.AdminAPIKey, cfg.RequestTimeout)
	sessions := session.NewStore(cfg.SessionTTL, cfg.MaxGraphsPerUser)
	sessions.SetBackingStore(store)
	geocoder := geocode.NewService(cfg.PhotonURL, cfg.NominatimURL, store)
	batcher := traffic.NewBatcher(cfg.TrafficFlushIntv, upstream, store, logger)
	collector := metrics.NewCollector()

	ctx, stop := signal.NotifyContext(context.Background(), syscall.SIGINT, syscall.SIGTERM)
	defer stop()
	go batcher.Run(ctx)

	var trafficVersion atomic.Int64
	refreshTrafficVersion := func(c context.Context) {
		if raw, ok := store.Get(c, "traffic_version"); ok {
			if n, err := strconv.ParseInt(string(raw), 10, 64); err == nil {
				trafficVersion.Store(n)
			}
		}
	}
	refreshTrafficVersion(ctx)
	go func() {
		ticker := time.NewTicker(2 * time.Second)
		defer ticker.Stop()
		for {
			select {
			case <-ctx.Done():
				return
			case <-ticker.C:
				refreshTrafficVersion(ctx)
			}
		}
	}()

	routeLimiter := middleware.NewRateLimiter(30, 60)
	profileLimiter := middleware.NewRateLimiter(5, 10)
	routeLimiter.SetTrustProxy(cfg.TrustProxy)
	profileLimiter.SetTrustProxy(cfg.TrustProxy)
	adminAuth := middleware.RequireAdmin(cfg.AdminAPIKey)

	mux := http.NewServeMux()

	mux.HandleFunc("GET /api/health", func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		writeJSON(w, http.StatusOK, map[string]any{
			"status":            "ok",
			"service":           "routewise-gateway",
			"healthy_upstreams": upstream.HealthyCount(),
		})
	})

	mux.HandleFunc("GET /api/stats", func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		q := r.URL.Query()
		gid, targetUpstream, err := resolveGraphToken(sessions, r, q.Get("graph_id"), cfg.TrustProxy)
		if err != nil {
			writeSessionError(w, err)
			return
		}
		if gid != "" {
			q.Set("graph_id", gid)
		} else {
			q.Del("graph_id")
		}
		forwardAndWrite(r.Context(), w, upstream, collector, targetUpstream, http.MethodGet, "/api/stats", q, nil, "", false)
	})

	mux.HandleFunc("GET /api/graph", func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		q := r.URL.Query()
		gid, targetUpstream, err := resolveGraphToken(sessions, r, q.Get("graph_id"), cfg.TrustProxy)
		if err != nil {
			writeSessionError(w, err)
			return
		}
		if gid != "" {
			q.Set("graph_id", gid)
		} else {
			q.Del("graph_id")
		}
		forwardAndWrite(r.Context(), w, upstream, collector, targetUpstream, http.MethodGet, "/api/graph", q, nil, "", false)
	})

	mux.Handle("GET /api/route", routeLimiter.Wrap(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		q := r.URL.Query()
		if err := middleware.ValidateCoordsQuery(q); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		if err := middleware.ValidateOptionalSeconds(q, "dep"); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		gid, targetUpstream, err := resolveGraphToken(sessions, r, q.Get("graph_id"), cfg.TrustProxy)
		if err != nil {
			writeSessionError(w, err)
			return
		}
		if gid != "" {
			q.Set("graph_id", gid)
		} else {
			q.Del("graph_id")
		}
		// Force compare=0 on production route queries to avoid running baseline Dijkstra.
		q.Set("compare", "0")

		cacheKey := routeCacheKey(trafficVersion.Load(), "route", q)
		if cached, ok := store.Get(r.Context(), cacheKey); ok {
			collector.IncCacheHit()
			w.Header().Set("Content-Type", "application/json")
			w.WriteHeader(http.StatusOK)
			_, _ = w.Write(cached)
			return
		}
		collector.IncCacheMiss()
		resp, err := upstream.ForwardTo(r.Context(), targetUpstream, http.MethodGet, "/api/route", q, nil, "", false)
		if err != nil {
			collector.IncUpstreamErr()
			writeJSON(w, http.StatusBadGateway, map[string]string{"error": "routing backend unavailable"})
			return
		}
		if resp.StatusCode == http.StatusOK {
			store.Set(r.Context(), cacheKey, resp.Body, 2*time.Minute)
		}
		w.Header().Set("Content-Type", resp.ContentType)
		w.WriteHeader(resp.StatusCode)
		_, _ = w.Write(resp.Body)
	})))

	mux.Handle("GET /api/profile", profileLimiter.Wrap(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		q := r.URL.Query()
		if err := middleware.ValidateCoordsQuery(q); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		gid, targetUpstream, err := resolveGraphToken(sessions, r, q.Get("graph_id"), cfg.TrustProxy)
		if err != nil {
			writeSessionError(w, err)
			return
		}
		if gid != "" {
			q.Set("graph_id", gid)
		} else {
			q.Del("graph_id")
		}
		cacheKey := routeCacheKey(trafficVersion.Load(), "profile", q)
		if cached, ok := store.Get(r.Context(), cacheKey); ok {
			collector.IncCacheHit()
			w.Header().Set("Content-Type", "application/json")
			w.WriteHeader(http.StatusOK)
			_, _ = w.Write(cached)
			return
		}
		collector.IncCacheMiss()
		resp, err := upstream.ForwardTo(r.Context(), targetUpstream, http.MethodGet, "/api/profile", q, nil, "", false)
		if err != nil {
			collector.IncUpstreamErr()
			writeJSON(w, http.StatusBadGateway, map[string]string{"error": "routing backend unavailable"})
			return
		}
		if resp.StatusCode == http.StatusOK {
			store.Set(r.Context(), cacheKey, resp.Body, 5*time.Minute)
		}
		w.Header().Set("Content-Type", resp.ContentType)
		w.WriteHeader(resp.StatusCode)
		_, _ = w.Write(resp.Body)
	})))

	mux.Handle("GET /api/interval", profileLimiter.Wrap(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		q := r.URL.Query()
		if err := middleware.ValidateCoordsQuery(q); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		if err := middleware.ValidateOptionalSeconds(q, "start"); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		if err := middleware.ValidateOptionalSeconds(q, "end"); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		gid, targetUpstream, err := resolveGraphToken(sessions, r, q.Get("graph_id"), cfg.TrustProxy)
		if err != nil {
			writeSessionError(w, err)
			return
		}
		if gid != "" {
			q.Set("graph_id", gid)
		} else {
			q.Del("graph_id")
		}
		cacheKey := routeCacheKey(trafficVersion.Load(), "interval", q)
		if cached, ok := store.Get(r.Context(), cacheKey); ok {
			collector.IncCacheHit()
			w.Header().Set("Content-Type", "application/json")
			w.WriteHeader(http.StatusOK)
			_, _ = w.Write(cached)
			return
		}
		collector.IncCacheMiss()
		resp, err := upstream.ForwardTo(r.Context(), targetUpstream, http.MethodGet, "/api/interval", q, nil, "", false)
		if err != nil {
			collector.IncUpstreamErr()
			writeJSON(w, http.StatusBadGateway, map[string]string{"error": "routing backend unavailable"})
			return
		}
		if resp.StatusCode == http.StatusOK {
			store.Set(r.Context(), cacheKey, resp.Body, 5*time.Minute)
		}
		w.Header().Set("Content-Type", resp.ContentType)
		w.WriteHeader(resp.StatusCode)
		_, _ = w.Write(resp.Body)
	})))

	mux.Handle("GET /api/geocode", routeLimiter.Wrap(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		q := r.URL.Query()
		results := geocoder.Search(r.Context(), q.Get("q"), q.Get("lat"), q.Get("lon"))
		writeJSON(w, http.StatusOK, map[string]any{"results": results})
	})))

	mux.Handle("POST /api/traffic/update", adminAuth(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		r.Body = http.MaxBytesReader(w, r.Body, 64*1024)
		var payload middleware.TrafficUpdatePayload
		if err := json.NewDecoder(r.Body).Decode(&payload); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": "invalid JSON body"})
			return
		}
		if err := middleware.ValidateTrafficUpdate(payload); err != nil {
			writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
			return
		}
		pending := batcher.Enqueue(traffic.Update{
			Arc:        payload.Arc,
			Multiplier: payload.Multiplier,
			GraphID:    payload.GraphID,
		})
		writeJSON(w, http.StatusAccepted, map[string]any{
			"status":  "queued",
			"pending": pending,
		})
	})))

	mux.Handle("POST /api/graph/load", adminAuth(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		collector.IncRequest()
		r.Body = http.MaxBytesReader(w, r.Body, cfg.MaxBodyBytes)
		body, err := io.ReadAll(r.Body)
		if err != nil {
			writeJSON(w, http.StatusRequestEntityTooLarge, map[string]string{"error": "payload too large"})
			return
		}
		resp, err := upstream.Forward(r.Context(), http.MethodPost, "/api/graph/load", nil, body, "text/plain", true)
		if err != nil {
			collector.IncUpstreamErr()
			writeJSON(w, http.StatusBadGateway, map[string]string{"error": "routing backend unavailable"})
			return
		}
		if resp.StatusCode == http.StatusOK {
			var parsed map[string]any
			if json.Unmarshal(resp.Body, &parsed) == nil {
				if rawID, ok := parsed["graph_id"].(string); ok && rawID != "" {
					owner := sessionOwner(r, cfg.TrustProxy)
					if tok, tokErr := sessions.IssueWithUpstream(owner, rawID, resp.Upstream); tokErr == nil {
						parsed["graph_id"] = tok
						writeJSON(w, http.StatusOK, parsed)
						return
					} else if errors.Is(tokErr, session.ErrQuota) {
						writeJSON(w, http.StatusTooManyRequests, map[string]string{"error": tokErr.Error()})
						return
					}
				}
			}
		}
		w.Header().Set("Content-Type", resp.ContentType)
		w.WriteHeader(resp.StatusCode)
		_, _ = w.Write(resp.Body)
	})))

	handler := middleware.Recover(logger)(
		middleware.SecurityHeaders(
			middleware.CORS(cfg.AllowedOrigins)(collector.Middleware(mux)),
		),
	)

	metricsMux := http.NewServeMux()
	metricsMux.Handle("GET /metrics", collector.Handler())
	metricsSrv := &http.Server{
		Addr:              cfg.MetricsAddr,
		Handler:           metricsMux,
		ReadHeaderTimeout: 3 * time.Second,
	}
	go func() {
		logger.Info("metrics server listening", "addr", cfg.MetricsAddr)
		if err := metricsSrv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
			logger.Warn("metrics server stopped", "error", err)
		}
	}()

	srv := &http.Server{
		Addr:              cfg.ListenAddr,
		Handler:           handler,
		ReadHeaderTimeout: 5 * time.Second,
		ReadTimeout:       15 * time.Second,
		WriteTimeout:      20 * time.Second,
		IdleTimeout:       60 * time.Second,
		MaxHeaderBytes:    64 << 10,
	}

	go func() {
		logger.Info("starting RouteWise Go gateway", "addr", cfg.ListenAddr, "upstreams", cfg.Upstreams)
		if err := srv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
			logger.Error("gateway server failed", "error", err)
			os.Exit(1)
		}
	}()

	<-ctx.Done()
	logger.Info("shutting down gateway gracefully")
	shutdownCtx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	_ = metricsSrv.Shutdown(shutdownCtx)
	if err := srv.Shutdown(shutdownCtx); err != nil {
		logger.Error("graceful shutdown error", "error", err)
	}
}

func sessionOwner(r *http.Request, trustProxy bool) string {
	if tok := r.Header.Get("X-Session-Token"); tok != "" {
		return "sess:" + tok
	}
	return "ip:" + middleware.ClientIP(r, trustProxy)
}

func resolveGraphToken(s *session.Store, r *http.Request, token string, trustProxy bool) (string, string, error) {
	if token == "" {
		return "", "", nil
	}
	return s.ResolveWithUpstream(sessionOwner(r, trustProxy), token)
}

func routeCacheKey(version int64, prefix string, q interface{ Encode() string }) string {
	return fmt.Sprintf("%s:v%d:%s", prefix, version, q.Encode())
}

func forwardAndWrite(ctx context.Context, w http.ResponseWriter, upstream *proxy.Client, collector *metrics.Collector, targetUpstream, method, path string, q map[string][]string, body []byte, contentType string, asAdmin bool) {
	resp, err := upstream.ForwardTo(ctx, targetUpstream, method, path, q, body, contentType, asAdmin)
	if err != nil {
		collector.IncUpstreamErr()
		writeJSON(w, http.StatusBadGateway, map[string]string{"error": "routing backend unavailable"})
		return
	}
	w.Header().Set("Content-Type", resp.ContentType)
	w.WriteHeader(resp.StatusCode)
	_, _ = w.Write(resp.Body)
}

func writeSessionError(w http.ResponseWriter, err error) {
	if errors.Is(err, session.ErrForbidden) {
		writeJSON(w, http.StatusForbidden, map[string]string{"error": err.Error()})
		return
	}
	writeJSON(w, http.StatusNotFound, map[string]string{"error": err.Error()})
}

func writeJSON(w http.ResponseWriter, status int, payload any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(payload)
}

func loadDotEnvIfPresent(paths ...string) {
	for _, p := range paths {
		data, err := os.ReadFile(p)
		if err != nil {
			continue
		}
		for _, line := range strings.Split(string(data), "\n") {
			line = strings.TrimSpace(line)
			if line == "" || strings.HasPrefix(line, "#") {
				continue
			}
			line = strings.TrimPrefix(line, "export ")
			key, val, ok := strings.Cut(line, "=")
			if !ok {
				continue
			}
			key = strings.TrimSpace(key)
			val = strings.Trim(strings.TrimSpace(val), `"'`)
			if key == "" {
				continue
			}
			if _, exists := os.LookupEnv(key); !exists {
				_ = os.Setenv(key, val)
			}
		}
		return
	}
}
