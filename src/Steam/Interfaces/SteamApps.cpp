#include "SteamApps.hpp"

#include <algorithm>  // ranges::find(), ranges::all_of()
#include <filesystem>
#include <string>

using namespace std;

namespace Steam
{
  namespace
  {
    namespace fs = std::filesystem;

    // Steam installs MW2's two map packs, Stimulus and Resurgence, as DLC
    // apps and puts their fastfiles into zone/dlc next to the game. These
    // are each pack's files, as Steam ships them.
    //
    struct map_pack
    {
      unsigned int app;            // Steam app id.
      const char* const files[10];
    };

    const map_pack map_packs[] =
    {
      {10195, {"mp_compact.ff",     "mp_compact_load.ff",
               "mp_complex.ff",     "mp_complex_load.ff",
               "mp_crash.ff",       "mp_crash_load.ff",
               "mp_overgrown.ff",   "mp_overgrown_load.ff",
               "mp_storm.ff",       "mp_storm_load.ff"}},
      {10196, {"mp_abandon.ff",     "mp_abandon_load.ff",
               "mp_fuel2.ff",       "mp_fuel2_load.ff",
               "mp_strike.ff",      "mp_strike_load.ff",
               "mp_trailerpark.ff", "mp_trailerpark_load.ff",
               "mp_vacant.ff",      "mp_vacant_load.ff"}}
    };

    // Return the directory Steam puts the map packs into, that is, zone/dlc
    // next to the game executable. Return an empty path if we can't get the
    // executable's path.
    //
    // Note that we go by the executable since a launcher can start us in
    // another working directory.
    //
    fs::path
    map_pack_directory ()
    {
      // Windows paths are at most 32767 characters long, so the module name
      // always fits.
      //
      wstring p (32768, L'\0');
      const DWORD n (GetModuleFileNameW (nullptr,
                                         p.data (),
                                         static_cast<DWORD> (p.size ())));

      if (n == 0 || n == p.size ())
        return {};

      p.resize (n);
      return fs::path (p).parent_path () / "zone" / "dlc";
    }
  }

  bool Apps::BIsSubscribed()
  {
    return true;
  }

  bool Apps::BIsLowViolence()
  {
    return false;
  }

  bool Apps::BIsCybercafe()
  {
    return false;
  }

  bool Apps::BIsVACBanned()
  {
    return false;
  }

  const char* Apps::GetCurrentGameLanguage()
  {
    return "english";
  }

  const char* Apps::GetAvailableGameLanguages()
  {
    return "english";
  }

  bool Apps::BIsSubscribedApp([[maybe_unused]] unsigned int appID)
  {
    return true;
  }

  bool Apps::
  BIsDlcInstalled (unsigned int id)
  {
    // x64 registers Steam's map packs with the game only if this says they
    // are installed, and the map command then refuses their maps unless
    // they are (see the game's Content_Init()). There is no Steam for us to
    // ask, so we report a pack installed when all its files are where Steam
    // puts them. Note that x86 never asks, since it has no such check.
    //
    const auto i (ranges::find (map_packs, id, &map_pack::app));

    if (i == ranges::end (map_packs))
      return false;

    const fs::path d (map_pack_directory ());

    if (d.empty ())
      return false;

    return ranges::all_of (i->files, [&d] (const char* f)
    {
      error_code ec;
      return fs::is_regular_file (d / f, ec);
    });
  }

  unsigned int Apps::GetEarliestPurchaseUnixTime(unsigned int /*nAppID*/)
  {
    return 0;
  }

  bool Apps::BIsSubscribedFromFreeWeekend()
  {
    return false;
  }

  int Apps::GetDLCCount()
  {
    return 0;
  }

  bool Apps::BGetDLCDataByIndex(int /*iDLC*/, unsigned int* /*pAppID*/, bool* /*pbAvailable*/, char* /*pchName*/, int /*cchNameBufferSize*/)
  {
    return false;
  }

  void Apps::InstallDLC(unsigned int /*nAppID*/)
  {
  }

  void Apps::UninstallDLC(unsigned int /*nAppID*/)
  {
  }

  void Apps::RequestAppProofOfPurchaseKey(unsigned int /*nAppID*/)
  {
  }

  uint64_t Apps::RegisterActivationCode(const char* /*pchActivationCode*/)
  {
    return 0;
  }
}
