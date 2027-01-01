package main

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha1"
	"crypto/sha256"
	"crypto/sha512"
	"encoding/binary"
	"net/netip"
	"time"
)

const (
	// Clients update every 15 seconds, but not while they load a map, which
	// can take a minute on a slow disk.
	sessionTimeout = 2 * time.Minute

	// How long a cookie is good for (up to twice this).
	cookieSlot = 30 * time.Second

	maxSessions      = 50000
	maxSessionsPerIP = 32

	// How long an invite lasts.
	inviteTimeout = time.Minute

	// The most friend requests that we show to a player at a time, so that
	// nobody can flood their list.
	maxRequests = 10
)

// loginContext separates what we have clients sign from anything else they
// sign with the same key (they also sign the challenges of game servers).
const loginContext = "iw4x-friends-login-v1"

// session is a player who is online. All of it lives in memory only and is
// gone once the player leaves.
type session struct {
	id    uint64
	token uint64
	addr  netip.AddrPort
	seen  time.Time

	name   string
	detail string
	status status
	flags  byte

	server  netip.AddrPort // The dedicated server they are on, if any.
	mapped  uint16         // The port that their router forwards, if any.
	local   []netip.AddrPort
	friends map[uint64]struct{}

	// Who invited the player, and when.
	invites map[uint64]time.Time

	joins bucket
	asks  bucket
}

func (s *session) lists(id uint64) bool {
	_, ok := s.friends[id]
	return ok
}

// server is the state of the service. It isn't safe for concurrent use: the
// caller feeds it one packet at a time.
type server struct {
	send   func(to netip.AddrPort, p []byte)
	secret [32]byte

	byID    map[uint64]*session
	byToken map[uint64]*session
	perIP   map[netip.Addr]int

	// Who listed whom without being listed back, by the listed player.
	wanted map[uint64]map[uint64]struct{}

	limits map[netip.Addr]*ipLimits
}

type ipLimits struct {
	packets bucket
	logins  bucket
}

func newServer(send func(netip.AddrPort, []byte)) *server {
	s := &server{
		send:    send,
		byID:    map[uint64]*session{},
		byToken: map[uint64]*session{},
		perIP:   map[netip.Addr]int{},
		wanted:  map[uint64]map[uint64]struct{}{},
		limits:  map[netip.Addr]*ipLimits{},
	}
	rand.Read(s.secret[:])
	return s
}

// bucket is a token bucket, full to begin with.
type bucket struct {
	level float64
	last  time.Time
}

func (b *bucket) take(now time.Time, rate, burst float64) bool {
	if b.last.IsZero() {
		b.level = burst
	} else {
		b.level = min(burst, b.level+now.Sub(b.last).Seconds()*rate)
	}
	b.last = now
	if b.level < 1 {
		return false
	}
	b.level--
	return true
}

// handle processes one packet.
func (s *server) handle(from netip.AddrPort, p []byte, now time.Time) {
	command, payload, ok := split(p)
	if !ok || !from.Addr().Is4() {
		return
	}

	l := s.limits[from.Addr()]
	if l == nil {
		l = &ipLimits{}
		s.limits[from.Addr()] = l
	}
	if !l.packets.take(now, 40, 120) {
		return
	}

	r := &reader{b: payload}
	switch command {
	case cmdHello:
		s.hello(from, r, now)
	case cmdLogin:
		if l.logins.take(now, 1, 10) {
			s.login(from, r, now)
		}
	case cmdUpdate:
		s.update(from, r, now)
	case cmdJoin:
		s.join(from, r, now)
	case cmdInvite:
		s.invite(from, r, now)
	case cmdBye:
		if c := s.session(from, r, now); c != nil {
			s.drop(c)
		}
	}
}

// cookie proves that the client receives what we send to its address, so
// that we neither keep state nor verify signatures for spoofed packets.
func (s *server) cookie(from netip.AddrPort, key []byte, slot int64) []byte {
	m := hmac.New(sha256.New, s.secret[:])
	a := from.Addr().As4()
	m.Write(a[:])
	binary.Write(m, binary.LittleEndian, from.Port())
	binary.Write(m, binary.LittleEndian, slot)
	m.Write(key)
	return m.Sum(nil)
}

func slotOf(now time.Time) int64 { return now.UnixNano() / int64(cookieSlot) }

func (s *server) hello(from netip.AddrPort, r *reader, now time.Time) {
	version := r.u8()
	key := r.bytes(255)

	// Note that the reply is smaller than a hello with a real key, so we are
	// of no use for amplification.
	if r.err != nil || version != protocolVersion || len(key) < 64 {
		return
	}
	w := message(cmdChallenge)
	w.raw(s.cookie(from, key, slotOf(now)))
	s.send(from, w.b)
}

