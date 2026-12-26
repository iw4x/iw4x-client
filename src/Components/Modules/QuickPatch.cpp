#include <Utils/Compression.hpp>

#include "Events.hpp"
#include "QuickPatch.hpp"
#include "Stats.hpp"
#include "TextRenderer.hpp"
#include "Toast.hpp"
#include "Window.hpp"

namespace Components
{
  Game::dvar_t* QuickPatch::g_antilag;

  Dvar::Var QuickPatch::UIMousePitch;

  Dvar::Var QuickPatch::r_customAspectRatio;

  // Unlock everything that a player can unlock.
  //
  // IW4 keeps all of it in the player data, and the menus decide what is
  // locked by reading the player data. So what we do is write the values that
  // a player who has done it all would have, through setPlayerData, the same
  // way the menus change them (see Stats for why x64 has the command at all).
  // That starts with the highest prestige and rank, which take care of most of
  // it, and then goes through the tables for the rest.
  //
  // The rank doesn't cover challenges, which we take past their last tier. It
  // doesn't quite cover killstreaks, since a killstreak that the rank makes
  // available still has to be unlocked in the killstreak menu
  // (popup_unlockconfirm sets killstreakUnlocked when the player confirms).
  // And accolades are not about rank at all: the barracks shows an award as
  // locked for as long as its count is 0. For those we only raise a count of 0
  // to 1, since the other counts are the player's real record and we see no
  // reason to touch them.
  //
  // Then there is the barracks button, which should go away once there is
  // nothing left to unlock. But how would the menu know? It can check the
  // prestige with getplayerdata(), but there are several hundred challenges
  // and menu expressions have no loops. So we work it out here (see
  // CanUnlockStats()) and keep the answer in ui_canUnlockStats, which the
  // barracks has us update with updateCanUnlockStats when it opens. We also
  // update it ourselves once we are done, so that the button goes away right
  // after the player confirms.
  //
  void QuickPatch::UnlockStats()
  {
    if (Dedicated::IsEnabled()) return;

    if (Game::CL_IsCgameInitialized())
    {
      Toast::Show("cardicon_locked", "^1Error", "Not allowed while ingame.", 3000);
      return;
    }

    Command::Execute("setPlayerData prestige 10");
    Command::Execute("setPlayerData experience 2516000");
    Command::Execute("setPlayerData iconUnlocked cardicon_prestige10_02 1");

    ForEachCompletedChallenge([](const char* challenge, int state, int progress)
    {
      Command::Execute(Utils::String::VA("setPlayerData challengeState %s %d", challenge, state));
      Command::Execute(Utils::String::VA("setPlayerData challengeProgress %s %d", challenge, progress));
    });

    ForEachKillstreak([](const char* killstreak)
    {
      Command::Execute(Utils::String::VA("setPlayerData killstreakUnlocked %s 1", killstreak));
    });

    ForEachAward([](const char* award)
    {
      const auto count = Stats::GetPlayerData({"awards", award});

      if (count && *count < 1)
      {
        Command::Execute(Utils::String::VA("setPlayerData awards %s 1", award));
      }
    });

    UpdateCanUnlockStats();
  }

  // Call f with the name of each award in mp/awardTable.csv, which is the list
  // that the barracks shows as accolades.
  //
  void QuickPatch::ForEachAward(const std::function<void(const char* award)>& f)
  {
    Game::StringTable* awardTable = Game::DB_FindXAssetHeader(Game::XAssetType::ASSET_TYPE_STRINGTABLE, "mp/awardTable.csv").stringTable;

    if (!awardTable)
    {
      return;
    }

    for (int i = 0; i < awardTable->rowCount; ++i)
    {
      const char* award = Game::TableLookup(awardTable, i, 1);

      if (*award)
      {
        f(award);
      }
    }
  }

  // Call f with the name of each killstreak that a player can pick. These are
  // the rows of mp/killstreakTable.csv with a positive index in the first
  // column: index 0 is "none" and IW4 doesn't seem to use the rows without
  // an index.
  //
  void QuickPatch::ForEachKillstreak(const std::function<void(const char* killstreak)>& f)
  {
    Game::StringTable* killstreakTable = Game::DB_FindXAssetHeader(Game::XAssetType::ASSET_TYPE_STRINGTABLE, "mp/killstreakTable.csv").stringTable;

    if (!killstreakTable)
    {
      return;
    }

    for (int i = 0; i < killstreakTable->rowCount; ++i)
    {
      if (atoi(Game::TableLookup(killstreakTable, i, 0)) > 0)
      {
        f(Game::TableLookup(killstreakTable, i, 1));
      }
    }
  }

  // Call f with each challenge in mp/allchallengestable.csv, along with the
  // state and the progress that make it completed.
  //
  // A row has the targets of up to 10 tiers in every other column from 6 on,
  // and the first empty column ends them. The state is the tier that the
  // challenge is in, counting from 1 (the menus treat anything lower as 1,
  // so 0 presumably means not started), which makes a completed challenge
  // one tier past the last, with that tier's target as its progress.
  //
  void QuickPatch::ForEachCompletedChallenge(const std::function<void(const char* challenge, int state, int progress)>& f)
  {
    Game::StringTable* challengeTable = Game::DB_FindXAssetHeader(Game::XAssetType::ASSET_TYPE_STRINGTABLE, "mp/allchallengestable.csv").stringTable;

    if (!challengeTable)
    {
      return;
    }

    for (int i = 0; i < challengeTable->rowCount; ++i)
    {
      const char* challenge = Game::TableLookup(challengeTable, i, 0);

      int maxState = 0;
      int maxProgress = 0;

      for (int j = 0; j < 10; ++j)
      {
        int progress = atoi(Game::TableLookup(challengeTable, i, 6 + j * 2));
        if (!progress) break;

        maxState = j + 2;
        maxProgress = progress;
      }

      f(challenge, maxState, maxProgress);
    }
  }

