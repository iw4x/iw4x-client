package main

import (
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/sha512"
	"net/netip"
	"testing"
	"time"
)

type sent struct {
	to      netip.AddrPort
	command string
	r       *reader
	size    int
}

type world struct {
	t   *testing.T
	s   *server
	out []sent
	now time.Time
}

func newWorld(t *testing.T) *world {
	w := &world{t: t, now: time.Unix(1_800_000_000, 0)}
	w.s = newServer(func(to netip.AddrPort, p []byte) {
		if len(p) > maxPacket {
			t.Errorf("sent %d bytes", len(p))
		}
		command, payload, ok := split(p)
		if !ok {
			t.Fatal("sent a malformed packet")
		}
		w.out = append(w.out, sent{to, command, &reader{b: payload}, len(p)})
	})
	return w
}

func (w *world) handle(from netip.AddrPort, m *writer) []sent {
	w.out = nil
	w.s.handle(from, m.b, w.now)
	return w.out
}

type player struct {
	w     *world
	key   *ecdsa.PrivateKey
	pub   []byte
	addr  netip.AddrPort
	id    uint64
	token uint64
}

func (w *world) player(addr string) *player {
	key, err := ecdsa.GenerateKey(elliptic.P521(), rand.Reader)
	if err != nil {
		w.t.Fatal(err)
	}
	pub, err := key.PublicKey.Bytes()
	if err != nil {
		w.t.Fatal(err)
	}
	p := &player{w: w, key: key, pub: pub, addr: netip.MustParseAddrPort(addr)}
	p.login()
	return p
}

func (p *player) hello() *writer {
	m := message(cmdHello)
	m.u8(protocolVersion)
	m.str(string(p.pub))
	return m
}

func (p *player) loginMessage(cookie []byte) *writer {
	h := sha512.New()
	h.Write([]byte(loginContext))
	h.Write(cookie)
	h.Write(p.pub)
	sig, err := ecdsa.SignASN1(rand.Reader, p.key, h.Sum(nil))
	if err != nil {
		p.w.t.Fatal(err)
	}
	m := message(cmdLogin)
	m.u8(protocolVersion)
	m.str(string(p.pub))
	m.raw(cookie)
	m.str(string(sig))
	return m
}

func (p *player) login() {
	p.w.t.Helper()
	hello := p.hello()
	out := p.w.handle(p.addr, hello)
	if len(out) != 1 || out[0].command != cmdChallenge {
		p.w.t.Fatalf("no challenge: %v", out)
	}
	if out[0].size > len(hello.b) {
		p.w.t.Errorf("challenge amplifies: %d > %d", out[0].size, len(hello.b))
	}
	out = p.w.handle(p.addr, p.loginMessage(out[0].r.take(cookieSize)))
	if len(out) != 1 || out[0].command != cmdWelcome {
		p.w.t.Fatalf("no welcome: %v", out)
	}
	p.token = out[0].r.u64()
	if e := out[0].r.endpoint(); e != p.addr {
		p.w.t.Errorf("welcome says %v", e)
	}
	p.id = p.w.s.byToken[p.token].id
}

type presence struct {
	status status
	flags  byte
	name   string
	server string
	mapped uint16
	local  []string
}

type entry struct {
	status status
	flags  byte
	name   string
	detail string
}

func (p *player) update(pr presence, friends ...uint64) map[uint64]entry {
	p.w.t.Helper()
	m := message(cmdUpdate)
	m.u64(p.token)
	m.u8(byte(pr.status))
	m.u8(pr.flags)
	m.str(pr.name)
	m.str("Rust")
	srv := netip.AddrPortFrom(netip.AddrFrom4([4]byte{}), 0)
	if pr.server != "" {
		srv = netip.MustParseAddrPort(pr.server)
	}
	m.endpoint(srv)
	m.u16(pr.mapped)
	m.u8(byte(len(pr.local)))
	for _, l := range pr.local {
		m.endpoint(netip.MustParseAddrPort(l))
	}
	m.u8(byte(len(friends)))
	for _, f := range friends {
		m.u64(f)
	}

	entries := map[uint64]entry{}
	for _, o := range p.w.handle(p.addr, m) {
		if o.command != cmdState || o.to != p.addr || o.r.u64() != p.token {
			p.w.t.Fatalf("unexpected %s", o.command)
		}
		for range o.r.u8() {
			id := o.r.u64()
			entries[id] = entry{status(o.r.u8()), o.r.u8(), string(o.r.bytes(255)), string(o.r.bytes(255))}
		}
		if o.r.err != nil {
			p.w.t.Fatal(o.r.err)
		}
	}
	return entries
}

func (p *player) join(id uint64) []sent {
	m := message(cmdJoin)
	m.u64(p.token)
	m.u64(id)
	m.u64(42)
	return p.w.handle(p.addr, m)
}

func endpointsOf(t *testing.T, r *reader) []string {
	t.Helper()
	var es []string
	for range r.u8() {
		es = append(es, r.endpoint().String())
	}
	if r.err != nil {
		t.Fatal(r.err)
	}
	return es
}

