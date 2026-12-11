#include "Debug.hpp"
#include "Events.hpp"
#include "TextRenderer.hpp"
#include "Vote.hpp"

#include "Game/Engine/ScopedCriticalSection.hpp"

namespace Components
{
  const Game::dvar_t* Debug::DebugOverlay;
  const Game::dvar_t* Debug::BugName;

  const Game::dvar_t* Debug::PlayerDebugHealth;

  const char* Debug::PMFlagsValues[] =
  {
    "PMF_PRONE",
    "PMF_DUCKED",
    "PMF_MANTLE",
    "PMF_LADDER",
    "PMF_SIGHT_AIMING",
    "PMF_BACKWARDS_RUN",
    "PMF_WALKING",
    "PMF_TIME_HARDLANDING",
    "PMF_TIME_KNOCKBACK",
    "PMF_PRONEMOVE_OVERRIDDEN",
    "PMF_RESPAWNED",
    "PMF_FROZEN",
    "PMF_LADDER_FALL",
    "PMF_JUMPING",
    "PMF_SPRINTING",
    "PMF_SHELLSHOCKED",
    "PMF_MELEE_CHARGE",
    "PMF_NO_SPRINT",
    "PMF_NO_JUMP",
    "PMF_REMOTE_CONTROLLING",
    "PMF_ANIM_SCRIPTED",
    "PMF_UNK1",
    "PMF_DIVING",
  };

  const char* Debug::POFlagsValues[] =
  {
    "POF_INVULNERABLE",
    "POF_REMOTE_EYES",
    "POF_LASER_ALTVIEW",
    "POF_THERMAL_VISION",
    "POF_THERMAL_VISION_OVERLAY_FOF",
    "POF_REMOTE_CAMERA_SOUNDS",
    "POF_ALT_SCENE_REAR_VIEW",
    "POF_ALT_SCENE_TAG_VIEW",
    "POF_SHIELD_ATTACHED_TO_WORLD_MODEL",
    "POF_DONT_LERP_VIEWANGLES",
    "POF_EMP_JAMMED",
    "POF_FOLLOW",
    "POF_PLAYER",
    "POF_SPEC_ALLOW_CYCLE",
    "POF_SPEC_ALLOW_FREELOOK",
    "POF_AC130",
    "POF_COMPASS_PING",
    "POF_ADS_THIRD_PERSON_TOGGLE",
  };

  const char* Debug::PLFlagsValues[] =
  {
    "PLF_ANGLES_LOCKED",
    "PLF_USES_OFFSET",
    "PLF_WEAPONVIEW_ONLY",
  };

  const char* Debug::PEFlagsValues[] =
  {
    "EF_NONSOLID_BMODEL",
    "EF_TELEPORT_BIT",
    "EF_CROUCHING",
    "EF_PRONE",
    "EF_UNK1",
    "EF_NODRAW",
    "EF_TIMED_OBJECT",
    "EF_VOTED",
    "EF_TALK",
    "EF_FIRING",
    "EF_TURRET_ACTIVE_PRONE",
    "EF_TURRET_ACTIVE_DUCK",
    "EF_LOCK_LIGHT_VIS",
    "EF_AIM_ASSIST",
    "EF_LOOP_RUMBLE",
    "EF_LASER_SIGHT",
    "EF_MANTLE",
    "EF_DEAD",
    "EF_ADS",
    "EF_NEW",
    "EF_VEHICLE_ACTIVE",
    "EF_JAMMING",
    "EF_COMPASS_PING",
    "EF_SOFT",
  };

  const char Debug::StrButtons[] =
  {
    '\x01', '\x02', '\x03', '\x04', '\x05', '\x06', '\x0E', '\x0F', '\x10',
    '\x11', '\x12', '\x13', '\x14', '\x15', '\x16', '\x17', '\0'
  };

  const char Debug::StrTemplate[] = "%s: %s All those moments will be lost in time, like tears in rain.";

  std::string Debug::BuildPMFlagsString(const Game::playerState_s* ps)
  {
    std::string result;

    for (size_t i = 0; i < ARRAYSIZE(PMFlagsValues); ++i)
    {
      result.append(Utils::String::VA("^%c%s\n", ((ps->pm_flags & (1 << i)) == 0) ? '7' : '2', PMFlagsValues[i]));
    }

    return result;
  }