  // Return true if unlockstats would still change something (see UnlockStats()
  // for what it changes).
  //
  // Note that we can't tell without our stats, in which case we say yes and
  // let unlockstats deal with it. Note also that we only count what the
  // player data can store. A table could name something that is missing from
  // the player data (a mod's table, perhaps), and unlockstats can't set that,
  // so counting it would keep the barracks button around for good.
  //
  bool QuickPatch::CanUnlockStats()
  {
    if (!Game::LiveStorage_DoWeHaveStats(0))
    {
      return true;
    }

    const auto prestige = Stats::GetPlayerData({"prestige"});

    if (!prestige || *prestige < Stats::MAX_PRESTIGE || !Stats::IsMaxLevel())
    {
      return true;
    }

    bool r = false;

    ForEachCompletedChallenge([&r](const char* challenge, int state, int)
    {
      if (!r)
      {
        const auto current = Stats::GetPlayerData({"challengeState", challenge});
        r = current && *current < state;
      }
    });

    ForEachKillstreak([&r](const char* killstreak)
    {
      if (!r)
      {
        const auto unlocked = Stats::GetPlayerData({"killstreakUnlocked", killstreak});
        r = unlocked && !*unlocked;
      }
    });

    ForEachAward([&r](const char* award)
    {
      if (!r)
      {
        const auto count = Stats::GetPlayerData({"awards", award});
        r = count && *count < 1;
      }
    });

    return r;
  }

  void QuickPatch::UpdateCanUnlockStats()
  {
    Dvar::Var("ui_canUnlockStats").set(CanUnlockStats());
  }

  Game::dvar_t* QuickPatch::Dvar_RegisterAspectRatioDvar(const char* dvarName, const char** /*valueList*/, int defaultIndex, unsigned __int16 flags, const char* description)
  {
    static const char* r_aspectRatioEnum[] =
    {
      "auto",
      "standard",
      "wide 16:10",
      "wide 16:9",
      "custom",
      nullptr
    };

    // register custom aspect ratio dvar
    QuickPatch::r_customAspectRatio = Dvar::Register<float>("r_customAspectRatio",
      16.0f / 9.0f, 4.0f / 3.0f, 63.0f / 9.0f, flags,
      "Screen aspect ratio. Divide the width by the height in order to get the aspect ratio value. For example: 16 / 9 = 1,77");

    // register enumeration dvar
    return Game::Dvar_RegisterEnum(dvarName, r_aspectRatioEnum, defaultIndex, flags, description);
  }

  void QuickPatch::SetAspectRatio()
  {
    // set the aspect ratio
    Utils::Hook::Set<float>(0x148CCA798, r_customAspectRatio.get<float>());
  }

  bool QuickPatch::SetAutoAspectRatio()
  {
    // Stock "auto" measures the screen (the monitor in fullscreen, the
    // window otherwise) and snaps it by n = round(16 * height / width): 10
    // is 16:10, 11 and up is 4:3, and below 10 is 16:9. Ultrawides land
    // below 10 (3840x1600 and 3440x1440 give 7, 32:9 gives 5) and got a
    // stretched 16:9 picture.
    //
    // The stub sends only n < 9 here: 16 * height / width < 8.5, so wider
    // than about 1.88:1. n = 9 is 16:9 itself (1366x768 gives 8.996) and
    // stays stock.
    //
    // These get the game's own width / height, assuming square pixels. In a
    // window that's what stock measured. In fullscreen it's the mode, so a
    // 16:9 mode on an ultrawide monitor still gets 16:9.
    auto* vidConfig = reinterpret_cast<Game::vidConfig_t*>(0x148CCA780);
    if (!vidConfig->displayWidth || !vidConfig->displayHeight)
    {
      // Stock's 16:9, without dividing by zero
      vidConfig->aspectRatioWindow = 16.0f / 9.0f;
      return true;
    }

    vidConfig->aspectRatioWindow = static_cast<float>(vidConfig->displayWidth) / static_cast<float>(vidConfig->displayHeight);

    // The stub passes this in dl to Dvar_SetBool(wideScreen), which stock
    // sets for 16:10 and 16:9 and clears for 4:3
    return vidConfig->aspectRatioWindow > 4.0f / 3.0f;
  }

  void QuickPatch::FireWeapon_Hk(Game::gentity_s* ent, int gameTime, int eventParm)
  {
    if (!g_antilag->current.enabled)
    {
      gameTime = Game::level->time;
    }

    Utils::Hook::Call<void(Game::gentity_s*, int, int)>(0x1401877D0)(ent, gameTime, eventParm);
  }

  void QuickPatch::FireWeaponMelee_Hk(Game::gentity_s* ent, int gameTime)
  {
    if (!g_antilag->current.enabled)
    {
      gameTime = Game::level->time;
    }

    Utils::Hook::Call<void(Game::gentity_s*, int)>(0x140187DC0)(ent, gameTime);
  }

  void QuickPatch::CL_KeyEvent_OnEscape()
  {
    if (Game::Con_CancelAutoComplete())
    {
      return;
    }

    if (TextRenderer::HandleFontIconAutocompleteKey(0, TextRenderer::FONT_ICON_ACI_CONSOLE, Game::K_ESCAPE))
    {
      return;
    }

    // Close console
    Game::Key_RemoveCatcher(0, ~Game::KEYCATCH_CONSOLE);
  }

  void QuickPatch::R_AddImageToList_Hk(Game::XAssetHeader header, void* data)
  {
    auto* imageList = static_cast<Game::ImageList*>(data);

    assert(imageList->count < ARRAYSIZE(imageList->image));

    if (header.image->texture.basemap)
    {
      imageList->image[imageList->count++] = header.image;
    }
  }

