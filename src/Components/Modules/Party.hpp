#pragma once

namespace Components
{
  class Party : public Component
  {
  public:
    Party();

    static Network::Address Target();
    static void Connect(Network::Address target, bool downloadOnly = false);

    // As above, but keep the address to ourselves: it belongs to a friend's
    // home connection rather than to a server, so we neither pass it on to
    // other players nor show it on Discord.
    //
    static void ConnectPrivately(Network::Address target);

    // Return true if the target is one that we connected to privately.
    //
    static bool IsTargetPrivate();

    static const char* GetLobbyInfo(SteamID lobby, const std::string& key);
    static void RemoveLobby(SteamID lobby);

    static bool PlaylistAwaiting();
    static void PlaylistContinue();
    static void PlaylistError(const std::string& error);

    static void ConnectError(const std::string& message);

    static bool IsInUserMapLobby();
    static bool IsInLobby();

    static bool IsEnabled();

    static std::string GetMotd();
    static std::string GetHostName();
    static int GetMaxClients();

  private:
    static std::map<std::uint64_t, Network::Address> LobbyMap;
    static Network::Address PrivateTarget;

    static Dvar::Var PartyEnable;
    static Dvar::Var ServerVersion;

    static SteamID GenerateLobbyId();

    static const Game::dvar_t* UIDvarIntStub(const char* dvar);
    static int PartyMigrate_HandlePacket();
    static int Session_GetMaxPlayers(Game::SessionData* session);
  };
}