func (s *server) login(from netip.AddrPort, r *reader, now time.Time) {
	version := r.u8()
	key := r.bytes(255)
	cookie := r.take(cookieSize)
	signature := r.bytes(255)
	if r.err != nil || version != protocolVersion {
		return
	}

	slot := slotOf(now)
	if !hmac.Equal(cookie, s.cookie(from, key, slot)) &&
		!hmac.Equal(cookie, s.cookie(from, key, slot-1)) {
		return
	}

	id, ok := verify(key, cookie, signature)
	if !ok {
		return
	}

	// The same login again means that our welcome got lost.
	c := s.byID[id]
	if c == nil || c.addr != from {
		if c != nil {
			s.drop(c)
		}
		if len(s.byID) >= maxSessions || s.perIP[from.Addr()] >= maxSessionsPerIP {
			return
		}
		c = &session{id: id, token: s.newToken(), addr: from, invites: map[uint64]time.Time{}}
		s.byID[id] = c
		s.byToken[c.token] = c
		s.perIP[from.Addr()]++
	}
	c.seen = now

	w := message(cmdWelcome)
	w.u64(c.token)
	w.endpoint(from)
	s.send(from, w.b)
}

// verify checks the signature of a login and returns the player's id, which
// is their GUID in the game (see Auth::GetKeyHash() in the client).
func verify(key, cookie, signature []byte) (uint64, bool) {
	pub, err := ecdsa.ParseUncompressedPublicKey(elliptic.P521(), key)
	if err != nil {
		return 0, false
	}
	h := sha512.New()
	h.Write([]byte(loginContext))
	h.Write(cookie)
	h.Write(key)
	if !ecdsa.VerifyASN1(pub, h.Sum(nil), signature) {
		return 0, false
	}
	sum := sha1.Sum(key)
	return binary.LittleEndian.Uint64(sum[:8]), true
}

func (s *server) newToken() uint64 {
	for {
		var b [8]byte
		rand.Read(b[:])
		t := binary.LittleEndian.Uint64(b[:])
		if t != 0 && s.byToken[t] == nil {
			return t
		}
	}
}

// session returns the session that the message's token stands for. If there
// is none, then tell the client to log in again.
func (s *server) session(from netip.AddrPort, r *reader, now time.Time) *session {
	token := r.u64()
	if r.err != nil {
		return nil
	}
	c := s.byToken[token]
	if c == nil || c.addr != from {
		w := message(cmdExpired)
		w.u64(token)
		s.send(from, w.b)
		return nil
	}
	c.seen = now
	return c
}

func (s *server) update(from netip.AddrPort, r *reader, now time.Time) {
	c := s.session(from, r, now)
	if c == nil {
		return
	}

	st := status(r.u8())
	flags := r.u8()
	name := string(r.bytes(maxName))
	detail := string(r.bytes(maxDetail))
	srv := r.endpoint()
	mapped := r.u16()

	n := int(r.u8())
	if n > maxLocal {
		return
	}
	var local []netip.AddrPort
	for range n {
		if e := r.endpoint(); e.Addr().IsPrivate() && e.Port() != 0 {
			local = append(local, e)
		}
	}

	n = int(r.u8())
	if n > maxFriends {
		return
	}
	friends := make(map[uint64]struct{}, n)
	order := make([]uint64, 0, n)
	for range n {
		id := r.u64()
		if _, dup := friends[id]; !dup && id != c.id {
			friends[id] = struct{}{}
			order = append(order, id)
		}
	}

	if r.err != nil || st < statusMenus || st > statusServer {
		return
	}

	c.status, c.flags, c.name, c.detail = st, flags, name, detail
	c.server, c.mapped, c.local = srv, mapped, local
	s.relist(c, friends)

	// An invite is to what the player is hosting now, not to what they may
	// host next.
	if flags&flagJoinable == 0 {
		for id := range friends {
			if f := s.byID[id]; f != nil {
				delete(f.invites, c.id)
			}
		}
	}

	s.sendState(c, order, now)
}

// relist replaces the player's friends and keeps the wanted index in step.
func (s *server) relist(c *session, friends map[uint64]struct{}) {
	for id := range c.friends {
		if _, ok := friends[id]; !ok {
			s.unwant(id, c.id)
		}
	}
	for id := range friends {
		w := s.wanted[id]
		if w == nil {
			w = map[uint64]struct{}{}
			s.wanted[id] = w
		}
		w[c.id] = struct{}{}
	}
	c.friends = friends
}

func (s *server) unwant(id, by uint64) {
	if w := s.wanted[id]; w != nil {
		delete(w, by)
		if len(w) == 0 {
			delete(s.wanted, id)
		}
	}
}