  int QuickPatch::SND_GetAliasOffset(const Game::snd_alias_t* alias)
  {
    // The game looks up the alias's list by its name and walks it without
    // checking that it found one. Note that x64 takes the default asset when
    // there is none, and so do we.
    //
    const auto* list = Game::DB_FindXAssetHeader(Game::ASSET_TYPE_SOUND, alias->aliasName).sound;

    if (Game::DB_IsXAssetDefault(Game::ASSET_TYPE_SOUND, alias->aliasName))
    {
      list = nullptr;
    }

    if (!list)
    {
      Game::Com_Error(Game::ERR_DROP, "SND_GetAliasOffset: Could not find sound alias '%s'", alias->aliasName);
      return 0;
    }

    for (auto i = 0u; i < list->count; ++i)
    {
      if (&list->head[i] == alias)
      {
        return static_cast<int>(i);
      }
    }

    return 0;
  }

  void QuickPatch::Sys_SpawnQuitProcess_Hk()
  {
    if (*Game::sys_exitCmdLine[0] == '\0')
    {
      return;
    }

    const std::filesystem::path workingDir = std::filesystem::current_path();
    const std::wstring binary = Utils::String::Convert(*Game::sys_exitCmdLine);
    const std::wstring commandLine = std::format(L"\"{}\" iw4x --pass \"{}\"", (workingDir / binary).wstring(), Utils::GetLaunchParameters());

    SetEnvironmentVariableA("MW2_INSTALL", workingDir.string().data());
    Utils::Library::LaunchProcess(binary, commandLine, workingDir);
  }

  int QuickPatch::FX_ImpactMarkCallback_Hk(void* context, int pointCount, void* points, int triCount, void* tris, const float* origin, const float* texCoordAxis)
  {
    // Skip the mark if there is no room for it.
    //
    // To make room, the game frees the least recently drawn marks until it
    // has the point and triangle groups as well as the mark it needs. But
    // there are marks it never frees this way (of type 3 with the 0x80 flag
    // set, which it caps at 16 per slot instead) and, if only such marks are
    // left while the groups are still short, it goes on to free a null mark
    // and crashes. So we check that the free groups plus those it can free
    // cover this mark and drop the mark otherwise, the same as the game does
    // when it hits that cap.
    //
    // Note that a point group holds one or two points, so the point count
    // is an upper bound of the groups needed, while a triangle group always
    // holds two triangles.
    //
    constexpr auto markCount = 512;
    constexpr auto noHandle = 0xFFFF;

    const auto& system = *Game::fx_marksSystemPool;

    auto pointsNeeded = pointCount;
    auto trisNeeded = (triCount + 1) / 2;
    auto marksNeeded = system.firstFreeMarkHandle == noHandle ? 1 : 0;

    for (auto* group = system.firstFreePointGroup; group && pointsNeeded > 0; group = group->nextFree) --pointsNeeded;
    for (auto* group = system.firstFreeTriGroup; group && trisNeeded > 0; group = group->nextFree) --trisNeeded;

    for (const auto& mark : std::span(system.marks, markCount))
    {
      if (pointsNeeded <= 0 && trisNeeded <= 0 && marksNeeded <= 0)
      {
        break;
      }

      // Skip free marks and those the game never frees to make room.
      //
      if (mark.frameCountDrawn == -1 || (mark.context[0] == 3 && (mark.context[4] & 0x80)))
      {
        continue;
      }

      --marksNeeded;
      for (auto i = mark.points; i != noHandle; i = system.pointGroups[i].item.next) --pointsNeeded;
      for (auto i = mark.tris; i != noHandle; i = system.triGroups[i].item.next) --trisNeeded;
    }

    if (pointsNeeded > 0 || trisNeeded > 0 || marksNeeded > 0)
    {
      return 0;
    }

    return Game::FX_ImpactMarkCallback(context, pointCount, points, triCount, tris, origin, texCoordAxis);
  }

  void QuickPatch::FX_ShatterGlassPiece_Hk(Game::FxGlassSystem* system, unsigned int piece, void* a3, void* a4, void* a5)
  {
    // Skip the shatter unless the piece is in use (see the patch in the
    // constructor for why it may not be).
    //
    if (piece >= system->pieceWordCount * 32 || (system->isInUse[piece >> 5] & (0x80000000u >> (piece & 31))) == 0)
      return;

    Utils::Hook::Call<void(Game::FxGlassSystem*, unsigned int, void*, void*, void*)>(0x140141550)(system, piece, a3, a4, a5);
  }

  Game::dvar_t* QuickPatch::Dvar_RegisterScoreboardPingText(const char* dvarName, [[maybe_unused]] bool value, [[maybe_unused]] unsigned __int16 flags, const char* description)
  {
    return Game::Dvar_RegisterBool(dvarName, true, Game::DVAR_CHEAT, description);
  }

#ifdef DEBUG
  Game::dvar_t* QuickPatch::Dvar_RegisterDeveloper(const char* dvarName, [[maybe_unused]] int value, int min, int max, unsigned __int16 flags, const char* description)
  {
    return Game::Dvar_RegisterInt(dvarName, 2, min, max, flags, description);
  }

  Game::dvar_t* QuickPatch::Dvar_RegisterDeveloperScript(const char* dvarName, [[maybe_unused]] bool value, unsigned __int16 flags, const char* description)
  {
    return Game::Dvar_RegisterBool(dvarName, true, flags, description);
  }
#endif

  void QuickPatch::CL_InitRef_Hk(Game::GfxConfiguration* config)
  {
    // CL_InitRef() creates a GfxConfiguration with the fullscreen display
    // mode, which r_displayMode then inherits as its default value. So we
    // override the field here to start windowed on the first launch.
    //
    // Note that on x86 the field is a bool that r_fullscreen inherits. x64
    // has the r_displayMode enum in its place, where 2 is windowed.
    //
    config->defaultDisplayMode = 2;

    Window::ApplyDisplayMode();

    // Call original R_ConfigureRenderer()
    Utils::Hook::Call<void(Game::GfxConfiguration* config)>(0x1400334B0)(config);

    Window::SyncDisplayMode();
  }

