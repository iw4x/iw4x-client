#include "Dvar.hpp"
#include "TextRenderer.hpp"

namespace Components
{
  Dvar::Var Dvar::Name;

  Game::Dvar_RegisterNew_t Dvar::Dvar_RegisterNew_Original;
  Game::Dvar_Reregister_t Dvar::Dvar_Reregister_Original;
  Game::Dvar_SetVariant_t Dvar::Dvar_SetVariant_Original;

  Dvar::Var::Var(const std::string& dvarName)
    : dvar_(Game::Dvar_FindVar(dvarName.data()))
  {
    // If the dvar can't be found it will be registered as an empty string dvar
    if (!this->dvar_)
    {
      this->dvar_ = const_cast<Game::dvar_t*>(Game::Dvar_SetFromStringByNameFromSource(dvarName.data(), "", Game::DVAR_SOURCE_INTERNAL));
    }
  }

  template <> Game::dvar_t* Dvar::Var::get()
  {
    return this->dvar_;
  }

  template <> const char* Dvar::Var::get()
  {
    if (!this->dvar_)
    {
      return "";
    }

    if (this->dvar_->type == Game::DVAR_TYPE_STRING || this->dvar_->type == Game::DVAR_TYPE_ENUM)
    {
      if (this->dvar_->current.string)
      {
        return this->dvar_->current.string;
      }
    }

    return "";
  }

  template <> int Dvar::Var::get()
  {
    if (!this->dvar_)
    {
      return 0;
    }

    if (this->dvar_->type == Game::DVAR_TYPE_INT || this->dvar_->type == Game::DVAR_TYPE_ENUM)
    {
      return this->dvar_->current.integer;
    }

    return 0;
  }

  template <> unsigned int Dvar::Var::get()
  {
    if (!this->dvar_)
    {
      return 0;
    }

    if (this->dvar_->type == Game::DVAR_TYPE_INT)
    {
      return this->dvar_->current.unsignedInt;
    }

    return 0;
  }

  template <> float Dvar::Var::get()
  {
    if (!this->dvar_)
    {
      return 0.f;
    }

    if (this->dvar_->type == Game::DVAR_TYPE_FLOAT)
    {
      return this->dvar_->current.value;
    }

    return 0.f;
  }

  template <> bool Dvar::Var::get()
  {
    if (!this->dvar_)
    {
      return false;
    }

    if (this->dvar_->type == Game::DVAR_TYPE_BOOL)
    {
      return this->dvar_->current.enabled;
    }

    return false;
  }

  template <> std::string Dvar::Var::get()
  {
    return this->get<const char*>();
  }

  void Dvar::Var::set(const char* string)
  {
    assert(string);
    assert(this->dvar_->type == Game::DVAR_TYPE_STRING);

    if (this->dvar_)
    {
      Game::Dvar_SetString(this->dvar_, string);
    }
  }

  void Dvar::Var::set(const std::string& string)
  {
    this->set(string.data());
  }

  void Dvar::Var::set(int integer)
  {
    assert(this->dvar_->type == Game::DVAR_TYPE_INT);

    if (this->dvar_)
    {
      Game::Dvar_SetInt(this->dvar_, integer);
    }
  }

  void Dvar::Var::set(float value)
  {
    assert(this->dvar_->type == Game::DVAR_TYPE_FLOAT);

    if (this->dvar_)
    {
      Game::Dvar_SetFloat(this->dvar_, value);
    }
  }

  void Dvar::Var::set(bool enabled)
  {
    assert(this->dvar_->type == Game::DVAR_TYPE_BOOL);

    if (this->dvar_)
    {
      Game::Dvar_SetBool(this->dvar_, enabled);
    }
  }

  void Dvar::Var::setRaw(int integer)
  {
    assert(this->dvar_->type == Game::DVAR_TYPE_INT);

    if (this->dvar_)
    {
      this->dvar_->current.integer = integer;
      this->dvar_->latched.integer = integer;
    }
  }

  void Dvar::Var::setRaw(float value)
  {
    assert(this->dvar_->type == Game::DVAR_TYPE_FLOAT);

    if (this->dvar_)
    {
      this->dvar_->current.value = value;
      this->dvar_->latched.value = value;
    }
  }

  void Dvar::Var::setRaw(bool enabled)
  {
    assert(this->dvar_->type == Game::DVAR_TYPE_BOOL);

    if (this->dvar_)
    {
      this->dvar_->current.enabled = enabled;
      this->dvar_->latched.enabled = enabled;
    }
  }

  template<> Dvar::Var Dvar::Register(const char* dvarName, bool value, std::uint16_t flag, const char* description)
  {
    return Game::Dvar_RegisterBool(dvarName, value, flag, description);
  }

  template<> Dvar::Var Dvar::Register(const char* dvarName, const char* value, std::uint16_t flag, const char* description)
  {
    return Game::Dvar_RegisterString(dvarName, value, flag, description);
  }

  template<> Dvar::Var Dvar::Register(const char* dvarName, int value, int min, int max, std::uint16_t flag, const char* description)
  {
    return Game::Dvar_RegisterInt(dvarName, value, min, max, flag, description);
  }

  template<> Dvar::Var Dvar::Register(const char* dvarName, float value, float min, float max, std::uint16_t flag, const char* description)
  {
    return Game::Dvar_RegisterFloat(dvarName, value, min, max, flag, description);
  }

