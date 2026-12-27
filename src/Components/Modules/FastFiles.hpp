#pragma once

namespace Components
{
  class FastFiles : public Component
  {
  public:
    FastFiles();

    static void AddZonePath(const std::string& path);
    static std::string Current();
    static bool Ready();
    static bool Exists(const std::string& file);
    static bool IsOurZone(std::string_view zone);
    static std::string LocalizedZone();

    // The index of the zone of the mod's fastfile, or -1 when it's not
    // loaded.
    //
    static int ModZoneIndex();

    // The asset of this type and name that the mod's fastfile has, if it has
    // one, even when another zone's asset of the same name is the one the
    // database returns.
    //
    static Game::XAssetHeader FindModZoneAsset(Game::XAssetType type, const char* name);

    // Return true if zone ships with the install (or the current mod), in
    // which case a usermap must never be allowed to take its name.
    //
    static bool IsInstalledZone(const std::string& zone);

    static void LoadLocalizeZones(Game::XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);

    static float GetFullLoadedFraction();

  private:
    static std::atomic<unsigned int> CurrentZone;
    static std::atomic<unsigned int> MaxZones;

    // The index of the mod's zone as of the last time we looked, or -1 (see
    // ModZoneIndex()).
    //
    static std::atomic<int> ModZone;
    static int FindModZoneIndex();

    static bool StreamRead;

    static Dvar::Var g_loadingInitialZones;

    static std::vector<std::string> ZonePaths;
    static std::optional<std::string> GetInstalledZoneLocation(const char* file);

    // Return the user fastfile that IW4 reads for the zone, whose name may
    // end in .ff (see ZoneConvert::UpdateUserZone()). Return nullopt
    // if the zone has none, which is the case for an installed zone.
    //
    static std::optional<std::string>
    GetUserZoneFile (std::string_view zone);

    static const char* GetZoneLocation(const char* file);
    static void LoadInitialZones(Game::XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);
    static void LoadDLCUIZones(Game::XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);
    static void LoadGfxZones(Game::XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);

    static void ReadHeaderStub(unsigned int* header, int size);
    static void ReadVersionStub(unsigned int* version, int size);

    static void LoadZonesStub();

#ifdef DEBUG
    static void LogStreamRead(int len);
#endif


    static void DB_BuildOSPath_FromSource_Default(const char* zoneName, Game::FF_DIR source, unsigned int size, char* filename);
    static void DB_BuildOSPath_FromSource_Custom(const char* zoneName, Game::FF_DIR source, unsigned int size, char* filename);
    static Game::Sys_File Sys_CreateFile_Stub(const char* dir, const char* filename);

    static void Sys_Error_MissingZone (const char* format, const char* zone);
    static void Sys_Error_DirtyDisc (const char* message);
    static bool DB_FileExists_Hk(const char* zoneName, Game::FF_DIR source);

    static void ReallocateZoneList();
  };
}
