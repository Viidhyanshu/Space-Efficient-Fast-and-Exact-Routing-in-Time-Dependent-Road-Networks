package proxy

import (
	"bytes"
	"context"
	"errors"
	"io"
	"net"
	"net/http"
	"net/url"
	"strings"
	"sync"
	"sync/atomic"
	"time"
)

var (
	ErrNoHealthyUpstream = errors.New("no healthy routing upstream available")
	ErrUpstreamFailed    = errors.New("routing upstream request failed")
)

type upstreamNode struct {
	baseURL       string
	mu            sync.Mutex
	failures      int
	openUntil     time.Time
	failThreshold int
	cooldown      time.Duration
}

func (u *upstreamNode) isHealthy(now time.Time) bool {
	u.mu.Lock()
	defer u.mu.Unlock()
	if u.failures < u.failThreshold {
		return true
	}
	return !now.Before(u.openUntil)
}

func (u *upstreamNode) recordSuccess() {
	u.mu.Lock()
	defer u.mu.Unlock()
	u.failures = 0
	u.openUntil = time.Time{}
}

func (u *upstreamNode) recordFailure(now time.Time) {
	u.mu.Lock()
	defer u.mu.Unlock()
	u.failures++
	if u.failures >= u.failThreshold {
		u.openUntil = now.Add(u.cooldown)
	}
}

type Response struct {
	StatusCode  int
	ContentType string
	Body        []byte
	Upstream    string
}

type Client struct {
	nodes       []*upstreamNode
	rr          atomic.Uint64
	httpClient  *http.Client
	internalKey string
	adminKey    string
	timeout     time.Duration
}

func NewClient(upstreams []string, internalKey, adminKey string, timeout time.Duration) *Client {
	if timeout <= 0 {
		timeout = 10 * time.Second
	}
	nodes := make([]*upstreamNode, 0, len(upstreams))
	for _, raw := range upstreams {
		trimmed := strings.TrimRight(strings.TrimSpace(raw), "/")
		if trimmed == "" {
			continue
		}
		nodes = append(nodes, &upstreamNode{
			baseURL:       trimmed,
			failThreshold: 3,
			cooldown:      15 * time.Second,
		})
	}
	transport := &http.Transport{
		DialContext: (&net.Dialer{
			Timeout:   3 * time.Second,
			KeepAlive: 30 * time.Second,
		}).DialContext,
		MaxIdleConns:          256,
		MaxIdleConnsPerHost:   64,
		IdleConnTimeout:       60 * time.Second,
		ResponseHeaderTimeout: timeout,
	}
	return &Client{
		nodes: nodes,
		httpClient: &http.Client{
			Transport: transport,
		},
		internalKey: internalKey,
		adminKey:    adminKey,
		timeout:     timeout,
	}
}

func (c *Client) pickNode() (*upstreamNode, error) {
	if len(c.nodes) == 0 {
		return nil, ErrNoHealthyUpstream
	}
	now := time.Now()
	start := c.rr.Add(1) - 1
	for i := 0; i < len(c.nodes); i++ {
		idx := (int(start) + i) % len(c.nodes)
		if c.nodes[idx].isHealthy(now) {
			return c.nodes[idx], nil
		}
	}
	return nil, ErrNoHealthyUpstream
}

func (c *Client) Forward(ctx context.Context, method, path string, query url.Values, body []byte, contentType string, asAdmin bool) (*Response, error) {
	node, err := c.pickNode()
	if err != nil {
		return nil, err
	}

	reqCtx, cancel := context.WithTimeout(ctx, c.timeout)
	defer cancel()

	target := node.baseURL + path
	if len(query) > 0 {
		target += "?" + query.Encode()
	}

	var reader io.Reader
	if len(body) > 0 {
		reader = bytes.NewReader(body)
	}
	req, err := http.NewRequestWithContext(reqCtx, method, target, reader)
	if err != nil {
		return nil, err
	}
	if contentType != "" {
		req.Header.Set("Content-Type", contentType)
	}
	if c.internalKey != "" {
		req.Header.Set("X-Internal-Key", c.internalKey)
	}
	if asAdmin && c.adminKey != "" {
		req.Header.Set("X-API-Key", c.adminKey)
	}

	resp, err := c.httpClient.Do(req)
	if err != nil {
		node.recordFailure(time.Now())
		return nil, err
	}
	defer resp.Body.Close()

	respBody, err := io.ReadAll(io.LimitReader(resp.Body, 16*1024*1024))
	if err != nil {
		node.recordFailure(time.Now())
		return nil, err
	}

	if resp.StatusCode >= 500 {
		node.recordFailure(time.Now())
	} else {
		node.recordSuccess()
	}

	ct := resp.Header.Get("Content-Type")
	if ct == "" {
		ct = "application/json"
	}
	return &Response{
		StatusCode:  resp.StatusCode,
		ContentType: ct,
		Body:        respBody,
		Upstream:    node.baseURL,
	}, nil
}

func (c *Client) ForwardAll(ctx context.Context, method, path string, query url.Values, body []byte, contentType string, asAdmin bool) ([]*Response, error) {
	if len(c.nodes) == 0 {
		return nil, ErrNoHealthyUpstream
	}
	resps := make([]*Response, 0, len(c.nodes))
	var firstErr error
	for _, node := range c.nodes {
		reqCtx, cancel := context.WithTimeout(ctx, c.timeout)
		target := node.baseURL + path
		if len(query) > 0 {
			target += "?" + query.Encode()
		}
		var reader io.Reader
		if len(body) > 0 {
			reader = bytes.NewReader(body)
		}
		req, err := http.NewRequestWithContext(reqCtx, method, target, reader)
		if err != nil {
			cancel()
			if firstErr == nil {
				firstErr = err
			}
			continue
		}
		if contentType != "" {
			req.Header.Set("Content-Type", contentType)
		}
		if c.internalKey != "" {
			req.Header.Set("X-Internal-Key", c.internalKey)
		}
		if asAdmin && c.adminKey != "" {
			req.Header.Set("X-API-Key", c.adminKey)
		}
		resp, err := c.httpClient.Do(req)
		if err != nil {
			cancel()
			node.recordFailure(time.Now())
			if firstErr == nil {
				firstErr = err
			}
			continue
		}
		respBody, readErr := io.ReadAll(io.LimitReader(resp.Body, 16*1024*1024))
		_ = resp.Body.Close()
		cancel()
		if readErr != nil {
			node.recordFailure(time.Now())
			if firstErr == nil {
				firstErr = readErr
			}
			continue
		}
		if resp.StatusCode >= 500 {
			node.recordFailure(time.Now())
		} else {
			node.recordSuccess()
		}
		ct := resp.Header.Get("Content-Type")
		if ct == "" {
			ct = "application/json"
		}
		resps = append(resps, &Response{
			StatusCode:  resp.StatusCode,
			ContentType: ct,
			Body:        respBody,
			Upstream:    node.baseURL,
		})
	}
	return resps, firstErr
}

func (c *Client) HealthyCount() int {
	now := time.Now()
	count := 0
	for _, n := range c.nodes {
		if n.isHealthy(now) {
			count++
		}
	}
	return count
}