  // A new dvar takes the description it's registered with, even if that's
  // none, the same as on x86.
  //
  Game::dvar_t* Dvar::Dvar_RegisterNew_Hk(const char* dvarName, unsigned char type, unsigned int flags, const Game::DvarValue* value, const Game::DvarLimits* domain, const char* description)
  {
    Game::dvar_t* dvar (Dvar_RegisterNew_Original(dvarName, type, flags, value, domain, description));
    Game::Dvar_SetDescription(dvar, description);
    return dvar;
  }

  // An existing dvar only takes a description if the registration comes with
  // one, again the same as on x86. Note that this is also how a dvar that a
  // config created (with "External Dvar") gets its real description once the
  // code that owns it registers it.
  //
  void Dvar::Dvar_Reregister_Hk(Game::dvar_t* dvar, const char* dvarName, unsigned char type, unsigned int flags, const Game::DvarValue* resetValue, const Game::DvarLimits* domain, const char* description)
  {
    Dvar_Reregister_Original(dvar, dvarName, type, flags, resetValue, domain, description);

    if (description != nullptr)
    {
      Game::Dvar_SetDescription(dvar, description);
    }

    // Reset cheat-protected dvars, which x86 also does here but x64 doesn't.
    // Without this a dvar that was set before its registration (for example,
    // with +set on the command line) keeps its value.
    //
    if ((dvar->flags & Game::DVAR_CHEAT) && AreCheatsDisabled())
    {
      Game::Dvar_SetVariant(dvar, dvar->reset, Game::DVAR_SOURCE_INTERNAL);
    }
  }

  // Note that sv_cheats is NULL until we register it (see the constructor).
  //
  bool Dvar::AreCheatsDisabled()
  {
    return Game::dvar_cheats && !Game::dvar_cheats->current.enabled && !*Game::dvar_overrideCheatProtection;
  }

  // Check for cheat protection, as on x86. The x64 check ignores sv_cheats, so
  // we disable it and do ours first (see the constructor).
  //
  // Unlike on x86, we also do it in the debug build. Note that
  // Dvar_SetVariant() itself handles read-only and init dvars.
  //
  void Dvar::Dvar_SetVariant_Hk(Game::dvar_t* dvar, Game::DvarValue value, Game::DvarSetSource source)
  {
    if (source == Game::DVAR_SOURCE_EXTERNAL && (dvar->flags & Game::DVAR_CHEAT) && !(dvar->flags & (Game::DVAR_ROM | Game::DVAR_INIT)) && AreCheatsDisabled())
    {
      if (!Game::Dvar_ValuesEqual(dvar->type, dvar->current, value))
      {
        Logger::Print(Game::CON_CHANNEL_SYSTEM, "{} is cheat protected.\n", dvar->name);
      }

      return;
    }

    Dvar_SetVariant_Original(dvar, value, source);
  }

  // Allow fastfile configs to set cheat-protected dvars, as on x86.
  //
  void Dvar::Cmd_Exec_ExecuteBuffer_Hk(int localClientNum, int controllerIndex, const char* buffer, void* execute)
  {
    Game::Dvar_OverrideCheatProtection(true);
    Utils::Hook::Call<void(int, int, const char*, void*)>(0x1401E6D00)(localClientNum, controllerIndex, buffer, execute);
    Game::Dvar_OverrideCheatProtection(false);
  }

