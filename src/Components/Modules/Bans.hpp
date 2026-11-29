#pragma once

namespace Components
{
  class Bans : public Component
  {
  public:
    using banEntry = std::pair<SteamID, Game::netIP_t>;

    Bans();

    static void BanClient(Game::client_s* cl, const std::string& reason);
    static void UnbanClient(SteamID id);
    static void UnbanClient(Game::netIP_t ip);

    static bool IsBanned(const banEntry& entry);
    static void InsertBan(const banEntry& entry);

  private:
    struct BanList
    {
      std::vector<SteamID> idList;
      std::vector<Game::netIP_t> ipList;
    };

    static const char* BanListFile;

    static std::unique_lock<Utils::NamedMutex> Lock();

    static void LoadBans(BanList* list);
    static void SaveBans(const BanList* list);

    static void AddServerCommands();

    // gsc: ban (<client number>)
    //
    // Queue the banClient command for the client, the same as x86. This is
    // x86's builtin, which x64 compiles out along with the command (see
    // AddServerCommands() for ours).
    //
    static void
    GScr_Ban ();
  };
}
