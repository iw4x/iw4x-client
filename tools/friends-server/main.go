// The friends server of IW4x.
//
// It tells players which of their friends are online and what they are
// playing, and introduces a player to a friend's private lobby so that the
// two can connect even if neither has forwarded a port. It never relays any
// game traffic. See README.md for how to run it.
package main

import (
	"errors"
	"flag"
	"log"
	"net"
	"net/netip"
	"os"
	"os/signal"
	"syscall"
	"time"
)

func main() {
	listen := flag.String("listen", ":28970", "UDP address to listen on")
	flag.Parse()

	addr, err := net.ResolveUDPAddr("udp4", *listen)
	if err != nil {
		log.Fatal(err)
	}
	conn, err := net.ListenUDP("udp4", addr)
	if err != nil {
		log.Fatal(err)
	}
	log.Printf("listening on %s", conn.LocalAddr())

	s := newServer(func(to netip.AddrPort, p []byte) {
		conn.WriteToUDPAddrPort(p, to)
	})

	type packet struct {
		from netip.AddrPort
		data []byte
	}
	packets := make(chan packet, 1024)

	go func() {
		buf := make([]byte, 2048)
		for {
			n, from, err := conn.ReadFromUDPAddrPort(buf)
			if err != nil {
				// Windows reports a peer's closed port as an error of the next
				// read, so carry on.
				if errors.Is(err, net.ErrClosed) {
					return
				}
				continue
			}
			from = netip.AddrPortFrom(from.Addr().Unmap(), from.Port())
			select {
			case packets <- packet{from, append([]byte(nil), buf[:n]...)}:
			default: // Overloaded, so drop it.
			}
		}
	}()

	stop := make(chan os.Signal, 1)
	signal.Notify(stop, os.Interrupt, syscall.SIGTERM)

	expire := time.NewTicker(5 * time.Second)
	stats := time.NewTicker(10 * time.Minute)

	for {
		select {
		case p := <-packets:
			s.handle(p.from, p.data, time.Now())
		case now := <-expire.C:
			s.expire(now)
		case <-stats.C:
			log.Printf("%d players online", len(s.byID))
		case <-stop:
			conn.Close()
			return
		}
	}
}