func equal(a []string, b ...string) bool {
	if len(a) != len(b) {
		return false
	}
	for i := range a {
		if a[i] != b[i] {
			return false
		}
	}
	return true
}

var lobby = presence{status: statusLobby, flags: flagJoinable, name: "Host"}

func TestPresenceNeedsBothSides(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("198.51.100.1:28960"), w.player("203.0.113.1:28960")

	if e := a.update(presence{status: statusMenus, name: "A"}, b.id)[b.id]; e.status != statusUnknown {
		t.Errorf("one-sided: %+v", e)
	}
	// B sees the request, and A still learns nothing about B being online.
	if e := b.update(lobby)[a.id]; e.status != statusRequest || e.name != "A" {
		t.Errorf("request: %+v", e)
	}
	if e := a.update(presence{status: statusMenus, name: "A"}, b.id)[b.id]; e != (entry{status: statusUnknown}) {
		t.Errorf("leak: %+v", e)
	}
	b.update(lobby, a.id)
	if e := a.update(presence{status: statusMenus}, b.id)[b.id]; e != (entry{statusLobby, flagJoinable, "Host", "Rust"}) {
		t.Errorf("mutual: %+v", e)
	}
	// Removing the friend takes effect on both sides.
	b.update(lobby)
	if e := a.update(presence{status: statusMenus}, b.id)[b.id]; e.status != statusUnknown {
		t.Errorf("removed: %+v", e)
	}
}

func TestJoinIntroducesBoth(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("198.51.100.1:1111"), w.player("203.0.113.1:2222")
	host := lobby
	host.mapped = 28960
	host.local = []string{"192.168.1.5:28960"}
	b.update(host, a.id)
	a.update(presence{status: statusMenus}, b.id)

	out := a.join(b.id)
	if len(out) != 2 || out[0].command != cmdKnock || out[0].to != b.addr || out[1].command != cmdRoute || out[1].to != a.addr {
		t.Fatalf("got %v", out)
	}
	k, r := out[0].r, out[1].r
	if k.u64() != b.token || k.u64() != 42 || k.u64() != a.id {
		t.Error("bad knock")
	}
	if es := endpointsOf(t, k); !equal(es, "198.51.100.1:1111") {
		t.Error(es)
	}
	if r.u64() != a.token || r.u64() != 42 || routeResult(r.u8()) != routePunch {
		t.Error("bad route")
	}
	// The local address is of no use to A, so it isn't given out.
	if es := endpointsOf(t, r); !equal(es, "203.0.113.1:2222", "203.0.113.1:28960") {
		t.Error(es)
	}
}

func TestJoinSameNetwork(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("203.0.113.1:1111"), w.player("203.0.113.1:2222")
	host := lobby
	host.local = []string{"192.168.1.5:28960", "8.8.8.8:53"}
	b.update(host, a.id)
	a.update(presence{status: statusMenus}, b.id)
	r := a.join(b.id)[1].r
	r.take(17)
	if es := endpointsOf(t, r); !equal(es, "192.168.1.5:28960", "203.0.113.1:2222") {
		t.Error(es)
	}
}

func TestJoinRefused(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("198.51.100.1:1111"), w.player("203.0.113.1:2222")
	refused := func(name string) {
		t.Helper()
		out := a.join(b.id)
		if len(out) != 1 || out[0].command != cmdRoute {
			t.Fatalf("%s: %v", name, out)
		}
		out[0].r.take(16)
		if routeResult(out[0].r.u8()) != routeRefused || out[0].r.u8() != 0 {
			t.Errorf("%s: not refused", name)
		}
	}
	b.update(lobby)
	refused("strangers")
	a.update(presence{status: statusMenus}, b.id)
	refused("one-sided")
	b.update(presence{status: statusMenus}, a.id)
	refused("not joinable")
	b.update(presence{status: statusServer, flags: flagJoinable, server: "192.168.1.1:28960"}, a.id)
	refused("private server address")

	b.update(presence{status: statusServer, flags: flagJoinable, server: "192.0.2.7:28960"}, a.id)
	out := a.join(b.id)
	if len(out) != 1 {
		t.Fatal(out)
	}
	out[0].r.take(16)
	if routeResult(out[0].r.u8()) != routeDirect || !equal(endpointsOf(t, out[0].r), "192.0.2.7:28960") {
		t.Error("server not handed out")
	}
}

func (p *player) invite(id uint64) []sent {
	m := message(cmdInvite)
	m.u64(p.token)
	m.u64(id)
	return p.w.handle(p.addr, m)
}

