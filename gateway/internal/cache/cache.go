package cache

import (
	"bufio"
	"container/list"
	"context"
	"errors"
	"fmt"
	"io"
	"net"
	"strconv"
	"strings"
	"sync"
	"time"
)

type Store interface {
	Get(ctx context.Context, key string) ([]byte, bool)
	Set(ctx context.Context, key string, val []byte, ttl time.Duration)
	Incr(ctx context.Context, key string) int64
}

type memEntry struct {
	key       string
	val       []byte
	expiresAt time.Time
}

// Bounded in-memory LRU cache used when Redis is not configured or unavailable.
type MemoryStore struct {
	mu      sync.Mutex
	maxSize int
	lru     *list.List
	items   map[string]*list.Element
	counter map[string]int64
}

func NewMemoryStore(maxSize int) *MemoryStore {
	if maxSize <= 0 {
		maxSize = 1000
	}
	return &MemoryStore{
		maxSize: maxSize,
		lru:     list.New(),
		items:   make(map[string]*list.Element),
		counter: make(map[string]int64),
	}
}

func (m *MemoryStore) Get(_ context.Context, key string) ([]byte, bool) {
	now := time.Now()
	m.mu.Lock()
	defer m.mu.Unlock()
	el, ok := m.items[key]
	if !ok {
		return nil, false
	}
	ent := el.Value.(*memEntry)
	if !ent.expiresAt.IsZero() && now.After(ent.expiresAt) {
		m.lru.Remove(el)
		delete(m.items, key)
		return nil, false
	}
	m.lru.MoveToFront(el)
	cp := make([]byte, len(ent.val))
	copy(cp, ent.val)
	return cp, true
}

func (m *MemoryStore) Set(_ context.Context, key string, val []byte, ttl time.Duration) {
	var exp time.Time
	if ttl > 0 {
		exp = time.Now().Add(ttl)
	}
	cp := make([]byte, len(val))
	copy(cp, val)

	m.mu.Lock()
	defer m.mu.Unlock()
	if el, ok := m.items[key]; ok {
		ent := el.Value.(*memEntry)
		ent.val = cp
		ent.expiresAt = exp
		m.lru.MoveToFront(el)
		return
	}
	el := m.lru.PushFront(&memEntry{key: key, val: cp, expiresAt: exp})
	m.items[key] = el
	for m.lru.Len() > m.maxSize {
		back := m.lru.Back()
		if back == nil {
			break
		}
		m.lru.Remove(back)
		delete(m.items, back.Value.(*memEntry).key)
	}
}

func (m *MemoryStore) Incr(_ context.Context, key string) int64 {
	m.mu.Lock()
	defer m.mu.Unlock()
	m.counter[key]++
	return m.counter[key]
}

// Minimal stdlib RESP2 Redis client with automatic in-memory fallback on error.
type RedisStore struct {
	addr     string
	password string
	db       int
	fallback *MemoryStore
}

func NewRedisStore(addr, password string, db int, fallbackSize int) *RedisStore {
	return &RedisStore{
		addr:     addr,
		password: password,
		db:       db,
		fallback: NewMemoryStore(fallbackSize),
	}
}

func (r *RedisStore) exec(ctx context.Context, args ...string) (string, error) {
	d := net.Dialer{Timeout: 500 * time.Millisecond}
	conn, err := d.DialContext(ctx, "tcp", r.addr)
	if err != nil {
		return "", err
	}
	defer conn.Close()
	_ = conn.SetDeadline(time.Now().Add(1 * time.Second))

	br := bufio.NewReader(conn)
	if r.password != "" {
		if _, err := writeRESP(conn, br, "AUTH", r.password); err != nil {
			return "", err
		}
	}
	if r.db > 0 {
		if _, err := writeRESP(conn, br, "SELECT", strconv.Itoa(r.db)); err != nil {
			return "", err
		}
	}
	return writeRESP(conn, br, args...)
}

func writeRESP(w io.Writer, br *bufio.Reader, args ...string) (string, error) {
	var b strings.Builder
	fmt.Fprintf(&b, "*%d\r\n", len(args))
	for _, a := range args {
		fmt.Fprintf(&b, "$%d\r\n%s\r\n", len(a), a)
	}
	if _, err := io.WriteString(w, b.String()); err != nil {
		return "", err
	}
	line, err := br.ReadString('\n')
	if err != nil {
		return "", err
	}
	line = strings.TrimSuffix(strings.TrimSuffix(line, "\n"), "\r")
	if len(line) == 0 {
		return "", errors.New("empty redis response")
	}
	switch line[0] {
	case '+', ':':
		return line[1:], nil
	case '-':
		return "", errors.New(line[1:])
	case '$':
		n, err := strconv.Atoi(line[1:])
		if err != nil || n < 0 {
			return "", io.EOF
		}
		buf := make([]byte, n+2)
		if _, err := io.ReadFull(br, buf); err != nil {
			return "", err
		}
		return string(buf[:n]), nil
	default:
		return "", errors.New("unsupported redis reply")
	}
}

func (r *RedisStore) Get(ctx context.Context, key string) ([]byte, bool) {
	res, err := r.exec(ctx, "GET", key)
	if err != nil {
		return r.fallback.Get(ctx, key)
	}
	return []byte(res), true
}

func (r *RedisStore) Set(ctx context.Context, key string, val []byte, ttl time.Duration) {
	r.fallback.Set(ctx, key, val, ttl)
	if ttl > 0 {
		secs := int(ttl.Seconds())
		if secs < 1 {
			secs = 1
		}
		_, _ = r.exec(ctx, "SET", key, string(val), "EX", strconv.Itoa(secs))
		return
	}
	_, _ = r.exec(ctx, "SET", key, string(val))
}

func (r *RedisStore) Incr(ctx context.Context, key string) int64 {
	res, err := r.exec(ctx, "INCR", key)
	if err == nil {
		if n, convErr := strconv.ParseInt(res, 10, 64); convErr == nil {
			return n
		}
	}
	return r.fallback.Incr(ctx, key)
}