  void QuickPatch::R_EnumDisplayModes_Hk(unsigned int adapterIndex)
  {
    // Call original R_EnumDisplayModes() to let it register and save available display modes in r_mode
    Utils::Hook::Call<void(unsigned int adapterIndex)>(0x1400316D0)(adapterIndex);

    if (Dvar::Var("g_firstLaunch").get<bool>() == false)
    {
      return;
    }

    if (!(*Game::d3d9))
    {
      return;
    }

    // Get the resolution of the monitor that will be used for the game
    HMONITOR adapterMonitor = (*Game::d3d9)->GetAdapterMonitor(adapterIndex);
    MONITORINFO mi{};
    mi.cbSize = sizeof(MONITORINFO);

    if (!GetMonitorInfoA(adapterMonitor, &mi))
    {
      return;
    }

    const int monitor_width  = mi.rcMonitor.right  - mi.rcMonitor.left;
    const int monitor_height = mi.rcMonitor.bottom - mi.rcMonitor.top;

    Game::dvar_t* r_mode = Game::Dvar_FindVar("r_mode");

    if (!r_mode || !r_mode->domain.enumeration.strings || r_mode->domain.enumeration.stringCount <= 0)
    {
      return;
    }

    int mode_index  = r_mode->current.integer;
    int mode_width  = 0;
    int mode_height = 0;

    for (int i = 0; i < r_mode->domain.enumeration.stringCount; i++)
    {
      const char* mode = r_mode->domain.enumeration.strings[i];

      if (std::sscanf(mode, "%ix%i", &mode_width, &mode_height) == 2)
      {
        if (mode_width == monitor_width && mode_height == monitor_height)
        {
          mode_index = i;
          break;
        }
      }
    }

    Game::Dvar_SetInt(r_mode, mode_index);

    // Move the window to the top-left corner for a fullscreen-like appearance
    Game::dvar_t* vid_xpos = Game::Dvar_FindVar("vid_xpos");
    Game::dvar_t* vid_ypos = Game::Dvar_FindVar("vid_ypos");
    if (vid_xpos) Game::Dvar_SetInt(vid_xpos, 0);
    if (vid_ypos) Game::Dvar_SetInt(vid_ypos, 0);
  }

