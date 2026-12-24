package config

import (
	"os"
	"strconv"
	"strings"
	"time"
)

type Config struct {
	ListenAddr       string
	MetricsAddr      string
	Upstreams        []string
	InternalAPIKey   string
	AdminAPIKey      string
	AllowedOrigins   []string
	RedisAddr        string
	RedisPassword    string
	RedisDB          int
	PhotonURL        string
	NominatimURL     string
	SessionTTL       time.Duration
	MaxGraphsPerUser int
	TrafficFlushIntv time.Duration
	MaxBodyBytes     int64
	RequestTimeout   time.Duration
	TrustProxy       bool
}

func Load() Config {
	return Config{
		ListenAddr:       getEnv("GATEWAY_ADDR", ":8090"),
		MetricsAddr:      getEnv("METRICS_ADDR", "127.0.0.1:9090"),
		Upstreams:        splitCSV(getEnv("CPP_UPSTREAMS", "http://127.0.0.1:8080")),
		InternalAPIKey:   os.Getenv("INTERNAL_API_KEY"),
		AdminAPIKey:      os.Getenv("ADMIN_API_KEY"),
		AllowedOrigins:   splitCSV(getEnv("ALLOWED_ORIGINS", "http://localhost:3000")),
		RedisAddr:        os.Getenv("REDIS_ADDR"),
		RedisPassword:    os.Getenv("REDIS_PASSWORD"),
		RedisDB:          getEnvInt("REDIS_DB", 0),
		PhotonURL:        getEnv("PHOTON_URL", "https://photon.komoot.io/api/"),
		NominatimURL:     getEnv("NOMINATIM_URL", "https://nominatim.openstreetmap.org/search"),
		SessionTTL:       time.Duration(getEnvInt("SESSION_TTL_SECONDS", 1800)) * time.Second,
		MaxGraphsPerUser: getEnvInt("MAX_GRAPHS_PER_USER", 4),
		TrafficFlushIntv: time.Duration(getEnvInt("TRAFFIC_FLUSH_SECONDS", 30)) * time.Second,
		MaxBodyBytes:     int64(getEnvInt("MAX_BODY_BYTES", 10*1024*1024)),
		RequestTimeout:   time.Duration(getEnvInt("REQUEST_TIMEOUT_SECONDS", 10)) * time.Second,
		TrustProxy:       strings.EqualFold(getEnv("TRUST_PROXY", "false"), "true"),
	}
}

func getEnv(key, fallback string) string {
	if v := strings.TrimSpace(os.Getenv(key)); v != "" {
		return v
	}
	return fallback
}

func getEnvInt(key string, fallback int) int {
	if v := strings.TrimSpace(os.Getenv(key)); v != "" {
		if n, err := strconv.Atoi(v); err == nil {
			return n
		}
	}
	return fallback
}

func splitCSV(raw string) []string {
	parts := strings.Split(raw, ",")
	out := make([]string, 0, len(parts))
	for _, p := range parts {
		if s := strings.TrimSpace(p); s != "" {
			out = append(out, s)
		}
	}
	return out
}