  // As above, but for playlist rules.
  //
  void Dvar::Playlist_ExecuteBuffer_Hk(int localClientNum, int controllerIndex, const char* buffer)
  {
    Game::Dvar_OverrideCheatProtection(true);
    Utils::Hook::Call<void(int, int, const char*)>(0x1401E6CF0)(localClientNum, controllerIndex, buffer);
    Game::Dvar_OverrideCheatProtection(false);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterName(const char* dvarName, const char* /*value*/, std::uint16_t flags, const char* description)
  {
    // Name watcher
    if (!Dedicated::IsEnabled())
    {
      Scheduler::Loop([]
      {
        static std::string lastValidName = "Unknown Soldier";
        auto name = Name.get<std::string>();

        // Don't perform any checks if name didn't change
        if (name == lastValidName) return;

        Utils::String::Trim(name);
        auto saneName = TextRenderer::StripAllTextIcons(TextRenderer::StripColors(name));
        if (saneName.size() < 3 || (saneName[0] == '[' && saneName[1] == '{'))
        {
          Logger::PrintError(Game::CON_CHANNEL_ERROR, "Username '{}' is invalid. It must at least be 3 characters long and not appear empty!\n", name);
          Name.set(lastValidName);
        }
        else
        {
          // Note that on x86 we also pass the new name on to our Steam friends.
          // The x64 build can't do that since it has no Steam proxy (see
          // premake5.lua for why).
          //
          lastValidName = name;
        }
      }, Scheduler::Pipeline::CLIENT, 3s); // Don't need to do this every frame
    }

    Name = Register<const char*>(dvarName, "Unknown Soldier", flags | Game::DVAR_ARCHIVE, description);
    return Name.get<Game::dvar_t*>();
  }

  const Game::dvar_t* Dvar::Dvar_RegisterSVNetworkFps(const char* dvarName, int value, int min, int /*max*/, std::uint16_t /*flags*/, const char* description)
  {
    // bump limit up to 1000
    return Game::Dvar_RegisterInt(dvarName, Dedicated::IsEnabled() ? 1000 : value, min, 1000, Game::DVAR_NONE, description);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterDrawFps(const char* dvarName, const char** valueList, int defaultIndex, std::uint16_t flags, const char* description)
  {
    return Game::Dvar_RegisterEnum(dvarName, valueList, defaultIndex, flags | Game::DVAR_ARCHIVE, description);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterAngleSpeedKey(const char* dvarName, float value, float min, float max, std::uint16_t flags, const char* description)
  {
    return Game::Dvar_RegisterFloat(dvarName, value, min, max, flags | Game::DVAR_ARCHIVE, description);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterMaxFps(const char* dvarName, int value, int min, int /*max*/, std::uint16_t flags, const char* description)
  {
    // Register com_maxfps with the maximum of 1000 that x86 gives it. The x64
    // build caps it at 100, which is also why the menu won't go any higher.
    // We also archive it like x86 does, since otherwise the cap you pick is
    // lost on restart.
    //
    return Game::Dvar_RegisterInt(dvarName, value, min, 1000, flags | Game::DVAR_ARCHIVE, description);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterMaxPackets(const char* dvarName, int value, int min, int max, std::uint16_t flags, const char* description)
  {
    // Archive cl_maxpackets, which the game registers without any flags, so
    // that the rate picked in the network options survives a restart.
    //
    return Game::Dvar_RegisterInt(dvarName, value, min, max, flags | Game::DVAR_ARCHIVE, description);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterFov(const char* dvarName, float value, float min, float /*max*/, std::uint16_t flags, const char* description)
  {
    // Register cg_fov with the maximum of 160 that x86 gives it.
    //
    return Game::Dvar_RegisterFloat(dvarName, value, min, 160.0f, flags, description);
  }

  const Game::dvar_t* Dvar::Dvar_RegisterVolume(const char* dvarName, float /*value*/, float min, float /*max*/, std::uint16_t flags, const char* description)
  {
    return Game::Dvar_RegisterFloat(dvarName, 1.0f, min, 1.0f, flags, description);
  }

  void Dvar::SetFromStringByNameSafeExternal(const char* dvarName, const char* string)
  {
    static std::array exceptions =
    {
      "ui_showEndOfGame",
      "systemlink",
      "splitscreen",
      "onlinegame",
      "party_maxplayers",
      "xblive_privateserver",
      "xblive_rankedmatch",
      "ui_mptype",
    };

    for (const auto& entry : exceptions)
    {
      if (!_stricmp(dvarName, entry))
      {
        Game::Dvar_SetFromStringByNameFromSource(dvarName, string, Game::DVAR_SOURCE_INTERNAL);
        return;
      }
    }

    SetFromStringByNameExternal(dvarName, string);
  }

  void Dvar::SetFromStringByNameExternal(const char* dvarName, const char* string)
  {
    Game::Dvar_SetFromStringByNameFromSource(dvarName, string, Game::DVAR_SOURCE_EXTERNAL);
  }

  bool Dvar::AreArchiveDvarsUnprotected()
  {
    static std::optional<bool> flag;

    if (!flag.has_value())
    {
      flag.emplace(Flags::HasFlag("unprotect-dvars"));
    }

    return flag.value();
  }

  bool Dvar::IsSettingDvarsDisabled()
  {
    static std::optional<bool> flag;

    if (!flag.has_value())
    {
      flag.emplace(Flags::HasFlag("protect-dvars"));
    }

    return flag.value();
  }

  void Dvar::DvarSetFromStringByName_Stub(const char* dvarName, const char* value)
  {
    if (IsSettingDvarsDisabled())
    {
      Logger::Debug("Not allowing server to set '{}'", dvarName);
      return;
    }

    // Save the dvar original value if it has the archive flag
    const auto* dvar = Game::Dvar_FindVar(dvarName);
    if (dvar && dvar->flags & Game::DVAR_ARCHIVE)
    {
      if (!AreArchiveDvarsUnprotected())
      {
        Logger::Print(Game::CON_CHANNEL_CONSOLEONLY, "Not allowing server to override saved dvar '{}'\n", dvar->name);
        return;
      }

      Logger::Print(Game::CON_CHANNEL_CONSOLEONLY, "Server is overriding saved dvar '{}'\n", dvarName);
    }

    if (dvar && std::strcmp(dvar->name, "com_errorResolveCommand") == 0)
    {
      Logger::Print(Game::CON_CHANNEL_CONSOLEONLY, "Not allowing server to set '{}'\n", dvar->name);
      return;
    }

    Game::Dvar_SetFromStringByName(dvarName, value);
  }

  const char* Dvar::Dvar_EnumToString_Stub(const Game::dvar_t* dvar)
  {
    assert(dvar);
    assert(dvar->name);
    assert(dvar->type == Game::DVAR_TYPE_ENUM);
    assert(dvar->domain.enumeration.strings);
    assert((dvar->current.integer >= 0 && dvar->current.integer < dvar->domain.enumeration.stringCount) || dvar->current.integer == 0);

    // Fix nullptr crash
    if (!dvar || dvar->domain.enumeration.stringCount == 0)
    {
      return "";
    }

    return dvar->domain.enumeration.strings[dvar->current.integer];
  }

  // Set the party dvar that the party code sets right before party_host, and
  // then set party_host the way that code does when we start hosting.
  //
  void Dvar::Dvar_SetPartyHost(const Game::dvar_t* dvar, bool value)
  {
    Game::Dvar_SetBool(dvar, value);
    Game::Dvar_SetBool(Game::party_host, true);
  }

  // As above, but the way the party code clears party_host when we stop
  // being in a party.
  //
  void Dvar::Dvar_ClearPartyHost(const Game::dvar_t* dvar, bool value)
  {
    Game::Dvar_SetBool(dvar, value);
    Game::Dvar_SetBool(Game::party_host, false);
  }

  // Return the adjusted safe area that getadjustedsafeareahorizontal() and
  // getadjustedsafeareavertical() give to the menus.
  //
  // IW4 takes it from the profile. The menus, however, are placed with the
  // safeArea_adjusted_* dvars as they were when the renderer started. IW4
  // also copies the profile to these dvars on every frame, so we cannot use
  // their current values.
  //
  // In IW4 the two presumably always match since these dvars are read-only.
  // But we allow changing them, for example, from the command line. The XP
  // bar would then start at the new edge but keep its old width, and go off
  // the screen on the right. So we calculate the safe area from the
  // placement that IW4 uses to draw the menus.
  //
  void Dvar::GetAdjustedSafeArea_Hk(float* horizontal, float* vertical)
  {
    const auto* p = Game::ScrPlace_GetActivePlacement(0);

    *horizontal = (p->realAdjustableMax[0] - p->realAdjustableMin[0]) / p->realViewportSize[0];
    *vertical = (p->realAdjustableMax[1] - p->realAdjustableMin[1]) / p->realViewportSize[1];
  }

  Dvar::Dvar()
  {
    // Keep the dvar descriptions, which x64 drops (see
    // Game::Dvar_GetDescription()). Note that this has to come before any
    // dvar gets registered, ours below included, since a description we
    // miss is gone for good. Which is also why Dvar is one of the first
    // components we load.
    //
    Dvar_RegisterNew_Original = Utils::Hook::Detour(0x140284790, 5, &Dvar_RegisterNew_Hk);
    Dvar_Reregister_Original = Utils::Hook::Detour(0x140284FC0, 5, &Dvar_Reregister_Hk);

    // Restore the x86 cheat protection.
    //
    // On x86 cheat-protected dvars can only be set with sv_cheats 1. Fastfile
    // configs and playlist rules are exempt since they override the protection.
    // x64 has no console and ignores sv_cheats. There the override is always
    // on, except when executing a config from disk. So with our console
    // anyone can set these dvars (r_znear, for example).
    //
    // So we turn the override off, keep it off after a config from disk, and
    // turn it on in the same two places as x86. Note that x64 inlines
    // Dvar_IsCheatProtected() into Dvar_SetVariant(), and we make its jump
    // unconditional since Dvar_SetVariant_Hk() replaces it.
    //
    *Game::dvar_overrideCheatProtection = false;
    Utils::Hook::Set<std::uint8_t>(0x1401E7262, 0); // Cmd_Exec_f
    Utils::Hook::Set<std::uint8_t>(0x1402860CF, 0xEB); // Dvar_SetVariant
    Dvar_SetVariant_Original = Utils::Hook::Detour(0x140286030, 5, &Dvar_SetVariant_Hk);

    Utils::Hook(0x1401E72BB, Cmd_Exec_ExecuteBuffer_Hk, HOOK_CALL).install()->quick(); // Cmd_Exec_f

    for (const auto place : {0x14025A550, 0x14025A564, 0x14025A57C})
    {
      Utils::Hook(place, Playlist_ExecuteBuffer_Hk, HOOK_CALL).install()->quick();
    }

    // x64 no longer registers sv_cheats in Dvar_Init() but still reads it by
    // name, so we register it ourselves, with the x86 flags.
    //
    Game::dvar_cheats = Game::Dvar_RegisterBool("sv_cheats", false, Game::DVAR_INIT | Game::DVAR_SYSTEMINFO, "External Dvar");

    // x64 also compiles out party_host, along with the code that sets it, but
    // our components read it to tell whether we host the party. So we bring it
    // back with the x86 flags and set it ourselves.
    //
    Game::party_host = Game::Dvar_RegisterBool("party_host", false, Game::DVAR_ROM, "True if we are the host of the party");

    // The party code sets party_host right after two other party dvars, which
    // x64 still sets, so we hook the second of those calls. We become the host
    // either by starting a party or (as far as we can tell from what surrounds
    // the second call) when the host leaves and hands the party over to us.
    //
    Utils::Hook(0x1401122DF, Dvar_SetPartyHost, HOOK_CALL).install()->quick();   // PartyHost_StartParty
    Utils::Hook(0x140111DB8, Dvar_SetPartyHost, HOOK_CALL).install()->quick();   // Host migration
    Utils::Hook(0x14010C1DC, Dvar_ClearPartyHost, HOOK_CALL).install()->quick(); // Party_StopParty

    // set flags of cg_drawFPS to archive
    //
    // Note that on x64 the registration passes its flags with 'xor r9d, r9d',
    // which leaves no immediate to or the flag into as on x86. So we hook the
    // registration instead.
    //
    Utils::Hook(0x1400D77C3, Dvar_RegisterDrawFps, HOOK_CALL).install()->quick();

    Utils::Hook(0x1400FB284, Dvar_RegisterAngleSpeedKey, HOOK_CALL).install()->quick();

    // set flags of cl_maxpackets to archive (see Dvar_RegisterMaxPackets())
    //
    Utils::Hook(0x1400FB2EC, Dvar_RegisterMaxPackets, HOOK_CALL).install()->quick();

    // un-cheat camera_thirdPersonCrosshairOffset and add archive flags
    Utils::Hook::Xor<std::uint8_t>(0x14008B3E1, Game::DVAR_CHEAT | Game::DVAR_ARCHIVE);

    // un-cheat cg_fov and add archive flags
    Utils::Hook::Xor<std::uint8_t>(0x1400D7637, Game::DVAR_CHEAT | Game::DVAR_ARCHIVE);

    // un-cheat cg_fovscale and add archive flags
    Utils::Hook::Xor<std::uint8_t>(0x1400D7680, Game::DVAR_CHEAT | Game::DVAR_ARCHIVE);

    // un-cheat cg_fovMin and add archive flags
    Utils::Hook::Xor<std::uint8_t>(0x1400D76B7, Game::DVAR_CHEAT | Game::DVAR_ARCHIVE);

    // un-cheat cg_drawGun
    Utils::Hook::Set<std::uint8_t>(0x1400D754C, Game::DVAR_NONE);

    // re-cheat cg_draw2D to prevent stripping the thermal scope's mask overlay via cg_draw2D 0
    Utils::Hook::Or<std::uint8_t>(0x1400D7702, Game::DVAR_CHEAT);

    // un-cheat cg_overheadNamesFarScale
    Utils::Hook::Set<std::uint8_t>(0x1400D92E8, Game::DVAR_NONE);

    // un-cheat cg_overheadNamesSize
    Utils::Hook::Set<std::uint8_t>(0x1400D931D, Game::DVAR_NONE);

    // un-cheat cg_overheadRankSize
    Utils::Hook::Set<std::uint8_t>(0x1400D9376, Game::DVAR_NONE);

    // un-cheat cg_overheadIconSize
    Utils::Hook::Set<std::uint8_t>(0x1400D9352, Game::DVAR_NONE);

    // un-cheat cg_overheadTitleSize
    Utils::Hook::Set<std::uint8_t>(0x1400D93B6, Game::DVAR_NONE);

    // un-cheat cg_overheadNamesGlow
    Utils::Hook::Set<std::uint8_t>(0x1400D93E3, Game::DVAR_NONE);

    // remove archive flags for cg_hudChatPosition
    Utils::Hook::Xor<std::uint8_t>(0x1400D8350, Game::DVAR_ARCHIVE);

    // remove archive flags for sv_hostname
    Utils::Hook::Xor<std::uint32_t>(0x140238976, Game::DVAR_ARCHIVE);

    // remove write protection from fs_game
    Utils::Hook::Xor<std::uint32_t>(0x1402763B2, Game::DVAR_INIT);

    // set cg_fov max to 160.0
    //
    // On x86 we point the registration at our own maximum. On x64 it loads the
    // maximum with a rip-relative movss, which can't reach a constant of ours,
    // so we register the dvar ourselves (see Dvar_RegisterFov()).
    //
    Utils::Hook(0x1400D763B, Dvar_RegisterFov, HOOK_CALL).install()->quick();

    // set com_maxfps max to 1000 (see Dvar_RegisterMaxFps())
    //
    Utils::Hook(0x1401F48F3, Dvar_RegisterMaxFps, HOOK_CALL).install()->quick();

    // set max volume to 1
    //
    // For the same reason as with cg_fov we register profileMenuOption_volume
    // ourselves. Note that the game passes the same register (xmm6) as both
    // the default and the maximum, so we make 1 its default as well, which
    // seems to be what the stock code intended anyway.
    //
    Utils::Hook(0x1400F110D, Dvar_RegisterVolume, HOOK_CALL).install()->quick();

    // un-cheat ui_showList and ui_debugMode
    //
    // Note that on x64 their flags come from 'lea r8d, [rbx+4]' with ebx zero,
    // so the flags are the displacement and that is what we clear the cheat
    // flag from.
    //
    Utils::Hook::Xor<std::uint8_t>(0x14026FADA, Game::DVAR_CHEAT); // ui_showList
    Utils::Hook::Xor<std::uint8_t>(0x14026FD5B, Game::DVAR_CHEAT); // ui_debugMode

    // un-cheat player_breath_fire_delay
    Utils::Hook::Xor<std::uint32_t>(0x14008BDBF, Game::DVAR_CHEAT);

    // un-cheat player_breath_gasp_scale
    Utils::Hook::Xor<std::uint32_t>(0x14008BDF1, Game::DVAR_CHEAT);

    // un-cheat player_breath_gasp_lerp
    Utils::Hook::Xor<std::uint32_t>(0x14008BE5D, Game::DVAR_CHEAT);

    // un-cheat player_breath_gasp_time
    Utils::Hook::Xor<std::uint32_t>(0x14008BD8F, Game::DVAR_CHEAT);

    // Hook dvar 'name' registration
    Utils::Hook(0x1400FB5E5, Dvar_RegisterName, HOOK_CALL).install()->quick();

    // Hook dvar 'sv_network_fps' registration
    Utils::Hook(0x140238D83, Dvar_RegisterSVNetworkFps, HOOK_CALL).install()->quick();

    // un-cheat safeArea_* and add archive flags
    Utils::Hook::Xor<std::uint32_t>(0x1400F2C6B, Game::DVAR_ROM | Game::DVAR_ARCHIVE); //safeArea_adjusted_horizontal
    Utils::Hook::Xor<std::uint32_t>(0x1400F2C9B, Game::DVAR_ROM | Game::DVAR_ARCHIVE); //safeArea_adjusted_vertical
    Utils::Hook::Xor<std::uint8_t>(0x1400F2C06, Game::DVAR_CHEAT | Game::DVAR_ARCHIVE); //safeArea_horizontal
    Utils::Hook::Xor<std::uint8_t>(0x1400F2C3B, Game::DVAR_CHEAT | Game::DVAR_ARCHIVE); //safeArea_vertical

    // Give the menus the safe area from their placement.
    //
    Utils::Hook(0x1400F0990, GetAdjustedSafeArea_Hk, HOOK_JUMP).install()->quick();

    // Don't allow setting cheat protected dvars via menus
    Utils::Hook(0x140261A75, SetFromStringByNameExternal, HOOK_CALL).install()->quick();
    Utils::Hook(0x140261C5D, SetFromStringByNameExternal, HOOK_CALL).install()->quick();
    Utils::Hook(0x140261FFE, SetFromStringByNameExternal, HOOK_CALL).install()->quick();

    // Script_SetDvar
    Utils::Hook(0x14025BFDA, SetFromStringByNameSafeExternal, HOOK_CALL).install()->quick();

    // Item_HandleKey() (the yes/no, dvar enum, slider, and multi items) and
    // the slider cursor. Note that x64 inlines the key handlers of each item
    // type, and they share these calls.
    //
    Utils::Hook(0x14025D97A, SetFromStringByNameExternal, HOOK_CALL).install()->quick();
    Utils::Hook(0x14025DAD5, SetFromStringByNameExternal, HOOK_CALL).install()->quick();
    Utils::Hook(0x140267894, SetFromStringByNameExternal, HOOK_CALL).install()->quick();

    // Hook Dvar_SetFromStringByName inside CG_SetClientDvarFromServer so we can protect dvars
    //
    // Note that x64 inlines CG_SetClientDvarFromServer() into
    // CG_DeployServerCommand(), which is where this call ends up.
    //
    Utils::Hook(0x1400E6EDC, DvarSetFromStringByName_Stub, HOOK_CALL).install()->quick();

    // x64 only lets the server set the 163 stock dvars on a list (it compares
    // a hash of the lowercased name with each entry) and drops any other name
    // without a word, before the call above. x86 has no such list, and IW4x
    // servers set dvars that aren't on it. So we make the name that isn't
    // listed fall through to the call, the same as a listed one, and leave
    // the checks to DvarSetFromStringByName_Stub(), as on x86.
    //
    Utils::Hook::Nop(0x1400E6ED2, 2); // CG_DeployServerCommand

    // Fix crash
    Utils::Hook(0x1402834B0, Dvar_EnumToString_Stub, HOOK_JUMP).install()->quick();

    // x64 compiles out the jump dvars, and the jump code reads constants
    // instead. So we bring them back, with the x86 defaults and limits, and
    // replace the jump code with ours, which reads them (see Game::Jump_Start()
    // and friends). Note that we keep jump_height and jump_slowdownEnable free
    // of the cheat flag, the same as x86 does.
    //
    constexpr std::uint16_t jumpFlags = Game::DVAR_CHEAT | Game::DVAR_CODINFO | Game::DVAR_INTERNAL;
    constexpr std::uint16_t jumpFreeFlags = Game::DVAR_CODINFO | Game::DVAR_INTERNAL;

    Game::jump_height = Game::Dvar_RegisterFloat("jump_height", 39.0f, 0.0f, 1000.0f, jumpFreeFlags, "The maximum height of a player's jump");
    Game::jump_stepSize = Game::Dvar_RegisterFloat("jump_stepSize", 18.0f, 0.0f, 64.0f, jumpFlags, "The maximum step up to the top of a jump arc");
    Game::jump_slowdownEnable = Game::Dvar_RegisterBool("jump_slowdownEnable", true, jumpFreeFlags, "Slow player movement after jumping");
    Game::jump_ladderPushVel = Game::Dvar_RegisterFloat("jump_ladderPushVel", 128.0f, 0.0f, 1024.0f, jumpFlags, "The velocity of a jump off of a ladder");
    Game::jump_spreadAdd = Game::Dvar_RegisterFloat("jump_spreadAdd", 64.0f, 0.0f, 512.0f, jumpFlags, "The amount of spread scale to add as a side effect of jumping");

    Utils::Hook(0x140087240, Game::Jump_ApplySlowdown, HOOK_JUMP).install()->quick();
    Utils::Hook(0x1400872E0, Game::Jump_Check, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140087550, Game::Jump_ClampVelocity, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140087600, Game::Jump_GetStepHeight, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140087660, Game::Jump_IsPlayerAboveMax, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140087680, Game::Jump_GetLandFactor, HOOK_JUMP).install()->quick();
    Utils::Hook(0x1400876E0, Game::Jump_Start, HOOK_JUMP).install()->quick();

    // The same goes for the aim assist dvars: we bring them back with the x86
    // defaults and limits and replace the aim assist code that reads them.
    // Note that, as on x86, we also raise the perk_extendedMeleeRange maximum
    // and say in aim_lockon_strength's description that it's for yaw.
    //
    constexpr std::uint16_t aimSavedFlags = Game::DVAR_CHEAT | Game::DVAR_SAVED;

    // On a client the controller code registers some of these again as
    // player settings: archived and without the cheat flag (see
    // Controller::engine::register_dvars()). It does that in CL_Init(),
    // however, which is after the config has run, and seta refuses to set a
    // cheat protected dvar. So the saved values were written out but never
    // read back. Here we give them the flags they end up with from the
    // start.
    //
    // Note that x86 loses them as well, only differently: it registers them
    // in CG_RegisterDvars(), after the config, and resets an archived value
    // that meets the cheat flag ("Invalid external archiving dvar").
    //
    const std::uint16_t aimPlayerFlags = Dedicated::IsEnabled() ? Game::DVAR_CHEAT : Game::DVAR_ARCHIVE;

    Game::aim_aimAssistRangeScale = Game::Dvar_RegisterFloat("aim_aimAssistRangeScale", 1.0f, 0.0f, 2.0f, aimSavedFlags, "Scales the weapon's aim assist range");
    Game::aim_autoAimRangeScale = Game::Dvar_RegisterFloat("aim_autoAimRangeScale", 1.0f, 0.0f, 2.0f, aimSavedFlags, "Scales the weapon's auto aim range");
    Game::aim_input_graph_enabled = Game::Dvar_RegisterBool("aim_input_graph_enabled", true, aimPlayerFlags, "Use graph for adjusting view input");
    Game::aim_input_graph_debug = Game::Dvar_RegisterBool("aim_input_graph_debug", false, Game::DVAR_CHEAT, "Debug the view input graphs");
    Game::aim_input_graph_index = Game::Dvar_RegisterInt("aim_input_graph_index", 3, 0, 3, aimPlayerFlags, "Which input graph to use");
    Game::aim_turnrate_pitch = Game::Dvar_RegisterFloat("aim_turnrate_pitch", 90.0f, 0.0f, 1080.0f, aimPlayerFlags, "The vertical turn rate for aim assist when firing from the hip");
    Game::aim_turnrate_pitch_ads = Game::Dvar_RegisterFloat("aim_turnrate_pitch_ads", 55.0f, 0.0f, 1080.0f, aimPlayerFlags, "The turn rate up and down for aim assist when aiming down the sight");
    Game::aim_turnrate_yaw = Game::Dvar_RegisterFloat("aim_turnrate_yaw", 260.0f, 0.0f, 1080.0f, aimPlayerFlags, "The horizontal turn rate for aim assist when firing from the hip");
    Game::aim_turnrate_yaw_ads = Game::Dvar_RegisterFloat("aim_turnrate_yaw_ads", 90.0f, 0.0f, 1080.0f, aimPlayerFlags, "The horizontal turn rate for aim assist when aiming down the sight");
    Game::aim_accel_turnrate_enabled = Game::Dvar_RegisterBool("aim_accel_turnrate_enabled", true, aimPlayerFlags, "Enable/disable acceleration of the turnrates");
    Game::aim_accel_turnrate_debug = Game::Dvar_RegisterBool("aim_accel_turnrate_debug", false, Game::DVAR_CHEAT, "Turn on debugging info for the acceleration");
    Game::aim_accel_turnrate_lerp = Game::Dvar_RegisterFloat("aim_accel_turnrate_lerp", 1200.0f, 0.0f, 4000.0f, aimPlayerFlags, "The acceleration of the turnrates");
    Game::aim_slowdown_enabled = Game::Dvar_RegisterBool("aim_slowdown_enabled", true, aimPlayerFlags, "Slowdown the turn rate when the cross hair passes over a target");
    Game::aim_slowdown_debug = Game::Dvar_RegisterBool("aim_slowdown_debug", false, Game::DVAR_CHEAT, "Turn on debugging info for aim slowdown");
    Game::aim_slowdown_region_width = Game::Dvar_RegisterFloat("aim_slowdown_region_width", 90.0f, 0.0f, 640.0f, Game::DVAR_CHEAT, "The screen width of the aim slowdown region");
    Game::aim_slowdown_region_height = Game::Dvar_RegisterFloat("aim_slowdown_region_height", 90.0f, 0.0f, 480.0f, Game::DVAR_CHEAT, "The screen height of the aim assist slowdown region");
    Game::aim_slowdown_pitch_scale = Game::Dvar_RegisterFloat("aim_slowdown_pitch_scale", 0.4f, 0.0f, 1.0f, Game::DVAR_CHEAT, "The vertical aim assist slowdown ratio from the hip");
    Game::aim_slowdown_pitch_scale_ads = Game::Dvar_RegisterFloat("aim_slowdown_pitch_scale_ads", 0.5f, 0.0f, 1.0f, Game::DVAR_CHEAT, "The vertical aim assist slowdown ratio when aiming down the sight");
    Game::aim_slowdown_yaw_scale = Game::Dvar_RegisterFloat("aim_slowdown_yaw_scale", 0.4f, 0.0f, 1.0f, Game::DVAR_CHEAT, "The horizontal aim assist slowdown ratio from the hip");
    Game::aim_slowdown_yaw_scale_ads = Game::Dvar_RegisterFloat("aim_slowdown_yaw_scale_ads", 0.5f, 0.0f, 1.0f, Game::DVAR_CHEAT, "The horizontal aim assist slowdown ratio when aiming down the sight");
    Game::aim_autoaim_enabled = Game::Dvar_RegisterBool("aim_autoaim_enabled", false, Game::DVAR_CHEAT, "Turn on auto aim");
    Game::aim_autoaim_debug = Game::Dvar_RegisterBool("aim_autoaim_debug", false, Game::DVAR_CHEAT, "Turn on auto aim debugging");
    Game::aim_autoaim_lerp = Game::Dvar_RegisterFloat("aim_autoaim_lerp", 40.0f, 0.0f, 100.0f, Game::DVAR_CHEAT, "The rate in degrees per second that the auto aim will converge to its target");
    Game::aim_autoaim_region_width = Game::Dvar_RegisterFloat("aim_autoaim_region_width", 160.0f, 0.0f, 640.0f, Game::DVAR_CHEAT, "The width of the auto aim region in virtual screen coordinates (0 - 640)");
    Game::aim_autoaim_region_height = Game::Dvar_RegisterFloat("aim_autoaim_region_height", 120.0f, 0.0f, 480.0f, Game::DVAR_CHEAT, "The height of the auto aim region in virtual screen coordinates (0 - 480)");
    Game::aim_automelee_enabled = Game::Dvar_RegisterBool("aim_automelee_enabled", true, Game::DVAR_CHEAT, "Turn on auto melee");
    Game::aim_automelee_debug = Game::Dvar_RegisterBool("aim_automelee_debug", false, Game::DVAR_CHEAT, "Turn on auto melee debugging");
    Game::aim_automelee_lerp = Game::Dvar_RegisterFloat("aim_automelee_lerp", 40.0f, 0.0f, 100.0f, Game::DVAR_CHEAT, "The rate in degrees per second that the auto melee will converge to its target");
    Game::aim_automelee_region_width = Game::Dvar_RegisterFloat("aim_automelee_region_width", 320.0f, 0.0f, 640.0f, Game::DVAR_CHEAT, "The width of the auto melee region in virtual screen coordinates (0 - 640)");
    Game::aim_automelee_region_height = Game::Dvar_RegisterFloat("aim_automelee_region_height", 240.0f, 0.0f, 480.0f, Game::DVAR_CHEAT, "The height of the auto melee region in virtual screen coordinates (0 - 480)");
    Game::aim_automelee_range = Game::Dvar_RegisterFloat("aim_automelee_range", 128.0f, 0.0f, 255.0f, Game::DVAR_CHEAT, "The range of the auto melee");
    Game::aim_lockon_enabled = Game::Dvar_RegisterBool("aim_lockon_enabled", true, aimPlayerFlags, "Aim lock on helps the player to stay on target");
    Game::aim_lockon_debug = Game::Dvar_RegisterBool("aim_lockon_debug", false, Game::DVAR_CHEAT, "Turn on debugging info for aim lock on");
    Game::aim_lockon_deflection = Game::Dvar_RegisterFloat("aim_lockon_deflection", 0.05f, 0.0f, 1.0f, Game::DVAR_CHEAT, "The amount of stick deflection for the lockon to activate");
    Game::aim_lockon_strength = Game::Dvar_RegisterFloat("aim_lockon_strength", 0.6f, 0.0f, 1.0f, Game::DVAR_CHEAT, "The amount of aim assistance given by the target lock on (yaw)");
    Game::aim_lockon_region_width = Game::Dvar_RegisterFloat("aim_lockon_region_width", 90.0f, 0.0f, 640.0f, Game::DVAR_CHEAT, "The width of the auto aim region in virtual screen coordinates(0-640)");
    Game::aim_lockon_region_height = Game::Dvar_RegisterFloat("aim_lockon_region_height", 90.0f, 0.0f, 480.0f, Game::DVAR_CHEAT, "The height of the auto aim region in virtual screen coordinates(0-480)");
    Game::aim_scale_view_axis = Game::Dvar_RegisterBool("aim_scale_view_axis", true, aimPlayerFlags, "Scale the influence of each input axis so that the major axis has more influence on the control");
    Game::perk_extendedMeleeRange = Game::Dvar_RegisterFloat("perk_extendedMeleeRange", 176.0f, 0.0f, 10000.0f, Game::DVAR_CHEAT, "The range of the auto melee with the extened perk");

    Utils::Hook(0x140080FE0, Game::AimAssist_UpdateMouseInput, HOOK_JUMP).install()->quick();
    Utils::Hook(0x140080160, Game::AimAssist_ApplyAutoMelee, HOOK_JUMP).install()->quick();

    // And the upper right debug info, which x64 compiles out as well. We draw
    // it after the UI menus, the same as x86.
    //
    Game::cg_debugInfoCornerOffset = Game::Dvar_RegisterVec2("cg_debugInfoCornerOffset", 0.0f, -30.0f, -200.0f, 640.0f, Game::DVAR_CHEAT, "Offset from top-right corner, for cg_drawFPS, etc");

    Utils::Hook(0x140101D0C, Game::CL_DrawDebugOverlays, HOOK_CALL).install()->quick();
  }
}
