#pragma once

namespace Components
{
  // The friends list, and joining a friend's private match without their IP
  // address.
  //
  // Players are identified by their GUID, which they give each other as a
  // friend code. The list itself is a file on the player's PC. While the game
  // runs we log in to the friends server (see tools/friends-server) with the
  // key that the GUID is derived from, and tell it who our friends are and
  // what we are doing. It passes that on to those of our friends who listed
  // us as well, and nobody else.
  //
  // To join a friend we ask the server to introduce us. Both sides then
  // learn the other's address and send each other packets at about the same
  // time. A router normally lets packets in from an address that we have
  // sent something to, so this opens the way through both of them without
  // either player having to forward a port. Once we get an answer we connect
  // to the address it came from, the same as the connect command would.
  //
  // This only works if we talk to the server from the game's own port, since
  // that is the one the router has to let the friend's packets through to. So
  // everything here is out-of-band packets, sent and received by the game's
  // network code.
  //
  // Note that the list shows up in popup_friends, a menu that is already in
  // the raw files (from when IW4x had Steam friends). F opens it in the
  // main menu, in lobbies, and in the pause menu.
  //
  class Friends : public Component
  {
  public:
    Friends();
  };
}