func TestInvite(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("198.51.100.1:1111"), w.player("203.0.113.1:2222")
	menus := presence{status: statusMenus}

	flags := func(o sent, p *player, id uint64) byte {
		t.Helper()
		if o.command != cmdState || o.to != p.addr || o.r.u64() != p.token || o.r.u8() != 1 || o.r.u64() != id {
			t.Fatalf("unexpected %s to %v", o.command, o.to)
		}
		o.r.u8()
		return o.r.u8()
	}

	a.update(lobby, b.id)
	b.update(menus)
	if out := a.invite(b.id); len(out) != 0 {
		t.Error("invited someone who didn't add them")
	}
	b.update(menus, a.id)
	a.update(menus, b.id)
	if out := a.invite(b.id); len(out) != 0 {
		t.Error("invited to nothing")
	}

	a.update(lobby, b.id)
	out := a.invite(b.id)
	if len(out) != 2 || flags(out[0], b, a.id) != flagJoinable|flagInvited || flags(out[1], a, b.id) != flagAsked {
		t.Fatalf("got %v", out)
	}
	// Repeating it only confirms it again.
	if out := a.invite(b.id); len(out) != 1 || flags(out[0], a, b.id) != flagAsked {
		t.Errorf("got %v", out)
	}
	// It is still there in case the packet got lost.
	if e := b.update(menus, a.id)[a.id]; e.flags != flagJoinable|flagInvited {
		t.Errorf("update: %+v", e)
	}

	b.join(a.id)
	if e := b.update(menus, a.id)[a.id]; e.flags != flagJoinable {
		t.Errorf("after joining: %+v", e)
	}

	a.invite(b.id)
	w.now = w.now.Add(inviteTimeout)
	if e := b.update(menus, a.id)[a.id]; e.flags != flagJoinable {
		t.Errorf("expired: %+v", e)
	}

	a.invite(b.id)
	a.update(menus, b.id)
	a.update(lobby, b.id)
	if e := b.update(menus, a.id)[a.id]; e.flags != flagJoinable {
		t.Errorf("another lobby: %+v", e)
	}
}

func TestLoginRejectsForgeries(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("198.51.100.1:1111"), w.player("203.0.113.1:2222")

	cookie := func(p *player) []byte { return w.handle(p.addr, p.hello())[0].r.take(cookieSize) }

	// B claims A's key but can only sign with its own.
	forged := *b
	forged.pub = a.pub
	if out := w.handle(b.addr, forged.loginMessage(cookie(&forged))); len(out) != 0 {
		t.Error("accepted a wrong signature")
	}
	// A's login doesn't work from another address, or later on.
	login := a.loginMessage(cookie(a))
	if out := w.handle(b.addr, login); len(out) != 0 {
		t.Error("accepted a replay from another address")
	}
	w.now = w.now.Add(3 * cookieSlot)
	if out := w.handle(a.addr, login); len(out) != 0 {
		t.Error("accepted an old login")
	}
	// A token only works from its own address.
	m := message(cmdBye)
	m.u64(a.token)
	if out := w.handle(b.addr, m); len(out) != 1 || out[0].command != cmdExpired || w.s.byID[a.id] == nil {
		t.Error("accepted a foreign token")
	}
}

func TestExpireAndRelogin(t *testing.T) {
	w := newWorld(t)
	a, b := w.player("198.51.100.1:1111"), w.player("203.0.113.1:2222")
	b.update(lobby, a.id)
	a.update(presence{status: statusMenus}, b.id)

	// B's router picks a new port.
	old := b.token
	b.addr = netip.MustParseAddrPort("203.0.113.1:3333")
	b.login()
	if b.token == old || len(w.s.byID) != 2 || w.s.perIP[b.addr.Addr()] != 1 {
		t.Error("relogin left something behind")
	}

	w.now = w.now.Add(sessionTimeout + time.Second)
	w.s.expire(w.now)
	if len(w.s.byID)+len(w.s.byToken)+len(w.s.perIP)+len(w.s.wanted) != 0 {
		t.Error("expiry left something behind")
	}
}

func TestManyFriendsFitPackets(t *testing.T) {
	w := newWorld(t)
	a := w.player("198.51.100.1:1111")
	ids := make([]uint64, maxFriends)
	for i := range ids {
		ids[i] = uint64(i + 1)
		w.s.byID[ids[i]] = &session{
			id: ids[i], status: statusLobby,
			name:    "0123456789012345678901234567890!",
			detail:  "0123456789012345678901234567890101234567890123456789012345678901"[:64],
			friends: map[uint64]struct{}{a.id: {}},
		}
	}
	if e := a.update(presence{status: statusMenus}, ids...); len(e) != maxFriends {
		t.Errorf("got %d entries", len(e))
	}
}

func FuzzHandle(f *testing.F) {
	f.Add([]byte("\xff\xff\xff\xfffrUpdate\n12345678"))
	f.Add([]byte("\xff\xff\xff\xfffrLogin\n\x01\x85"))
	f.Fuzz(func(t *testing.T, p []byte) {
		s := newServer(func(netip.AddrPort, []byte) {})
		from := netip.MustParseAddrPort("198.51.100.1:1")
		s.byToken[0x3837363534333231] = &session{token: 0x3837363534333231, addr: from}
		s.handle(from, p, time.Unix(1, 0))
	})
}