  std::string Debug::BuildPOFlagsString(const Game::playerState_s* ps)
  {
    std::string result;

    for (size_t i = 0; i < ARRAYSIZE(POFlagsValues); ++i)
    {
      result.append(Utils::String::VA("^%c%s\n", ((ps->otherFlags & (1 << i)) == 0) ? '7' : '2', POFlagsValues[i]));
    }

    return result;
  }

  std::string Debug::BuildPLFlagsString(const Game::playerState_s* ps)
  {
    std::string result;

    for (size_t i = 0; i < ARRAYSIZE(PLFlagsValues); ++i)
    {
      result.append(Utils::String::VA("^%c%s\n", ((ps->linkFlags & (1 << i)) == 0) ? '7' : '2', PLFlagsValues[i]));
    }

    return result;
  }

  std::string Debug::BuildPEFlagsString(const Game::playerState_s* ps)
  {
    std::string result;

    for (size_t i = 0; i < ARRAYSIZE(PEFlagsValues); ++i)
    {
      result.append(Utils::String::VA("^%c%s\n", ((ps->eFlags & (1 << i)) == 0) ? '7' : '2', PEFlagsValues[i]));
    }

    return result;
  }

  void Debug::CG_Debug_DrawPSFlags(const int localClientNum)
  {
    const auto* cgameGlob = Game::cgArray;
    auto* const scrPlace = Game::ScrPlace_GetActivePlacement(localClientNum);

    constexpr auto maxChars = 4096;

    auto* const font1 = Game::UI_GetFontHandle(scrPlace, 6, MY_SCALE_2);
    auto* const font2 = Game::UI_GetFontHandle(scrPlace, 6, MY_SCALE2);

    Game::UI_DrawText(scrPlace, "Client View of Flags", maxChars, font2, -60.0f, 0, 1, 1,
      MY_SCALE2, TextRenderer::WHITE_COLOR, 1);

    const auto pmf = BuildPMFlagsString(&cgameGlob->predictedPlayerState);
    Game::UI_DrawText(scrPlace, pmf.data(), maxChars, font1, 30.0f, MY_Y, 1, 1, MY_SCALE_2, TextRenderer::WHITE_COLOR, 3);

    const auto pof = BuildPOFlagsString(&cgameGlob->predictedPlayerState);
    Game::UI_DrawText(scrPlace, pof.data(), maxChars, font1, 350.0f, MY_Y, 1, 1, MY_SCALE_2, TextRenderer::WHITE_COLOR, 3);

    const auto plf = BuildPLFlagsString(&cgameGlob->predictedPlayerState);
    Game::UI_DrawText(scrPlace, plf.data(), maxChars, font1, 350.0f, 250.0f, 1, 1, MY_SCALE_2, TextRenderer::WHITE_COLOR, 3);

    const auto pef = BuildPEFlagsString(&cgameGlob->predictedPlayerState);
    Game::UI_DrawText(scrPlace, pef.data(), maxChars, font1, 525.0f, MY_Y, 1, 1, MY_SCALE_2, TextRenderer::WHITE_COLOR, 3);
  }

  void Debug::CG_DrawDebugPlayerHealth(const int localClientNum)
  {
    float healtha;
    constexpr float color1[] = {0.0f, 0.0f, 0.0f, 1.0f};
    constexpr float color2[] = {0.0f, 1.0f, 0.0f, 1.0f};

    assert(PlayerDebugHealth->current.enabled);
    const auto* cgameGlob = Game::cgArray;

    if (cgameGlob->predictedPlayerState.stats[0] && cgameGlob->predictedPlayerState.stats[2])
    {
      const auto health = static_cast<float>(cgameGlob->predictedPlayerState.stats[0]) / static_cast<float>(cgameGlob->predictedPlayerState.stats[2]);

      const auto stats = ((health - 1.0f) < 0.0f)
        ? static_cast<float>(cgameGlob->predictedPlayerState.stats[0]) / static_cast<float>(cgameGlob->predictedPlayerState.stats[2])
        : 1.0f;

      healtha = ((0.0f - health) < 0.0f)
        ? stats
        : 0.0f;
    }
    else
    {
      healtha = 0.0f;
    }

    auto* const scrPlace = Game::ScrPlace_GetActivePlacement(localClientNum);
    Game::CL_DrawStretchPic(scrPlace, 10.0f, 10.0f, 100.0f, 10.0f, 1, 1, 0.0f, 0.0f, 1.0f, 1.0f, color1, Game::cgMedia->whiteMaterial);
    Game::CL_DrawStretchPic(scrPlace, 10.0f, 10.0f, 100.0f * healtha, 10.0f, 1, 1, 0.0f, 0.0f, healtha, 1.0f, color2, Game::cgMedia->whiteMaterial);
  }

