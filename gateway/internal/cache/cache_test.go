package cache

import (
	"bufio"
	"context"
	"net"
	"strconv"
	"strings"
	"sync/atomic"
	"testing"
	"time"
)

func TestMemoryStoreLRUAndExpiry(t *testing.T) {
	ctx := context.Background()
	store := NewMemoryStore(2)

	store.Set(ctx, "a", []byte("1"), time.Minute)
	store.Set(ctx, "b", []byte("2"), time.Minute)
	// Touch "a" so "b" is evicted next.
	if got, ok := store.Get(ctx, "a"); !ok || string(got) != "1" {
		t.Fatalf("expected key a=1, got %q (ok=%v)", string(got), ok)
	}
	store.Set(ctx, "c", []byte("3"), time.Minute)

	if _, ok := store.Get(ctx, "b"); ok {
		t.Fatalf("expected key b to be evicted")
	}
	if got, ok := store.Get(ctx, "c"); !ok || string(got) != "3" {
		t.Fatalf("expected key c=3, got %q (ok=%v)", string(got), ok)
	}

	store.Set(ctx, "short", []byte("x"), 15*time.Millisecond)
	time.Sleep(30 * time.Millisecond)
	if _, ok := store.Get(ctx, "short"); ok {
		t.Fatalf("expected short-lived key to expire")
	}

	if n := store.Incr(ctx, "traffic_version"); n != 1 {
		t.Fatalf("expected counter=1, got %d", n)
	}
	if n := store.Incr(ctx, "traffic_version"); n != 2 {
		t.Fatalf("expected counter=2, got %d", n)
	}
}

func TestRedisStoreReusesPooledConnection(t *testing.T) {
	ln, err := net.Listen("tcp", "127.0.0.1:0")
	if err != nil {
		t.Fatalf("listen failed: %v", err)
	}
	defer ln.Close()

	var conns atomic.Int64
	go func() {
		for {
			c, err := ln.Accept()
			if err != nil {
				return
			}
			conns.Add(1)
			go func(conn net.Conn) {
				defer conn.Close()
				br := bufio.NewReader(conn)
				for {
					header, err := br.ReadString('\n')
					if err != nil {
						return
					}
					n, err := strconv.Atoi(strings.TrimSpace(strings.TrimPrefix(header, "*")))
					if err != nil {
						return
					}
					args := make([]string, 0, n)
					for i := 0; i < n; i++ {
						lenLine, err := br.ReadString('\n')
						if err != nil {
							return
						}
						sz, _ := strconv.Atoi(strings.TrimSpace(strings.TrimPrefix(lenLine, "$")))
						buf := make([]byte, sz+2)
						if _, err := br.Read(buf); err != nil {
							return
						}
						args = append(args, string(buf[:sz]))
					}
					if len(args) > 0 && args[0] == "GET" {
						if args[1] == "missing" {
							_, _ = conn.Write([]byte("$-1\r\n"))
						} else {
							_, _ = conn.Write([]byte("$2\r\nok\r\n"))
						}
					} else {
						_, _ = conn.Write([]byte("+OK\r\n"))
					}
				}
			}(c)
		}
	}()

	rs := NewRedisStore(ln.Addr().String(), "", 0, 16)
	ctx := context.Background()
	for i := 0; i < 5; i++ {
		if got, ok := rs.Get(ctx, "k"); !ok || string(got) != "ok" {
			t.Fatalf("expected ok, got %q (ok=%v)", string(got), ok)
		}
		if _, ok := rs.Get(ctx, "missing"); ok {
			t.Fatalf("expected miss for missing key")
		}
	}
	if c := conns.Load(); c != 1 {
		t.Fatalf("expected 1 reused connection, got %d", c)
	}
}
