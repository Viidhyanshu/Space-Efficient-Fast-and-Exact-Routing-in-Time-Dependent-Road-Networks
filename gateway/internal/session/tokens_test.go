package session

import (
	"errors"
	"testing"
	"time"
)

func TestTokenOwnershipAndQuota(t *testing.T) {
	store := NewStore(time.Minute, 1)

	tok, err := store.Issue("user-a", "g1")
	if err != nil {
		t.Fatalf("unexpected issue error: %v", err)
	}
	if len(tok) != 32 {
		t.Fatalf("expected 32 hex chars (128-bit), got %d", len(tok))
	}

	gid, err := store.Resolve("user-a", tok)
	if err != nil || gid != "g1" {
		t.Fatalf("expected g1 for owner, got %q, %v", gid, err)
	}

	if _, err := store.Resolve("user-b", tok); !errors.Is(err, ErrForbidden) {
		t.Fatalf("expected ErrForbidden for other user, got %v", err)
	}

	if _, err := store.Issue("user-a", "g2"); !errors.Is(err, ErrQuota) {
		t.Fatalf("expected ErrQuota on second graph, got %v", err)
	}
}
