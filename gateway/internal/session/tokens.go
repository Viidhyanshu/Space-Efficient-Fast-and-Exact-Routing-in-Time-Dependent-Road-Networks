package session

import (
	"context"
	"crypto/rand"
	"encoding/hex"
	"encoding/json"
	"errors"
	"sync"
	"time"

	"routewise/gateway/internal/cache"
)

var (
	ErrNotFound  = errors.New("graph token not found or expired")
	ErrForbidden = errors.New("graph token belongs to another session")
	ErrQuota     = errors.New("per-session graph quota exceeded")
)

type binding struct {
	ownerSession    string
	internalGraphID string
	upstreamURL     string
	expiresAt       time.Time
}

type Store struct {
	mu           sync.RWMutex
	tokens       map[string]binding
	userCounts   map[string]int
	ttl          time.Duration
	maxPerClient int
	backing      cache.Store
}

type persistedBinding struct {
	OwnerSession    string    `json:"owner"`
	InternalGraphID string    `json:"gid"`
	UpstreamURL     string    `json:"upstream"`
	ExpiresAt       time.Time `json:"exp"`
}

func (s *Store) SetBackingStore(store cache.Store) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.backing = store
}

func NewStore(ttl time.Duration, maxPerClient int) *Store {
	if ttl <= 0 {
		ttl = 30 * time.Minute
	}
	if maxPerClient <= 0 {
		maxPerClient = 4
	}
	return &Store{
		tokens:       make(map[string]binding),
		userCounts:   make(map[string]int),
		ttl:          ttl,
		maxPerClient: maxPerClient,
	}
}

func randomHexToken(bytesLen int) (string, error) {
	b := make([]byte, bytesLen)
	if _, err := rand.Read(b); err != nil {
		return "", err
	}
	return hex.EncodeToString(b), nil
}

func (s *Store) Issue(ownerSession, internalGraphID string) (string, error) {
	return s.IssueWithUpstream(ownerSession, internalGraphID, "")
}

func (s *Store) IssueWithUpstream(ownerSession, internalGraphID, upstreamURL string) (string, error) {
	if ownerSession == "" || internalGraphID == "" {
		return "", ErrForbidden
	}
	now := time.Now()

	s.mu.Lock()
	defer s.mu.Unlock()
	s.purgeExpiredLocked(now)

	if s.userCounts[ownerSession] >= s.maxPerClient {
		return "", ErrQuota
	}

	token, err := randomHexToken(16) // 128-bit opaque token
	if err != nil {
		return "", err
	}
	b := binding{
		ownerSession:    ownerSession,
		internalGraphID: internalGraphID,
		upstreamURL:     upstreamURL,
		expiresAt:       now.Add(s.ttl),
	}
	s.tokens[token] = b
	s.userCounts[ownerSession]++
	backing := s.backing
	if backing != nil {
		raw, err := json.Marshal(persistedBinding{
			OwnerSession:    b.ownerSession,
			InternalGraphID: b.internalGraphID,
			UpstreamURL:     b.upstreamURL,
			ExpiresAt:       b.expiresAt,
		})
		if err == nil {
			backing.Set(context.Background(), "graph_tok:"+token, raw, s.ttl)
		}
	}
	return token, nil
}

func (s *Store) Resolve(ownerSession, externalToken string) (string, error) {
	gid, _, err := s.ResolveWithUpstream(ownerSession, externalToken)
	return gid, err
}

func (s *Store) ResolveWithUpstream(ownerSession, externalToken string) (string, string, error) {
	if externalToken == "" {
		return "", "", nil // default shared graph
	}
	now := time.Now()

	s.mu.RLock()
	b, ok := s.tokens[externalToken]
	backing := s.backing
	s.mu.RUnlock()
	if !ok && backing != nil {
		if raw, found := backing.Get(context.Background(), "graph_tok:"+externalToken); found {
			var pb persistedBinding
			if json.Unmarshal(raw, &pb) == nil {
				b = binding{
					ownerSession:    pb.OwnerSession,
					internalGraphID: pb.InternalGraphID,
					upstreamURL:     pb.UpstreamURL,
					expiresAt:       pb.ExpiresAt,
				}
				ok = true
				s.mu.Lock()
				s.tokens[externalToken] = b
				s.mu.Unlock()
			}
		}
	}
	if !ok || now.After(b.expiresAt) {
		if ok {
			s.mu.Lock()
			s.purgeExpiredLocked(now)
			s.mu.Unlock()
		}
		return "", "", ErrNotFound
	}
	if b.ownerSession != ownerSession {
		return "", "", ErrForbidden
	}
	return b.internalGraphID, b.upstreamURL, nil
}

func (s *Store) purgeExpiredLocked(now time.Time) {
	for k, v := range s.tokens {
		if now.After(v.expiresAt) {
			delete(s.tokens, k)
			if s.userCounts[v.ownerSession] > 1 {
				s.userCounts[v.ownerSession]--
			} else {
				delete(s.userCounts, v.ownerSession)
			}
		}
	}
}
