package middleware

import (
	"errors"
	"math"
	"net/url"
	"strconv"
)

type TrafficUpdatePayload struct {
	Arc        int     `json:"arc"`
	Multiplier float64 `json:"multiplier"`
	GraphID    string  `json:"graph_id,omitempty"`
}

func ValidateCoordsQuery(q url.Values) error {
	if q.Get("src") != "" && q.Get("dst") != "" {
		src, err := strconv.Atoi(q.Get("src"))
		if err != nil || src < 0 {
			return errors.New("invalid src node id")
		}
		dst, err := strconv.Atoi(q.Get("dst"))
		if err != nil || dst < 0 {
			return errors.New("invalid dst node id")
		}
		return nil
	}

	checks := []struct {
		key string
		min float64
		max float64
	}{
		{"src_lat", -90, 90},
		{"src_lon", -180, 180},
		{"dst_lat", -90, 90},
		{"dst_lon", -180, 180},
	}
	for _, c := range checks {
		raw := q.Get(c.key)
		if raw == "" {
			return errors.New("missing coordinate parameter: " + c.key)
		}
		v, err := strconv.ParseFloat(raw, 64)
		if err != nil || math.IsNaN(v) || math.IsInf(v, 0) || v < c.min || v > c.max {
			return errors.New("invalid coordinate parameter: " + c.key)
		}
	}
	return nil
}

func ValidateOptionalSeconds(q url.Values, key string) error {
	raw := q.Get(key)
	if raw == "" {
		return nil
	}
	v, err := strconv.ParseFloat(raw, 64)
	if err != nil || math.IsNaN(v) || math.IsInf(v, 0) || v < 0 || v > 86400 {
		return errors.New("invalid time parameter: " + key)
	}
	return nil
}

func ValidateTrafficUpdate(p TrafficUpdatePayload) error {
	if p.Arc < 0 {
		return errors.New("arc must be >= 0")
	}
	if math.IsNaN(p.Multiplier) || math.IsInf(p.Multiplier, 0) || p.Multiplier < 0.1 || p.Multiplier > 10.0 {
		return errors.New("multiplier must be between 0.1 and 10.0")
	}
	return nil
}