// sendState tells the player about their friends, in as many packets as it
// takes. Each entry stands on its own, so a lost packet only delays the
// entries in it until the next update.
func (s *server) sendState(c *session, order []uint64, now time.Time) {
	var entries [][]byte

	add := func(id uint64, st status, flags byte, name, detail string) {
		w := &writer{}
		w.u64(id)
		w.u8(byte(st))
		w.u8(flags)
		w.str(name)
		w.str(detail)
		entries = append(entries, w.b)
	}

	for _, id := range order {
		f := s.byID[id]
		switch {
		case f != nil && f.status != statusOffline && f.lists(c.id):
			flags := f.flags & flagJoinable
			if flags != 0 && c.invitedBy(id, now) {
				flags |= flagInvited
			}
			if f.invitedBy(c.id, now) {
				flags |= flagAsked
			}
			add(id, f.status, flags, f.name, f.detail)
		default:
			// Either they are offline or they didn't list the player. We only
			// know who listed whom while they are online, and we don't give
			// away that someone is online who didn't agree to it. So it's the
			// same answer for both.
			add(id, statusUnknown, 0, "", "")
		}
	}

	n := 0
	for id := range s.wanted[c.id] {
		if c.lists(id) {
			continue
		}
		if f := s.byID[id]; f != nil {
			add(id, statusRequest, 0, f.name, "")
			if n++; n == maxRequests {
				break
			}
		}
	}
	for first := true; first || len(entries) > 0; first = false {
		w := message(cmdState)
		w.u64(c.token)
		at := len(w.b)
		w.u8(0)
		for len(entries) > 0 && len(w.b)+len(entries[0]) <= maxPacket {
			w.raw(entries[0])
			w.b[at]++
			entries = entries[1:]
		}
		s.send(c.addr, w.b)
	}
}

// invite asks a friend to join the player. It becomes part of what the friend
// hears about the player, so if the packet we send right away gets lost, then
// their next update makes up for it. The player hears back the same way.
func (s *server) invite(from netip.AddrPort, r *reader, now time.Time) {
	c := s.session(from, r, now)
	if c == nil {
		return
	}
	id := r.u64()
	if r.err != nil || !c.asks.take(now, 2, 10) {
		return
	}

	f := s.byID[id]
	if f == nil || !c.lists(id) || !f.lists(c.id) || c.flags&flagJoinable == 0 {
		return
	}

	// The player repeats the message until they hear back, which doesn't make
	// it another invite.
	if !f.invitedBy(c.id, now) {
		f.invites[c.id] = now
		s.sendState(f, []uint64{c.id}, now)
	}
	s.sendState(c, []uint64{id}, now)
}

func (s *session) invitedBy(id uint64, now time.Time) bool {
	at, ok := s.invites[id]
	return ok && now.Sub(at) < inviteTimeout
}

// join introduces the player to a friend: both get the other's endpoints and
// start sending to them at about the same time, which is what opens the way
// through their routers.
func (s *server) join(from netip.AddrPort, r *reader, now time.Time) {
	c := s.session(from, r, now)
	if c == nil {
		return
	}
	id := r.u64()
	nonce := r.u64()
	if r.err != nil || !c.joins.take(now, 5, 20) {
		return
	}

	reply := func(result routeResult, endpoints []netip.AddrPort) {
		w := message(cmdRoute)
		w.u64(c.token)
		w.u64(nonce)
		w.u8(byte(result))
		w.u8(byte(len(endpoints)))
		for _, e := range endpoints {
			w.endpoint(e)
		}
		s.send(c.addr, w.b)
	}

	f := s.byID[id]
	if f == nil || !c.lists(id) || !f.lists(c.id) || f.flags&flagJoinable == 0 {
		reply(routeRefused, nil)
		return
	}
	delete(c.invites, id)

	if f.status == statusServer {
		if !public(f.server) {
			reply(routeRefused, nil)
			return
		}
		reply(routeDirect, []netip.AddrPort{f.server})
		return
	}

	w := message(cmdKnock)
	w.u64(f.token)
	w.u64(nonce)
	w.u64(c.id)
	es := endpoints(c, f)
	w.u8(byte(len(es)))
	for _, e := range es {
		w.endpoint(e)
	}
	s.send(f.addr, w.b)

	reply(routePunch, endpoints(f, c))
}

// endpoints returns where peer may reach the player. We only hand out the
// addresses in their local network to someone behind the same public
// address, who needs them if the router can't loop back.
func endpoints(c, peer *session) []netip.AddrPort {
	var es []netip.AddrPort
	if c.addr.Addr() == peer.addr.Addr() {
		es = append(es, c.local...)
	}
	es = append(es, c.addr)
	if c.mapped != 0 && c.mapped != c.addr.Port() {
		es = append(es, netip.AddrPortFrom(c.addr.Addr(), c.mapped))
	}
	return es
}

func public(e netip.AddrPort) bool {
	a := e.Addr()
	return e.Port() != 0 && a.Is4() && a.IsGlobalUnicast() && !a.IsPrivate()
}

func (s *server) drop(c *session) {
	for id := range c.friends {
		s.unwant(id, c.id)
	}
	delete(s.byID, c.id)
	delete(s.byToken, c.token)
	if s.perIP[c.addr.Addr()]--; s.perIP[c.addr.Addr()] <= 0 {
		delete(s.perIP, c.addr.Addr())
	}
}

// expire drops the players we haven't heard from and forgets about idle
// addresses.
func (s *server) expire(now time.Time) {
	for _, c := range s.byID {
		if now.Sub(c.seen) > sessionTimeout {
			s.drop(c)
		}
		for id := range c.invites {
			if !c.invitedBy(id, now) {
				delete(c.invites, id)
			}
		}
	}
	for a, l := range s.limits {
		if now.Sub(l.packets.last) > time.Minute {
			delete(s.limits, a)
		}
	}
}