  void Debug::CG_Debug_DrawFontTest(const int localClientNum)
  {
    char strFinal[0x200]{};

    auto* const scrPlace = Game::ScrPlace_GetActivePlacement(localClientNum);

    auto* const font1 = Game::UI_GetFontHandle(scrPlace, 1, 0.4f);
    auto* const font2 = Game::UI_GetFontHandle(scrPlace, 2, 0.4f);
    auto* const font3 = Game::UI_GetFontHandle(scrPlace, 3, 0.4f);
    auto* const font5 = Game::UI_GetFontHandle(scrPlace, 5, 0.4f);
    auto* const font6 = Game::UI_GetFontHandle(scrPlace, 6, 0.4f);

    sprintf_s(strFinal, StrTemplate, font1->fontName, StrButtons);
    Game::UI_FilterStringForButtonAnimation(strFinal, sizeof(strFinal));
    Game::UI_DrawText(scrPlace, strFinal, std::numeric_limits<int>::max(), font1, MY_X, 10.0f, 1, 1, 0.4f, TextRenderer::WHITE_COLOR, 3);

    sprintf_s(strFinal, StrTemplate, font2->fontName, StrButtons);
    Game::UI_FilterStringForButtonAnimation(strFinal, sizeof(strFinal));
    Game::UI_DrawText(scrPlace, strFinal, std::numeric_limits<int>::max(), font2, MY_X, 35.0f, 1, 1, 0.4f, TextRenderer::WHITE_COLOR, 3);

    sprintf_s(strFinal, StrTemplate, font3->fontName, StrButtons);
    Game::UI_FilterStringForButtonAnimation(strFinal, sizeof(strFinal));
    Game::UI_DrawText(scrPlace, strFinal, std::numeric_limits<int>::max(), font3, MY_X, 60.0f, 1, 1, 0.4f, TextRenderer::WHITE_COLOR, 3);

    sprintf_s(strFinal, StrTemplate, font5->fontName, StrButtons);
    Game::UI_FilterStringForButtonAnimation(strFinal, sizeof(strFinal));
    Game::UI_DrawText(scrPlace, strFinal, std::numeric_limits<int>::max(), font5, MY_X, 85.0f, 1, 1, 0.4f, TextRenderer::WHITE_COLOR, 3);

    sprintf_s(strFinal, StrTemplate, font6->fontName, StrButtons);
    Game::UI_FilterStringForButtonAnimation(strFinal, sizeof(strFinal));
    Game::UI_DrawText(scrPlace, strFinal, std::numeric_limits<int>::max(), font6, MY_X, 110.0f, 1, 1, 0.4f, TextRenderer::WHITE_COLOR, 3);
  }

  // On x86 we draw our debug overlays at the end of CG_DrawDebugOverlays(),
  // which x64 compiles out. So instead we draw them after the call that
  // comes right before where it would have been in CG_Draw2D().
  //
  void Debug::CG_DrawDebugOverlays_Hk(const int localClientNum)
  {
    Utils::Hook::Call<void(int)>(0x1400A8750)(localClientNum);

    assert(DebugOverlay);
    if (!DebugOverlay)
    {
      return;
    }

    switch (DebugOverlay->current.integer)
    {
    case 2:
      CG_Debug_DrawPSFlags(localClientNum);
      break;
    case 5:
      CG_Debug_DrawFontTest(localClientNum);
      break;
    default:
      break;
    }

    if (PlayerDebugHealth->current.enabled)
    {
      CG_DrawDebugPlayerHealth(localClientNum);
    }
  }

  void Debug::Com_Assert_f()
  {
    assert(0 && "a");
  }

