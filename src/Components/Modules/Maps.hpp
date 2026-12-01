#pragma once

extern "C"
{
  extern int Maps_RotateConnectionState;

  void Maps_GetWorldDataStub();
  void Maps_SetConnectedStub();
  void Maps_RequestStatsStub();
  void Maps_RotateCheckStub();

  Game::G_GlassData* Maps_GetWorldData();
  int Maps_TriggerReconnectForMap(Game::msg_t* msg, const char* mapname);
}

namespace Components
{
  class Maps : public Component
  {
  public:
    class UserMapContainer
    {
    public:
      UserMapContainer() : wasFreed(false), hash(0) {}
      UserMapContainer(const std::string& _mapname) : wasFreed(false), mapname(_mapname)
      {
        ZeroMemory(&this->searchPath, sizeof(this->searchPath));
        this->hash = Maps::GetUsermapHash(this->mapname);
        Maps::ForceRefreshArenas();
      }

      // Note that there is no destructor that frees the iwd. Our user map is
      // static and so is destroyed after IW4's C runtime has shut down, when
      // we can no longer call IW4. So call freeIwd() and clear() explicitly
      // when unloading a map.
      //

      unsigned int getHash() { return this->hash; }
      std::string getName() { return this->mapname; }
      bool isValid() { return !this->mapname.empty(); }
      void clear()
      {
        bool wasValid = this->isValid();
        this->mapname.clear();
        if (wasValid)
        {
          Maps::ForceRefreshArenas();
        }
      }

      void loadIwd();
      void freeIwd();

      void reloadIwd();

      void handlePackfile(void* packfile);

    private:
      bool wasFreed;
      unsigned int hash;
      std::string mapname;
      Game::searchpath_s searchPath;
    };

    Maps();
    ~Maps();

    static void HandleAsSPMap();

    static std::string CurrentMainZone;
    static const char* UserMapFiles[4];

    static bool CheckMapInstalled(const std::string& mapname, bool error = false, bool dlcIsTrue = false);

    // Return the error to show if the map is in a DLC pack we don't have
    // and nullopt otherwise.
    //
    static std::optional<std::string> GetMissingDlcError(const std::string& mapname);

    static UserMapContainer* GetUserMap();
    static unsigned int GetUsermapHash(const std::string& map);

    static Game::XAssetEntry* GetAssetEntryPool();
    static bool IsCustomMap();
    static bool IsUserMap(const std::string& mapname);

    static void ScanCustomMaps();
    static std::string GetArenaPath(const std::string& mapName);
    static const std::vector<std::string>& GetCustomMaps();

    static std::unordered_map<std::string, std::string> ParseCustomMapArena(const std::string& singleMapArena);

  private:
    friend Game::G_GlassData* (::Maps_GetWorldData)();
    friend int (::Maps_TriggerReconnectForMap)(Game::msg_t* msg, const char* mapname);

    class DLC
    {
    public:
      int index;
      std::string name;
      std::vector<std::string> maps;
    };

    struct MapDependencies
    {
      std::vector<std::string> requiredMaps;
      std::pair<std::string, std::string> requiredTeams;
      bool requiresTeamZones;
    };

    static bool SPMap;
    static UserMapContainer UserMap;
    static std::vector<DLC> DlcPacks;

    static std::vector<std::pair<std::string, std::string>> DependencyList;
    static std::vector<std::string> CurrentDependencies;
    static std::vector<std::string> FoundCustomMaps;

    static Dvar::Var RListSModels;

    static void ForceRefreshArenas();

    static void GetBSPName(char* buffer, size_t size, const char* format, const char* mapname);
    static void LoadAssetRestrict(Game::XAssetType type, Game::XAssetHeader asset, const std::string& name, bool* restrict);
    static void LoadMapZones(Game::XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);
    static void UnloadMapZones(Game::XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);

    static void OverrideMapEnts(Game::MapEnts* ents);
    static MapDependencies GetDependenciesForMap(const std::string& map);

    static int IgnoreEntityStub(const char* entity);

    static Game::G_GlassData* GetWorldData();

    static void LoadRawSun();

    static void AddDlc(DLC dlc);
    static void UpdateDlcStatus();

    static void PrepareUsermap(const char* mapname);

    static void (*SV_SpawnServer_Original)(const char* server, int mapIsPreloaded, int savegame, int devmap, int migrate);
    static void SV_SpawnServer_Hk(const char* server, int mapIsPreloaded, int savegame, int devmap, int migrate);
    static void LoadMapLoadscreenStub(Game::XZoneInfo* zoneInfo, unsigned int zoneCount, int sync);
    static void SV_SpawnServer_SetCheats();

    // gsc: map (<map>[, <savepersist>])
    //
    // Queue the map command for the map, the same as x86. This is x86's
    // builtin, which x64 compiles out along with the command (see the
    // constructor).
    //
    static void
    GScr_Map ();

    // Return Game::SV_MapExists() as an int. This replaces x64's
    // SV_MapExists(), which doesn't know about the user maps (see
    // Game::SV_MapExists()).
    //
    static int
    SV_MapExists_Hk (const char* map);

    static int TriggerReconnectForMap(Game::msg_t* msg, const char* mapname);
    static void DownloadsComplete(int localClientNum);
    static void StartMatch(void* party, int localControllerIndex);
    static void LoadNewMapCommand(char* buffer, size_t size, const char* format, const char* mapname, const char* gametype);

    static const char* LoadArenaFileStub(const char* name, char* buffer, int size);

    static void HideModel();
    static void HideModelStub(void* viewInfo);

    static void G_SpawnTurretHook(Game::gentity_s* ent, const char* weaponName, int unk);
    static bool SV_SetTriggerModelHook(Game::gentity_s* ent);
    static unsigned short CM_TriggerModelBounds_Hk(unsigned int brushModelPointer, Game::Bounds* bounds);

    static void GSCr_GetMapArenaInfo();

    static void GSCr_GetMapList();
  };
}
