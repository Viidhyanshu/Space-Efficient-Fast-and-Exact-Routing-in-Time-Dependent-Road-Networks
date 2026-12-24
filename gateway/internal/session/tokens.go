package session

import (
	"crypto/rand"
	"encoding/hex"
	"errors"
	"sync"
	"time"
)

var (
	ErrNotFound  = errors.New("graph token not found or expired")
	ErrForbidden = errors.New("graph token belongs to another session")
	ErrQuota     = errors.New("per-session graph quota exceeded")
)

type binding struct {
	ownerSession    string
	internalGraphID string
	expiresAt       time.Time
}

type Store struct {
	mu           sync.RWMutex
	tokens       map[string]binding
	userCounts   map[string]int
	ttl          time.Duration
	maxPerClient int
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
	s.tokens[token] = binding{
		ownerSession:    ownerSession,
		internalGraphID: internalGraphID,
		expiresAt:       now.Add(s.ttl),
	}
	s.userCounts[ownerSession]++
	return token, nil
}

func (s *Store) Resolve(ownerSession, externalToken string) (string, error) {
	if externalToken == "" {
		return "", nil // default shared graph
	}
	now := time.Now()

	s.mu.RLock()
	b, ok := s.tokens[externalToken]
	s.mu.RUnlock()
	if !ok || now.After(b.expiresAt) {
		if ok {
			s.mu.Lock()
			s.purgeExpiredLocked(now)
			s.mu.Unlock()
		}
		return "", ErrNotFound
	}
	if b.ownerSession != ownerSession {
		return "", ErrForbidden
	}
	return b.internalGraphID, nil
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
