# IW4x friends server

Tells players which of their friends are online and what they are playing, and
helps them join a friend's private match without typing an IP address or
forwarding a port.

It keeps no accounts and no database. Players log in with the key that their
GUID comes from, each player's friends list stays on their own PC, and the
server only remembers who is online right now. It never relays game traffic, so
one small machine should be enough.

## Running it

It needs [Go](https://go.dev/dl/) 1.25 or later to build, and a machine with a
public IPv4 address.

```
go build
./friends-server -listen :28970
```

Open UDP port 28970 in the firewall. Players' addresses matter here, so don't
put it behind a proxy or NAT that hides them.

Restarting it is harmless: clients log in again by themselves within about a
minute.

## Pointing the client at it

Set `friends_server` in the client to the server's address, for example
`friends.example.org:28970` (the port is optional). It is empty by default,
which turns the friends list off. To turn it on for everyone, change its default
in `src/Components/Modules/Friends.cpp`.

## What players see

- A friend shows as online only once both players have added each other.
- Someone who was added by a player sees that as a request.
- The host of a private match can invite friends, who then see the invite for a
  minute.
- Friends learn a player's address only when they join them, and only while that
  player lets friends join (`friends_allowJoin`).

## Limits

If both players are behind a NAT that uses a different port for every
destination (some mobile and carrier networks), and the host's router doesn't
support UPnP, they can't reach each other. Only relaying the game traffic would
fix that.

## Tests

```
go test ./...
```

The packet format is described in `protocol.go`.
