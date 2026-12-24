package geocode

import (
	"context"
	"encoding/json"
	"fmt"
	"io"
	"net/http"
	"net/url"
	"strings"
	"time"

	"routewise/gateway/internal/cache"
)

type Suggestion struct {
	ID       string  `json:"id"`
	Name     string  `json:"name"`
	Subtitle string  `json:"subtitle"`
	Lat      float64 `json:"lat"`
	Lon      float64 `json:"lon"`
}

type Service struct {
	photonURL    string
	nominatimURL string
	cache        cache.Store
	httpClient   *http.Client
	ttl          time.Duration
}

func NewService(photonURL, nominatimURL string, store cache.Store) *Service {
	return &Service{
		photonURL:    photonURL,
		nominatimURL: nominatimURL,
		cache:        store,
		httpClient:   &http.Client{Timeout: 4500 * time.Millisecond},
		ttl:          15 * time.Minute,
	}
}

// Search queries cache first, then falls back sequentially (Photon -> Nominatim)
// to avoid amplifying load on public geocoding APIs under concurrent traffic.
func (s *Service) Search(ctx context.Context, query, lat, lon string) []Suggestion {
	q := strings.TrimSpace(query)
	if len(q) < 2 {
		return []Suggestion{}
	}
	cacheKey := "geo:" + strings.ToLower(q) + "|" + lat + "," + lon
	if s.cache != nil {
		if raw, ok := s.cache.Get(ctx, cacheKey); ok {
			var cached []Suggestion
			if json.Unmarshal(raw, &cached) == nil {
				return cached
			}
		}
	}

	results := s.queryPhoton(ctx, q, lat, lon)
	if len(results) == 0 && s.nominatimURL != "" {
		results = s.queryNominatim(ctx, q)
	}
	if len(results) > 0 && s.cache != nil {
		if encoded, err := json.Marshal(results); err == nil {
			s.cache.Set(ctx, cacheKey, encoded, s.ttl)
		}
	}
	if results == nil {
		return []Suggestion{}
	}
	return results
}

func (s *Service) queryPhoton(ctx context.Context, q, lat, lon string) []Suggestion {
	if s.photonURL == "" {
		return nil
	}
	u, err := url.Parse(s.photonURL)
	if err != nil {
		return nil
	}
	params := u.Query()
	params.Set("q", q)
	params.Set("limit", "5")
	if lat != "" && lon != "" {
		params.Set("lat", lat)
		params.Set("lon", lon)
	}
	u.RawQuery = params.Encode()

	req, err := http.NewRequestWithContext(ctx, http.MethodGet, u.String(), nil)
	if err != nil {
		return nil
	}
	req.Header.Set("User-Agent", "RouteWise-Gateway/1.0")
	req.Header.Set("Accept", "application/json")

	resp, err := s.httpClient.Do(req)
	if err != nil {
		return nil
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil
	}
	body, err := io.ReadAll(io.LimitReader(resp.Body, 512*1024))
	if err != nil {
		return nil
	}

	var parsed struct {
		Features []struct {
			Properties struct {
				OSMID   int64  `json:"osm_id"`
				Name    string `json:"name"`
				Street  string `json:"street"`
				City    string `json:"city"`
				State   string `json:"state"`
				Country string `json:"country"`
			} `json:"properties"`
			Geometry struct {
				Coordinates []float64 `json:"coordinates"`
			} `json:"geometry"`
		} `json:"features"`
	}
	if json.Unmarshal(body, &parsed) != nil {
		return nil
	}

	out := make([]Suggestion, 0, len(parsed.Features))
	for i, f := range parsed.Features {
		if len(f.Geometry.Coordinates) < 2 {
			continue
		}
		p := f.Properties
		name := p.Name
		if name == "" {
			name = p.Street
		}
		if name == "" {
			name = p.City
		}
		if name == "" {
			name = q
		}
		parts := make([]string, 0, 4)
		for _, v := range []string{p.Street, p.City, p.State, p.Country} {
			if v != "" && v != name {
				parts = append(parts, v)
			}
		}
		out = append(out, Suggestion{
			ID:       fmt.Sprintf("p-%d-%d", p.OSMID, i),
			Name:     name,
			Subtitle: strings.Join(parts, ", "),
			Lat:      f.Geometry.Coordinates[1],
			Lon:      f.Geometry.Coordinates[0],
		})
	}
	return out
}

func (s *Service) queryNominatim(ctx context.Context, q string) []Suggestion {
	u, err := url.Parse(s.nominatimURL)
	if err != nil {
		return nil
	}
	params := u.Query()
	params.Set("q", q)
	params.Set("format", "jsonv2")
	params.Set("limit", "5")
	u.RawQuery = params.Encode()

	req, err := http.NewRequestWithContext(ctx, http.MethodGet, u.String(), nil)
	if err != nil {
		return nil
	}
	req.Header.Set("User-Agent", "RouteWise-Gateway/1.0")
	req.Header.Set("Accept", "application/json")

	resp, err := s.httpClient.Do(req)
	if err != nil {
		return nil
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		return nil
	}
	body, err := io.ReadAll(io.LimitReader(resp.Body, 512*1024))
	if err != nil {
		return nil
	}

	var parsed []struct {
		PlaceID     int64  `json:"place_id"`
		Name        string `json:"name"`
		DisplayName string `json:"display_name"`
		Lat         string `json:"lat"`
		Lon         string `json:"lon"`
	}
	if json.Unmarshal(body, &parsed) != nil {
		return nil
	}

	out := make([]Suggestion, 0, len(parsed))
	for i, item := range parsed {
		var lat, lon float64
		_, _ = fmt.Sscanf(item.Lat, "%f", &lat)
		_, _ = fmt.Sscanf(item.Lon, "%f", &lon)
		name := item.Name
		if name == "" {
			name = strings.Split(item.DisplayName, ",")[0]
		}
		out = append(out, Suggestion{
			ID:       fmt.Sprintf("n-%d-%d", item.PlaceID, i),
			Name:     name,
			Subtitle: item.DisplayName,
			Lat:      lat,
			Lon:      lon,
		})
	}
	return out
}