  QuickPatch::QuickPatch()
  {
    // Note that on x86 we also filter the entities of the CODO maps that are
    // meant for Spec Ops, which only the zones that Zones loads have. The x64
    // build doesn't have Zones.
    //

    // Hook escape handling on open console to change behaviour to close the
    // console instead of only canceling autocomplete.
    //
    // Note that x64 compiles out the call of Con_CancelAutoComplete() here,
    // which the Console component puts back with a stub of its own. We take
    // that place over from it, which is a bit fragile: if the two ever get
    // installed in the other order, then presumably the console's stub wins.
    //
    Utils::Hook(0x1400EE95D, QuickPatch_CL_KeyEvent_ConsoleEscape_Stub, HOOK_JUMP).install()->quick();

    // Intermission time dvar
    Game::Dvar_RegisterFloat("scr_intermissionTime", 10, 0, 120, Game::DVAR_NONE, "Time in seconds before match server loads the next map");

    // Note that x64 passes the client events on to FireWeapon() and
    // FireWeaponMelee() as tail calls, which is why these hooks are jumps.
    //
    g_antilag = Game::Dvar_RegisterBool("g_antilag", true, Game::DVAR_CODINFO, "Perform antilag");
    Utils::Hook(0x140194EBF, FireWeapon_Hk, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140194EDA, FireWeaponMelee_Hk, HOOK_JUMP).install()->quick();

    // Fix out-of-bounds crash in the vehicle effects (0x14029A314)
    //
    // The problem here is that vehicle playerIndex is packed and transmitted
    // as a 5-bit field, which naturally allows for values up to 31 whereas the
    // client array is strictly bounded by MAX_CLIENTS (18).
    //
    // https://github.com/iw4x/iw4x-client/issues/285#issuecomment-3458190361
    //
    // For whatever reason, the original implementation blindly uses this
    // received value as a direct array index, and so we (in some situation)
    // end up with an out-of-bounds memory read/write.
    //
    // NOTE:
    //
    // This is a tentative fix intended to finally address the issue. It may or
    // may not fully resolve the problem depending on underlying conditions not
    // yet accounted for.
    //
    Utils::Hook(0x14029A30D, QuickPatch_VehicleFx_PlayerIndexCheck_Stub, HOOK_CALL).install()->quick();
    Utils::Hook::Nop(0x14029A312, 10);
    Utils::Hook(0x140296DE8, QuickPatch_VehicleCl_SetPlayerIndex_UpdateEntity_Stub, HOOK_CALL).install()->quick();
    Utils::Hook::Nop(0x140296DED, 9);
    Utils::Hook(0x1402967AC, QuickPatch_VehicleCl_SetPlayerIndex_ResetEntity_Stub, HOOK_CALL).install()->quick();
    Utils::Hook::Nop(0x1402967B1, 4);

    // Fix crash when impact marks run out of room.
    //
    // Note that x64 has a second copy of the caller, which passes the
    // callback as well.
    //
    for (const auto place : {0x140151E8C, 0x1401521D5})
    {
      Utils::Hook::Displace(place, 7, 0x140152570, reinterpret_cast<uintptr_t>(Utils::Hook::Relay(place + 7, reinterpret_cast<void*>(QuickPatch::FX_ImpactMarkCallback_Hk))));
    }

    // Fix out-of-bounds write when compass reuses a missile.
    //
    // IW4 keeps 8 compass missiles, 0x1C bytes each. When it reuses one,
    // however, it writes 0x34 bytes, which happens to be CompassVehicle's
    // size, so this is probably a copy and paste mistake.
    //
    // For the last missile this clears hidehud's cmd_function_s, which
    // directly follows the array. We then have a command with NULL name,
    // which console autocomplete dereferences. Its next pointer is NULL as
    // well, so we also lose every command that comes after it. This is why we
    // fix the write and don't just skip such commands.
    //
    // Note that the first three stores already clear the whole missile, so we
    // only remove the other three. Each comes with a lea that nothing else
    // uses.
    //
    Utils::Hook::Nop(0x1400CEF4B, 27);

    // Fix out-of-bounds write when compass reuses a plane.
    //
    // This is similar to missiles above except that a plane is 0x30 bytes, so
    // only the last store's upper half is out of bounds. It clears the next
    // plane's entity number. For the last plane, this is the first
    // CompassVehicle's entityNum.
    //
    // Here we still need the lower half, so we change REX.W to plain REX,
    // which turns this store into a 4-byte one.
    //
    Utils::Hook::Set<BYTE>(0x1400CFF6A, 0x40);

    // Fix glass free list corruption when the game shatters a piece that is
    // not there.
    //
    // To shatter a piece by its id, the game first culls pieces to make room
    // and then looks for an in-use piece with that id. It notes whether it
    // found one but never checks, and the index it passes on comes from an
    // uninitialized stack slot when it didn't. Since the cull may have just
    // freed the piece, this probably happens more often on maps with a lot
    // of glass.
    //
    // With a free piece the shatter splits it and then frees it again. That
    // piece is then on the free list while also in use, so its frame
    // overwrites the free list link and the next allocation crashes on what
    // is usually a float bit pattern.
    //
    // So we change the 'mov r10d, [rsp+3Ch]' that loads the index into an
    // 'or r10d, -1', and our hook skips the shatter for a piece that is not
    // in use.
    //
    Utils::Hook::Set<DWORD>(0x14013E6B9, 0xFFCA8341);
    Utils::Hook::Set<BYTE>(0x14013E6BD, 0x90);
    Utils::Hook(0x14013E80B, QuickPatch::FX_ShatterGlassPiece_Hk, HOOK_CALL).install()->quick();

    // Add ultrawide support: "custom" uses r_customAspectRatio, and "auto"
    // no longer turns screens wider than 16:9 into 16:9
    Utils::Hook(0x14002FF75, QuickPatch::Dvar_RegisterAspectRatioDvar, HOOK_CALL).install()->quick();
    Utils::Hook(0x140031E8D, QuickPatch_SetAspectRatio_Stub, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140031F01, QuickPatch_SetAutoAspectRatio_Stub, HOOK_JUMP).install()->quick();

    // Disable fullscreen mode on first launch
    //
    // Note that x64 inlines CL_InitRef() into CL_Vid_Restart_f(), so we hook
    // both of the R_ConfigureRenderer() calls.
    //
    Utils::Hook(0x1400FBD1D, QuickPatch::CL_InitRef_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x1400FDE44, QuickPatch::CL_InitRef_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x140032772, QuickPatch::R_EnumDisplayModes_Hk, HOOK_CALL).install()->quick();

    // x64 compiles out con_minicon along with the mini console, so we
    // register it the way CG_RegisterDvars() does on x86 (see
    // Game::Con_DrawMiniConsole()). As there, it defaults to on in debug
    // builds.
    //
    Events::OnDvarInit([]
    {
#ifdef _DEBUG
      constexpr auto value = true;
#else
      constexpr auto value = false;
#endif
      Game::con_minicon = Game::Dvar_RegisterBool("con_minicon", value, Game::DVAR_ARCHIVE, "Display the mini console on screen");
    });

    // Note that x64 has two copies of the imagelist command's walk over the
    // images.
    //
    for (const auto place : {0x1400382FD, 0x14003836C})
    {
      Utils::Hook::Displace(place, 7, 0x140037640, reinterpret_cast<uintptr_t>(Utils::Hook::Relay(place + 7, reinterpret_cast<void*>(QuickPatch::R_AddImageToList_Hk))));
    }

    Utils::Hook::PlaceString(0x1400FE0F0, 7, 0x140377EC8, "iw4x-sp.exe");
    Utils::Hook(0x1402A3DBD, QuickPatch::Sys_SpawnQuitProcess_Hk, HOOK_CALL).install()->quick();

    // Fix crash as nullptr goes unchecked
    //
    AssertSize(Game::snd_alias_t, 0x88);
    Utils::Hook(0x14027F090, QuickPatch::SND_GetAliasOffset, HOOK_JUMP).install()->quick();

    // remove system pre-init stuff (improper quit, disk full)
    //
    // Note that WinMain() only goes on if this returns nonzero. On x86 we
    // leave that to whatever eax happens to hold, which apparently works
    // out. Here we would rather not count on our luck, so we return 1.
    //
    Utils::Hook::Set<BYTE>(0x1402A2E00, 0xB8); // mov eax, 1
    Utils::Hook::Set<DWORD>(0x1402A2E01, 1);
    Utils::Hook::Set<BYTE>(0x1402A2E05, 0xC3); // ret

    // Don't delete config files if corrupted
    //
    // Note that on x86 we also clear a flag that the "Invalid external
    // archiving" check sets, but x64 compiles that check out.
    //
    Utils::Hook::Set<BYTE>(0x1401F3EC6, 0xEB);

    // Don't offer to set optimal settings when the hardware seems to have
    // changed. The game compares it to what the config recorded, so it asks
    // on every first start with a new config (say, of a mod) and its prompt
    // ends up hidden behind the splash screen, which looks like a hang. Note
    // that the game still records the new hardware, we only skip asking.
    //
    // x64 inlines the prompt into the check, so we return false right where
    // the prompt starts.
    //
    Utils::Hook::Set<DWORD>(0x1402A4056, 0x2EEBC030); // xor al, al; jmp 0x1402A4088

    // Don't offer to set optimal settings when configure_mp.csv seems to have
    // changed. IW4 compares the file's checksum to sys_configSum, which the
    // config records, so a config saved while a mod's configure_mp.csv was
    // loaded probably gets us this prompt on a later start. As above, IW4
    // still records the new checksum, we only skip asking.
    //
    Utils::Hook::Set<BYTE>(0x1402A39DF, 0xEB); // jmp 0x1402A3A1E

    // hopefully allow alt-tab during game, used at least in alt-enter handling
    Utils::Hook::Set<BYTE>(0x1402A2B50, 0xB0); // mov al, 1
    Utils::Hook::Set<BYTE>(0x1402A2B51, 1);
    Utils::Hook::Set<BYTE>(0x1402A2B52, 0xC3); // ret

    // fs_basegame
    Utils::Hook::PlaceString(0x14027638F, 7, 0x1403C9110, BASEGAME);

    // window title
    Utils::Hook::PlaceString(0x140032832, 7, 0x1403DEBC0, "IW4x: Multiplayer");

    // sv_hostname
    Utils::Hook::PlaceString(0x14023897A, 7, 0x14039D290, "IW4Host");

    // console logo
    Utils::Hook::PlaceString(0x1402A7CB5, 7, 0x1403A8A40, BASEGAME "/images/logo.bmp");

    // splash logo
    Utils::Hook::PlaceString(0x1402A6E87, 7, 0x1403A8978, BASEGAME "/images/splash.bmp");

    // Numerical ping (cg_scoreboardPingText 1)
    //
    // Note that x64 passes the flags in all of r8d, so we register the dvar
    // ourselves.
    //
    Utils::Hook(0x1400E56B4, QuickPatch::Dvar_RegisterScoreboardPingText, HOOK_CALL).install()->quick();

    // increase font sizes for chat on higher resolutions
    constexpr auto float13 = 13.0f;
    constexpr auto float10 = 10.0f;
    Utils::Hook::PlaceData(0x1400D1322, 9, 0x1403E2CD4, &float13, sizeof(float13));
    Utils::Hook::PlaceData(0x1400D134B, 9, 0x1403E2CD0, &float10, sizeof(float10));

    // Enable commandline arguments
    //
    // Note that x64 inlines the check into Com_Init().
    //
    Utils::Hook::Set<BYTE>(0x1401F501E, 0xEB);

    // x64 drops the connection to a server that sends no list of its iwds,
    // as IW4x servers with sv_pure 0 do, with 'Server has modified files'.
    // It also drops it if we lack one of the server's referenced iwds, or
    // hold it in another version, with '<iwd> is different from the
    // server'. x86 has neither check, and an x86 server references its own
    // iwds, which an x64 client never has. Could we teach the check which
    // iwds to ignore instead? Perhaps, but x86 gets by without it just fine,
    // so we make the jumps past both errors unconditional (see also
    // Compatibility).
    //
    Utils::Hook::Set<BYTE>(0x1401002B5, 0xEB); // CL_ParseGamestate
    Utils::Hook::Set<BYTE>(0x1400F88D1, 0xEB); // CL_ParseGamestate (its iwd check)

    // remove limit on IWD file loading
    Utils::Hook::Nop(0x14027338F, 2);

    // x64 also only loads an iwd that isn't localized if it's named
    // iw_NN.iwd with NN at most 23. Presumably that's how the later revision
    // keeps stray iwds out, but x86 doesn't check it, and the check would
    // leave out all of ours. So we jump over it, straight to where the iwd
    // gets loaded.
    //
    Utils::Hook::Set<BYTE>(0x14027357F, 0xEB); // jmp 0x1402735FD
    Utils::Hook::Set<BYTE>(0x140273580, 0x1402735FD - (0x14027357F + 2));

    // Fix stats sleeping
    //
    // On x86 we return from the DNS lookup of the stats server. x64 inlines
    // the frame that follows it into the lookup, so we skip to that instead.
    //
    Utils::Hook::Set<BYTE>(0x14024B307, 0xEB);
    Utils::Hook(0x1401ADD54, 0x1401ADEC8, HOOK_JUMP).install()->quick();

    // Remove the 'impure stats' check, the same as on x86. Once we load a
    // script that IW4 doesn't ship, it refuses to change the stats from
    // script: setPlayerData() and createLootMail() raise a script error
    // instead. So a script mod's bots never get their rank and player card,
    // and without developer_script we don't even see the error.
    //
    Utils::Hook::Set<BYTE>(0x14021D150, 0x33); // xor eax, eax
    Utils::Hook::Set<BYTE>(0x14021D151, 0xC0);
    Utils::Hook::Set<BYTE>(0x14021D152, 0xC3); // ret

    // Note that on x86 we also remove the activeAction execution and the bind
    // protection, neither of which x64 has.
    //

    // Bring back sv_pure, defaulting to 0 the same as on x86.
    //
    // x64 compiles the dvar out but not the checks, which now read a
    // constant 1 through a pointer (0x140423E48), so every server is pure.
    // A pure server lists its iwds and drops any client that references an
    // iwd outside the list (EXE_UNPURECLIENTDETECTED). And since reading a
    // file other than a .cfg, .menu, and the like from one of our iwds counts
    // as referencing it, which the raw weapon files do, even the host's own
    // client of a private match ends up dropped. So we register the dvar the
    // way x86 does and point the game at its value instead.
    //
    // Note that the pointer at 0x14041F030 refers to the same constant, but
    // as far as we can tell it's another folded dvar that merely happens to
    // be 1 as well, so we leave it alone.
    //
    {
      auto* sv_pure (Dvar::Register<bool>("sv_pure", false, Game::DVAR_CODINFO | Game::DVAR_SERVERINFO, "Cannot use modified IWD files").get<Game::dvar_t*>());
      Utils::Hook::Set<bool*>(0x140423E48, &sv_pure->current.enabled);
    }

    // require Windows 6 (Vista)
    Utils::Hook::Set<BYTE>(0x1402A3B1B, 6);
    Utils::Hook::Set<char>(0x1403A8496, '6');

    // Note that on x86 we also disable the 'ignoring asset' notices, which
    // x64 doesn't print in the first place.
    //

    // disable migration_dvarErrors
    Utils::Hook::Set<BYTE>(0x1401F552E, 0);

    // allow joining 'developer 1' servers
    Utils::Hook::Set<BYTE>(0x140196156, 0xEB);

    // fs_game fixes
    //
    // Note that on x86 we make G_GetWeaponIndexForName() load the weapons
    // from the fastfiles with fs_game set too, where the game would load
    // them from the raw files. x64 has no raw file loading for them and
    // always does so in BG_GetWeaponIndexForName().
    //

    // filesystem init default_mp.cfg check
    Utils::Hook::Nop(0x1402765E5, 5);
    Utils::Hook::Nop(0x1402765F6, 5);
    Utils::Hook::Set<WORD>(0x1402765FD, 0xE990);

    // vid_restart when ingame
    Utils::Hook::Nop(0x1400FDB85, 6);

    // Note that on x86 we also filter the 'dvar set' and 'sending splash
    // open' lines out of the log, which x64 compiles out.
    //

    // intro stuff
    Utils::Hook::Nop(0x1401F568B, 5); // Don't show legals
    Utils::Hook::Nop(0x1401F5699, 5); // Don't reset the intro dvar
    Utils::Hook::Displace(0x1401F566F, 7, 0x14038B2E0, 0x14038B2E4); // "cinematic IW_logo\n"
    Utils::Hook::PlaceString(0x140035C6C, 7, 0x1403DED28, "%s/" BASEGAME "/video/%s.bik");
    Utils::Hook::Displace(0x140035CAA, 7, 0x1403DED40, 0x1403DED28);

    // Redirect logs
    //
    // Note that x64 compiles out the console log, which we bring back in its
    // place (see Game::Com_PrintMessage()).
    //
    Utils::Hook::PlaceString(0x14019D8FD, 7, 0x140386E68, "logs/games_mp.log");
    Game::logFileName = "logs/console_mp.log";

    // Rename config
    for (const auto place : {0x1401E7216, 0x1401F3ECF, 0x1401F3F4C, 0x1401F51A7, 0x1402766A7})
    {
      Utils::Hook::PlaceString(place, 7, 0x14038ABB0, CLIENT_CONFIG);
    }

    // Disable profile system
    //
    // Note that on x86 the patch for GamerProfile_SetPercentCompleteMP is
    // really at the fadein menu script handler, which we patch the same way.
    // The label looks like a mistake, but we kept the patch rather than
    // guess.
    //
    // @@ That presumably meant 0x450A80 (0x1400F15B0 on x64), which only
    //    saves through GamerProfile_SaveProfile.
    //
    Utils::Hook::Nop(0x1400FBC10, 5); // GamerProfile_RegisterDvars
    Utils::Hook::Nop(0x1401F439A, 5); // GamerProfile_UpdateSystemDvars
    Utils::Hook::Set<BYTE>(0x1400F1190, 0xC3); // GamerProfile_SaveProfile
    Utils::Hook::Set<BYTE>(0x1400F1820, 0xC3); // GamerProfile_UpdateSystemVarsFromProfile
    Utils::Hook::Set<BYTE>(0x1400F0CD0, 0xC3); // GamerProfile_UpdateProfileAndSaveIfNeeded
    Utils::Hook::Set<BYTE>(0x14025AC60, 0xC3); // fadein

    // Profile reading
    //
    // x64 inlines the reading into GamerProfile_LogInProfile() and doesn't
    // print its error. On x86 the reading fails, which marks the profile as
    // unread and skips parsing it. So we do the same by hand and skip to
    // where it leaves the critical section. Messing with a critical section
    // like this feels a bit risky, which is why we make sure to still leave
    // it.
    //
    Utils::Hook::Set<DWORD>(0x1400F0B81, 0x0146C641); // mov byte ptr [r14+1], 1
    Utils::Hook::Set<BYTE>(0x1400F0B85, 1);
    Utils::Hook(0x1400F0B86, 0x1400F0C73, HOOK_JUMP).install()->quick();

    // GamerProfile_RegisterCommands
    //
    // Note that x64 has 10 of the 15 profile commands, which we point at
    // nullsub_1.
    //
    for (const auto& [place, handler] : {std::pair{0x1400F0F6B, 0x1400F0D40}, // profile_menuDvarsSetup
                                         std::pair{0x1400F0F85, 0x1400F0CD0}, // profile_menuDvarsFinish
                                         std::pair{0x1400F0F9F, 0x1400F1870}, // profile_toggleInvertedPitch
                                         std::pair{0x1400F0FB9, 0x1400F2100}, // profile_setViewSensitivity
                                         std::pair{0x1400F0FD3, 0x1400F2060}, // profile_setButtonsConfig
                                         std::pair{0x1400F0FED, 0x1400F20C0}, // profile_setSticksConfig
                                         std::pair{0x1400F1007, 0x1400F03D0}, // profile_toggleAutoAim
                                         std::pair{0x1400F1021, 0x1400F20A0}, // profile_SetHasEverPlayed_MainMenu
                                         std::pair{0x1400F103B, 0x1400F2160}, // profile_setVolume
                                         std::pair{0x1400F1055, 0x1400F21D0}}) // profile_toggleCanSkipOffensiveMissions
    {
      Utils::Hook::Displace(place, 7, handler, 0x140080E30);
    }

    // Patch SV_IsClientUsingOnlineStatsOffline
    Utils::Hook::Set<BYTE>(0x140236F00, 0x33); // xor eax, eax
    Utils::Hook::Set<BYTE>(0x140236F01, 0xC0);
    Utils::Hook::Set<BYTE>(0x140236F02, 0xC3); // ret

    // Fix mouse lag
    Utils::Hook::Nop(0x1402A90C8, 6);
    Scheduler::Loop([]
    {
      SetThreadExecutionState(ES_DISPLAY_REQUIRED);
    }, Scheduler::Pipeline::RENDERER);

    // Fix mouse pitch adjustments
    UIMousePitch = Dvar::Register<bool>("ui_mousePitch", false, Game::DVAR_ARCHIVE, "");
    UIScript::Add("updateui_mousePitch", []([[maybe_unused]] const UIScript::Token& token, [[maybe_unused]] const Game::uiInfo_s* info)
    {
      if (UIMousePitch.get<bool>())
      {
        Game::Dvar_SetFloatByName("m_pitch", -0.022f);
      }
      else
      {
        Game::Dvar_SetFloatByName("m_pitch", 0.022f);
      }
    });

    Command::Add("unlockstats", QuickPatch::UnlockStats);

    Dvar::Register<bool>("ui_canUnlockStats", true, Game::DVAR_NONE, "Whether unlockStats has anything left to unlock");
    Command::Add("updateCanUnlockStats", QuickPatch::UpdateCanUnlockStats);

    // The x64 build doesn't register quit (not sure why, the string is gone
    // too). Com_Quit_f() itself is still there, so we bring the command back
    // as x86 has it.
    //
    Command::Add("quit", []
    {
      Game::Com_Quit_f();
    });

    // The x64 build also doesn't register vstr. Here Cmd_Vstr_f() is gone as
    // well, so we reimplement it. Note that we have to insert the text so that
    // it's executed before any commands that are already in the buffer.
    //
    // Note also that x86 accepts enum dvars but then uses their index as a
    // string pointer. We use the enum string instead.
    //
    Command::Add("vstr", [](const Command::Params* params)
    {
      if (params->size() != 2)
      {
        Logger::Print("vstr <variablename> : execute a variable command\n");
        return;
      }

      const auto* name = params->get(1);
      const auto* dvar = Game::Dvar_FindVar(name);

      if (!dvar)
      {
        Logger::Print("{} doesn't exist\n", name);
        return;
      }

      if (dvar->type != Game::DVAR_TYPE_STRING && dvar->type != Game::DVAR_TYPE_ENUM)
      {
        Logger::Print("{} is not a string-based dvar\n", dvar->name);
        return;
      }

      const auto text = std::format("{}\n", Game::Dvar_DisplayableValue(dvar));
      Game::Cbuf_InsertText(0, text.data());
    });

    // The same goes for openScriptMenu, which sends a script menu response
    // without opening the menu. What we have left is the menus'
    // scriptmenuresponse action, which sends its response in the same way
    // except that it uses the current menu's name. So we follow x86 here but
    // use the same check as this action to see if responses are allowed.
    //
    // Note that if the server hasn't precached this menu, then x86 still
    // sends the response, with -1 as the menu's index.
    //
    Command::Add("openScriptMenu", [](const Command::Params* params)
    {
      AssertOffset(Game::clientStatic_t, uiStarted, 0x110);
      AssertOffset(Game::clientStatic_t, serverId, 0x40D3C);

      constexpr int firstScriptMenu = 0x995; // First script menu configstring.
      constexpr int maxScriptMenus = 32;

      if (params->size() != 3)
      {
        Logger::Print("USAGE: openscriptmenu <parent menu name> <script menu response>\n");
        Logger::Print("EXAMPLE: openscriptmenu ingame changeweapon\n");
        return;
      }

      if (!Utils::Hook::Call<bool(int)>(0x14026A2C0)(0) || !Game::cls->uiStarted)
      {
        return;
      }

      int menu = -1;
      for (int i = 0; i < maxScriptMenus; ++i)
      {
        const char* name = Game::CL_GetConfigString(firstScriptMenu + i);

        if (*name != '\0' && Game::I_stricmp(params->get(1), name) == 0)
        {
          menu = i;
          break;
        }
      }

      const auto text = std::format("cmd mr {} {} {}\n", Game::cls->serverId, menu, params->get(2));
      Game::Cbuf_AddText(0, text.data());
    });

#ifdef DEBUG_MAT_LOG
    AssetHandler::OnLoad([](Game::XAssetType type, Game::XAssetHeader asset, const std::string& /*name*/, bool* /*restrict*/)
    {
      if (type == Game::XAssetType::ASSET_TYPE_GFXWORLD)
      {
        std::string buffer;

        for (unsigned int i = 0; i < asset.gfxWorld->dpvs.staticSurfaceCount; ++i)
        {
          buffer.append(Utils::String::VA("%s\n", asset.gfxWorld->dpvs.surfaces[asset.gfxWorld->dpvs.sortedSurfIndex[i]].material->info.name));
        }

        Utils::IO::WriteFile("userraw/logs/matlog.txt", buffer);
      }
    });
#endif

    // Debug patches
#ifdef DEBUG
    // ui_debugMode 1
    //Utils::Hook::Set<bool>(0x6312E0, true);

    // developer 2
    //
    // Note that x64 has the default value in all of edx, so we register the
    // dvars ourselves.
    //
    Utils::Hook(0x14002FE74, QuickPatch::Dvar_RegisterDeveloper, HOOK_CALL).install()->quick();
    Utils::Hook(0x1400D8EC2, QuickPatch::Dvar_RegisterDeveloper, HOOK_CALL).install()->quick();
    Utils::Hook(0x1401F4A2A, QuickPatch::Dvar_RegisterDeveloper, HOOK_CALL).install()->quick();

    // developer_Script 1
    Utils::Hook(0x1401F4A49, QuickPatch::Dvar_RegisterDeveloperScript, HOOK_CALL).install()->quick();

    // Note that on x86 we also disable cheat protection for dvars here. On
    // x64 we keep it (see Dvar::Dvar_SetVariant_Hk()).
    //
#else
    // Note that on x86 we also remove the missing tag message, which x64
    // compiles out.
    //
#endif

    // Skip the intro if asked to, and if the command line starts a map
    // (+map, +devmap): the player wants to play it, not watch the intro first.
    //
    const std::string_view commandLine(GetCommandLineA());

    if (Flags::HasFlag("nointro")                           ||
        commandLine.find("+map ") != std::string_view::npos ||
        commandLine.find("+devmap ") != std::string_view::npos)
    {
      Utils::Hook::Set<BYTE>(0x1401F566D, 0xEB);
    }
  }
}

void QuickPatch_SetAspectRatio()
{
  Components::QuickPatch::SetAspectRatio();
}

bool QuickPatch_SetAutoAspectRatio()
{
  return Components::QuickPatch::SetAutoAspectRatio();
}

void QuickPatch_CL_KeyEvent_OnEscape()
{
  Components::QuickPatch::CL_KeyEvent_OnEscape();
}
