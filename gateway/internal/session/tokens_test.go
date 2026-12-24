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

	tok2, upstream, err := func() (string, string, error) {
		s2 := NewStore(time.Minute, 2)
		tk, e := s2.IssueWithUpstream("user-c", "g9", "http://routing-engine-2:8080")
		if e != nil {
			return "", "", e
		}
		_, up, e2 := s2.ResolveWithUpstream("user-c", tk)
		return tk, up, e2
	}()
	if err != nil || tok2 == "" || upstream != "http://routing-engine-2:8080" {
		t.Fatalf("expected sticky upstream routing-engine-2, got %q (%v)", upstream, err)
	}
}
