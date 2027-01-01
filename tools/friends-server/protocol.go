package main

import (
	"encoding/binary"
	"errors"
	"net/netip"
)

// The wire format, which has to match src/Components/Modules/Friends.cpp.
//
// Every message is an out-of-band packet of the game: four 0xFF bytes, the
// command, a line feed, and the payload. Integers are little-endian, except
// that addresses are the four bytes of the IPv4 address in order. Strings
// and byte strings are prefixed with their length in one byte.
const (
	protocolVersion = 1

	// Keep the packets below the usual MTU. The game would accept larger ones
	// but fragments are what routers like to drop.
	maxPacket = 1200

	maxFriends = 100
	maxName    = 32
	maxDetail  = 64
	maxLocal   = 4

	cookieSize = 32
)

// Client to server.
const (
	cmdHello  = "frHello"
	cmdLogin  = "frLogin"
	cmdUpdate = "frUpdate"
	cmdJoin   = "frJoin"
	cmdInvite = "frInvite"
	cmdBye    = "frBye"
)

// Server to client.
const (
	cmdChallenge = "frChallenge"
	cmdWelcome   = "frWelcome"
	cmdExpired   = "frExpired"
	cmdState     = "frState"
	cmdRoute     = "frRoute"
	cmdKnock     = "frKnock"
)

type status byte

const (
	statusOffline status = iota
	statusMenus
	statusLobby
	statusMatch
	statusServer
	statusUnknown // Offline or they didn't list us (yet).
	statusRequest // They listed us but we didn't list them (yet).
)

// What a friend's entry in the state says besides their status.
const (
	flagJoinable = 1 << iota
	flagInvited  // They invited the player.
	flagAsked    // The player invited them.
)

type routeResult byte

const (
	routePunch   routeResult = iota // Punch through to the endpoints.
	routeDirect                     // Connect to the (dedicated) server.
	routeRefused                    // Not a friend, offline, or not joinable.
)

var (
	errShort = errors.New("message is too short")
	errLimit = errors.New("value is out of range")
)

// reader consumes a payload. After the first error all further reads return
// zero values, so callers only check err once at the end.
type reader struct {
	b   []byte
	err error
}

func (r *reader) take(n int) []byte {
	if r.err != nil {
		return nil
	}
	if len(r.b) < n {
		r.err = errShort
		return nil
	}
	v := r.b[:n]
	r.b = r.b[n:]
	return v
}

func (r *reader) u8() byte {
	if v := r.take(1); v != nil {
		return v[0]
	}
	return 0
}

func (r *reader) u16() uint16 {
	if v := r.take(2); v != nil {
		return binary.LittleEndian.Uint16(v)
	}
	return 0
}

func (r *reader) u64() uint64 {
	if v := r.take(8); v != nil {
		return binary.LittleEndian.Uint64(v)
	}
	return 0
}

func (r *reader) bytes(max int) []byte {
	n := int(r.u8())
	if r.err == nil && n > max {
		r.err = errLimit
	}
	return r.take(n)
}

func (r *reader) ip() netip.Addr {
	if v := r.take(4); v != nil {
		return netip.AddrFrom4([4]byte(v))
	}
	return netip.AddrFrom4([4]byte{})
}

func (r *reader) endpoint() netip.AddrPort {
	a := r.ip()
	return netip.AddrPortFrom(a, r.u16())
}

type writer struct{ b []byte }

func message(command string) *writer {
	w := &writer{b: make([]byte, 0, 256)}
	w.b = append(w.b, 0xFF, 0xFF, 0xFF, 0xFF)
	w.b = append(w.b, command...)
	w.b = append(w.b, '\n')
	return w
}

func (w *writer) u8(v byte)    { w.b = append(w.b, v) }
func (w *writer) u16(v uint16) { w.b = binary.LittleEndian.AppendUint16(w.b, v) }
func (w *writer) u64(v uint64) { w.b = binary.LittleEndian.AppendUint64(w.b, v) }
func (w *writer) raw(v []byte) { w.b = append(w.b, v...) }

func (w *writer) str(v string) {
	w.u8(byte(len(v)))
	w.b = append(w.b, v...)
}

func (w *writer) endpoint(v netip.AddrPort) {
	a := v.Addr().As4()
	w.raw(a[:])
	w.u16(v.Port())
}

// split returns the command and the payload of an out-of-band packet.
func split(p []byte) (command string, payload []byte, ok bool) {
	if len(p) < 5 || binary.LittleEndian.Uint32(p) != 0xFFFFFFFF {
		return "", nil, false
	}
	p = p[4:]
	for i, c := range p {
		if c == '\n' {
			return string(p[:i]), p[i+1:], true
		}
		if i == 16 {
			break
		}
	}
	return "", nil, false
}
