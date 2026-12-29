#pragma once

namespace Components
{
  // Forward the game's port on the player's router through UPnP.
  //
  // Most players who host a private match have a router that drops whatever
  // it didn't ask for, so nobody can connect to them. IW4 used to forward the
  // port by itself but depends on IWnet to do so, which is why we disable
  // that (see Network). So we do it ourselves with the UPnP client that ships
  // with Windows, and only once the player hosts. The forward goes away when
  // the game exits.
  //
  // Note that this can't work for everyone: the router may have UPnP turned
  // off, or the provider may share one public address among customers.
  //
  class PortMapping : public Component
  {
  public:
    PortMapping();

    // Forward the port if we haven't yet. This returns immediately, and it
    // takes a few seconds until the port is open.
    //
    static void Request();

    // Return the port that the router forwards to us, or 0 if there is none
    // (yet).
    //
    static std::uint16_t GetExternalPort();

  private:
    static Dvar::Var NETUPnP;
  };
}