  void Debug::Com_Bug_f(const Command::Params* params)
  {
    char newFileName[MAX_PATH]{};
    char to_ospath[MAX_OSPATH]{};
    char from_ospath[MAX_OSPATH]{};
    const char* bug;

    if (!Game::logfile)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "CopyFile failed: logfile wasn't opened\n");
    }

    if (params->size() == 2)
    {
      bug = params->get(1);
    }
    else
    {
      assert(BugName);
      bug = BugName->current.string;
    }

    sprintf_s(newFileName, "%s_%s.log", bug, Game::Live_GetLocalClientName(0));

    Game::Engine::ScopedCriticalSection _(Game::CRITSECT_CONSOLE, Game::Engine::SCOPED_CRITSECT_NORMAL);

    if (Game::logfile)
    {
      Game::FS_FCloseFile(Game::logfile);
      Game::logfile = 0;
    }

    Game::FS_BuildOSPath(Game::Sys_DefaultInstallPath(), "", "logs/console_mp.log", from_ospath);
    Game::FS_BuildOSPath(Game::Sys_DefaultInstallPath(), "", newFileName, to_ospath);
    const auto result = CopyFileA(from_ospath, to_ospath, 0);
    Game::Com_OpenLogFile();

    if (!result)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "CopyFile failed({}) {} {}\n", GetLastError(), "console_mp.log", newFileName);
    }
  }

  void Debug::Com_BugNameInc_f()
  {
    char buf[512]{};

    if (std::strlen(BugName->current.string) < 4)
    {
      Game::Dvar_SetString(BugName, "bug0");
      return;
    }

    if (std::strncmp(BugName->current.string, "bug", 3) != 0)
    {
      Game::Dvar_SetString(BugName, "bug0");
      return;
    }

    const auto n = std::strtol(BugName->current.string + 3, nullptr, 10);
    sprintf_s(buf, "bug%d", n + 1);
    Game::Dvar_SetString(BugName, buf);
  }

  void Debug::CL_InitDebugDvars()
  {
    static const char* debugOverlayNames_0[] =
    {
      "Off",
      "ViewmodelInfo",
      "Playerstate Flags",
      "Entity Counts",
      "Controllers",
      "FontTest",
      nullptr,
    };

    DebugOverlay = Game::Dvar_RegisterEnum("debugOverlay", debugOverlayNames_0, 0, Game::DVAR_NONE, "Toggles the display of various debug info.");
    BugName = Game::Dvar_RegisterString("bug_name", "bug0", Game::DVAR_NONE, "Name appended to the copied console log");
  }

  const Game::dvar_t* Debug::Dvar_Register_PlayerDebugHealth(const char* name, bool value, [[maybe_unused]] std::uint16_t flags, const char* description)
  {
    PlayerDebugHealth = Game::Dvar_RegisterBool(name, value, Game::DVAR_NONE, description);
    return PlayerDebugHealth;
  }

  namespace
  {
    struct trDebugLine_t
    {
      float start[3];
      float end[3];
      float color[4];
      int depthTest;
    };

    struct trDebugString_t
    {
      float xyz[3];
      float color[4];
      float scale;
      char text[96];
    };

    static_assert(sizeof(trDebugLine_t) == 0x2C);
    static_assert(sizeof(trDebugString_t) == 0x80);
    static_assert(offsetof(Game::GfxCmdBufSourceState, viewParms) == 0x13C0);
    static_assert(offsetof(Game::GfxCmdBufSourceState, viewParms3D) == 0x16B0);

    template <typename T, int N>
    struct DebugList
    {
      std::array<T, N> entries;
      std::array<int, N> durations;
      int num = 0;

      void Add(const T& e, const int duration)
      {
        if (num + 1 > N)
          return;

        entries[num] = e;
        durations[num] = duration;
        ++num;
      }

      void Age()
      {
        for (int i (0); i < num;)
        {
          if (--durations[i] > 0)
          {
            ++i;
            continue;
          }

          --num;
          durations[i] = durations[num];
          entries[i] = entries[num];
        }
      }
    };

    DebugList<trDebugLine_t, 2048> serverLines;
    DebugList<trDebugString_t, 128> serverStrings;

    std::mutex debugCopyMutex;
    std::vector<trDebugLine_t> debugLinesCopy;
    std::vector<trDebugString_t> debugStringsCopy;

    unsigned int R_ConvertColorToBytes(const float* color)
    {
      const auto b ([] (const float f) -> unsigned char
      {
        const int i (static_cast<int>(f * 255.0f + 9.313225746154785e-10f));
        return static_cast<unsigned char>(std::clamp(i, 0, 255));
      });

      Game::GfxColor r;
      r.array[0] = b(color[2]);
      r.array[1] = b(color[1]);
      r.array[2] = b(color[0]);
      r.array[3] = b(color[3]);
      return r.packed;
    }

    // Like x86, we age the lists right before the server runs the part of
    // its frame that this function starts and copy them once G_RunFrame()
    // returns. So whatever the scripts add in a frame stays for that frame
    // and the copy never holds a partial frame.
    //
    // Note that x64 inlines x86's SV_RunFrame() into its callers (and we run
    // a copy of it in Threading), so we hook the two functions that every
    // copy calls.
    //
    void(*SV_FrameAging_Original)();
    void(*G_RunFrame_Original)(int);

    void SV_FrameAging_Hk()
    {
      if (Game::cls->rendererStarted)
      {
        serverStrings.Age();
        serverLines.Age();
      }

      SV_FrameAging_Original();
    }

    void G_RunFrame_Hk(const int levelTime)
    {
      G_RunFrame_Original(levelTime);

      if (!Game::cls->rendererStarted)
        return;

      const std::lock_guard l (debugCopyMutex);
      debugLinesCopy.assign(serverLines.entries.begin(), serverLines.entries.begin() + serverLines.num);
      debugStringsCopy.assign(serverStrings.entries.begin(), serverStrings.entries.begin() + serverStrings.num);
    }

    constexpr int maxDebugLineVerts (0xAA5);

    void RB_DrawDebugLines(const std::vector<trDebugLine_t>& lines)
    {
      if (lines.empty())
        return;

      const auto draw ([] (const Game::GfxPointVertex* verts, const int n, const bool depthTest)
      {
        if (n == 0)
          return;

        auto* const material (*Game::rgp_lineMaterial);

        if (!depthTest)
          *Game::rgp_lineMaterial = *Game::rgp_lineMaterialNoDepth;

        Game::RB_DrawLines3D(n / 2, 1, verts);
        *Game::rgp_lineMaterial = material;
      });

      std::array<Game::GfxPointVertex, maxDebugLineVerts + 1> verts;
      int n (0);
      bool depthTest (lines.front().depthTest != 0);

      for (const auto& l: lines)
      {
        if ((l.depthTest != 0) != depthTest || n + 2 > maxDebugLineVerts)
        {
          draw(verts.data(), n, depthTest);
          depthTest = l.depthTest != 0;
          n = 0;
        }

        const auto c (R_ConvertColorToBytes(l.color));
        verts[n] = {{l.start[0], l.start[1], l.start[2]}, {c}};
        verts[n + 1] = {{l.end[0], l.end[1], l.end[2]}, {c}};
        n += 2;
      }

      draw(verts.data(), n, depthTest);
    }

    void RB_DrawDebugStrings(Game::GfxCmdBufSourceState* source, const std::vector<trDebugString_t>& strings)
    {
      if (strings.empty())
        return;

      if (*Game::tessVertexCount != 0)
        Game::RB_EndTessSurface();

      Game::R_Set3D(source);

      const auto& axis (source->viewParms.camera.axis);

      for (const auto& s: strings)
      {
        const float x[3] {axis[1][0] * -s.scale, axis[1][1] * -s.scale, axis[1][2] * -s.scale};
        const float y[3] {axis[2][0] * -s.scale, axis[2][1] * -s.scale, axis[2][2] * -s.scale};

        Game::RB_DrawTextInSpace(s.text, *Game::backEnd_debugFont, s.xyz, x, y, R_ConvertColorToBytes(s.color));
      }
    }

    void RB_DrawDebug(Game::GfxCmdBufSourceState* source)
    {
      Game::R_Set3D(source);

      std::vector<trDebugLine_t> lines;
      std::vector<trDebugString_t> strings;
      {
        const std::lock_guard l (debugCopyMutex);
        lines = debugLinesCopy;
        strings = debugStringsCopy;
      }

      RB_DrawDebugLines(lines);
      RB_DrawDebugStrings(source, strings);

      if (*Game::tessVertexCount != 0)
        Game::RB_EndTessSurface();
    }
  }

  void Debug::G_DebugLine(const float* start, const float* end, const float* color, const bool depthTest, const int duration)
  {
    if (!Game::cls->rendererStarted)
      return;

    trDebugLine_t l {};
    std::memcpy(l.start, start, sizeof(l.start));
    std::memcpy(l.end, end, sizeof(l.end));
    std::memcpy(l.color, color, sizeof(l.color));
    l.depthTest = depthTest;

    serverLines.Add(l, duration);
  }

  void Debug::G_AddDebugString(const float* xyz, const float* color, const float scale, const char* text, const int duration)
  {
    if (!Game::cls->rendererStarted)
      return;

    trDebugString_t s {};
    std::memcpy(s.xyz, xyz, sizeof(s.xyz));
    std::memcpy(s.color, color, sizeof(s.color));
    s.scale = scale;
    strncpy_s(s.text, text, _TRUNCATE);

    serverStrings.Add(s, duration);
  }

  bool Debug::ScoreboardDrawn;

  // On x86 CG_Draw2D() keeps what CG_DrawScoreboard() returns so that it can
  // leave out the mini console and the errors while the scoreboard is up.
  // x64 drops that (it has neither of those to leave out), so we keep it
  // ourselves for our copies of them.
  //
  int Debug::CG_DrawScoreboard_Hk(const int localClientNum)
  {
    const auto r = Utils::Hook::Call<int(int)>(0x1400E3F20)(localClientNum);
    ScoreboardDrawn = r != 0;
    return r;
  }

  // x64 also compiles out what x86 draws in CG_Draw2D() between
  // CG_DrawDebugOverlays() and the say field (the vote, the lagometer, and
  // so on), so we draw all of that right before Con_DrawSay().
  //
  void Debug::CG_Draw2D_Hk(const int localClientNum, const int x, const int y)
  {
    Vote::CG_DrawVote(localClientNum);
    Game::CG_DrawLagometer(localClientNum);
    Game::CG_DrawEntityCount(localClientNum);
    Game::CG_DrawServerBandwidth(localClientNum);
    Game::CG_DrawServerKillcamData(localClientNum);

    if (const auto drawMaterialType = (*Game::cg_drawMaterial)->current.integer)
    {
      Game::CG_DrawMaterial(localClientNum, drawMaterialType);
    }
    else
    {
      Game::AimAssist_DrawDebugOverlay(localClientNum);
    }

    if (!ScoreboardDrawn)
    {
      if (Game::con_minicon->current.enabled)
      {
        Game::Con_DrawMiniConsole(localClientNum, 2, 4, 1.0f);
      }

      Game::Con_DrawErrors(localClientNum, 2, 300, 1.0f);
    }

    Utils::Hook::Call<void(int, int, int)>(0x1400ECEF0)(localClientNum, x, y); // Con_DrawSay
  }

  // And then CG_AddLagometerFrameInfo(), which x86 calls in
  // CG_DrawActiveFrame() once it has set the time. We call it a little
  // before the call we hook, which seems close enough for the lagometer.
  //
  void Debug::CG_DrawActiveFrame_Hk(const int localClientNum)
  {
    Game::CG_AddLagometerFrameInfo(&Game::cgArray[localClientNum]);

    Utils::Hook::Call<void(int)>(0x1400E2A30)(localClientNum);
  }

  Debug::Debug()
  {
    Events::OnDvarInit(CL_InitDebugDvars);

    Utils::Hook(0x1400D0FC9, CG_DrawDebugOverlays_Hk, HOOK_CALL).install()->quick(); // CG_Draw2D
    Utils::Hook(0x1400D0F84, CG_DrawScoreboard_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x1400D0FE6, CG_Draw2D_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x1400B82A4, CG_DrawActiveFrame_Hk, HOOK_CALL).install()->quick();

    // Replace the assert command, which on x64 is an empty function, with
    // ours. The game loads the function with a lea whose 32-bit displacement
    // can't reach our module, so we point it at a relay to ours instead.
    //
    Utils::Hook::Displace(0x1401F547C, 7, 0x140080E30, reinterpret_cast<uintptr_t>(Utils::Hook::Relay(0x1401F5483, reinterpret_cast<void*>(Com_Assert_f))));

    Utils::Hook(0x14008BF72, Dvar_Register_PlayerDebugHealth, HOOK_CALL).install()->quick();

    if (!Dedicated::IsEnabled())
    {
      SV_FrameAging_Original = Utils::Hook::Detour(0x14023BB30, 9, &SV_FrameAging_Hk);
      G_RunFrame_Original = Utils::Hook::Detour(0x14019EA50, 7, &G_RunFrame_Hk);

      Utils::Hook(0x140072C70, RB_DrawDebug, HOOK_CALL).install()->quick();
    }

#ifdef _DEBUG
    Command::Add("bug", Com_Bug_f);
    Command::Add("bug_name_inc", Com_BugNameInc_f);
#endif
  }
}
