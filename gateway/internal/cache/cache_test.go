package cache

import (
	"context"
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
