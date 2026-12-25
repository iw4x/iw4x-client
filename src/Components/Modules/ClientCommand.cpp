#include "ClientCommand.hpp"
#include "Events.hpp"
#include "ServerCommands.hpp"

#include "ModelCache.hpp"

#include "GSC/Script.hpp"

using namespace Utils::String;

namespace Components
{
  std::unordered_map<std::string, std::function<void(Game::gentity_s*, const Command::ServerParams*)>> ClientCommand::HandlersSV;

  bool ClientCommand::CheatsEnabled;

  std::array<bool, Game::MAX_CLIENTS> ClientCommand::GiveAllClients;
  std::unordered_map<std::uintptr_t, ClientCommand::GiveAllSite> ClientCommand::GiveAllSites;
  Game::dvar_t ClientCommand::GiveAllDvar;

  ClientCommand::CheatsScopedLock::CheatsScopedLock()
  {
    CheatsEnabled = true;
  }

  ClientCommand::CheatsScopedLock::~CheatsScopedLock()
  {
    CheatsEnabled = false;
  }

  bool ClientCommand::CheatsOk(const Game::gentity_s* ent)
  {
    const auto entNum = ent->s.number;

    if (!Game::dvar_cheats->current.enabled && !CheatsEnabled)
    {
      Logger::Debug("Cheats are disabled!");
      Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"GAME_CHEATSNOTENABLED\"", 0x65));
      return false;
    }

    if (ent->health < 1)
    {
      Logger::Debug("Entity {} must be alive to use this command!", entNum);
      Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"GAME_MUSTBEALIVECOMMAND\"", 0x65));
      return false;
    }

    return true;
  }

  void ClientCommand::Add(const char* name, const std::function<void(Game::gentity_s*, const Command::ServerParams*)>& callback)
  {
    const auto command = Utils::String::ToLower(name);

    HandlersSV[command] = callback;
  }

  void ClientCommand::ClientCommandStub(const int clientNum)
  {
    const auto ent = &Game::g_entities[clientNum];

    if (!ent->client)
    {
      Logger::Debug("ClientCommand: client {} is not fully connected", clientNum);
      return;
    }

    Command::ServerParams params;
    const auto command = Utils::String::ToLower(params.get(0));

    if (const auto itr = HandlersSV.find(command); itr != HandlersSV.end())
    {
      itr->second(ent, &params);
      return;
    }

    Utils::Hook::Call<void(int)>(0x140199080)(clientNum);
  }

  void ClientCommand::AddCheatCommands()
  {
    Add("noclip", Cmd_Noclip_f);
    Add("ufo", Cmd_UFO_f);

    Add("god", [](Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (!CheatsOk(ent))
        return;

      ent->flags ^= Game::FL_GODMODE;

      const auto entNum = ent->s.number;
      Logger::Debug("God toggled for entity {}", entNum);

      Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"%s\"", 0x65, (ent->flags & Game::FL_GODMODE) ? "GAME_GODMODE_ON" : "GAME_GODMODE_OFF"));
    });

    Add("demigod", [](Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (!CheatsOk(ent))
        return;

      ent->flags ^= Game::FL_DEMI_GODMODE;

      const auto entNum = ent->s.number;
      Logger::Debug("Demigod toggled for entity {}", entNum);

      Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"%s\"", 0x65, (ent->flags & Game::FL_DEMI_GODMODE) ? "GAME_DEMI_GODMODE_ON" : "GAME_DEMI_GODMODE_OFF"));
    });

    Add("notarget", [](Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (!CheatsOk(ent))
        return;

      ent->flags ^= Game::FL_NOTARGET;

      const auto entNum = ent->s.number;
      Logger::Debug("Notarget toggled for entity {}", entNum);

      Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"%s\"", 0x65, (ent->flags & Game::FL_NOTARGET) ? "GAME_NOTARGETON" : "GAME_NOTARGETOFF"));
    });

    Add("setviewpos", [](Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      assert(ent);

      if (!CheatsOk(ent))
        return;

      Game::vec3_t origin, angles{0.f, 0.f, 0.f};

      if (params->size() < 4 || params->size() > 6)
      {
        Game::SV_GameSendServerCommand(ent->s.number, Game::SV_CMD_CAN_IGNORE, VA("%c \"GAME_USAGE\x15: setviewpos x y z [yaw] [pitch]\n\"", 0x65));
        return;
      }

      for (auto i = 0; i < 3; i++)
      {
        origin[i] = std::strtof(params->get(i + 1), nullptr);
      }

      if (params->size() >= 5)
      {
        angles[1] = std::strtof(params->get(4), nullptr); // Yaw
      }

      if (params->size() == 6)
      {
        angles[0] = std::strtof(params->get(5), nullptr); // Pitch
      }

      Logger::Debug("Teleported entity {} to {:f} {:f} {:f}\nviewpos {:f} {:f}", ent->s.number,
        origin[0], origin[1], origin[2], angles[0], angles[2]);
      Game::TeleportPlayer(ent, origin, angles);
    });

    Add("give", [](Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (!CheatsOk(ent))
        return;

      auto* target = params->size() > 2 ? GetPlayerEntity(params->get(1)) : ent;

      if (params->size() < 2 || !target)
      {
        Game::SV_GameSendServerCommand(ent->s.number, Game::SV_CMD_CAN_IGNORE, VA("%c \"GAME_USAGE\x15: give [entity] <weapon name|all|ammo>\"", 0x65));
        return;
      }

      if (target != ent && !CheatsOk(target))
        return;

      Give(target, params->get(params->size() > 2 ? 2 : 1));
    });

    Add("take", [](Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (!CheatsOk(ent))
        return;

      auto* target = params->size() > 2 ? GetPlayerEntity(params->get(1)) : ent;

      if (params->size() < 2 || !target)
      {
        Game::SV_GameSendServerCommand(ent->s.number, Game::SV_CMD_CAN_IGNORE, VA("%c \"GAME_USAGE\x15: take [entity] <weapon name|all>\"", 0x65));
        return;
      }

      if (target != ent && !CheatsOk(target))
        return;

      Take(target, params->get(params->size() > 2 ? 2 : 1));
    });

    Add("kill", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      assert(ent->client);
      assert(ent->client->sess.connected != Game::CON_DISCONNECTED);

      if (ent->client->sess.sessionState != Game::SESS_STATE_PLAYING || !CheatsOk(ent))
        return;

      auto** bgs = Game::Sys::GetTls<Game::bgs_t*>(Game::Sys::TLS_OFFSET::LEVEL_BGS);

      assert(*bgs == nullptr);

      *bgs = Game::level_bgs;

      ent->flags &= ~(Game::FL_GODMODE | Game::FL_DEMI_GODMODE);
      ent->health = 0;
      ent->client->ps.stats[0] = 0;
      Game::player_die(ent, ent, ent, 100000, Game::MOD_SUICIDE, 0, nullptr, Game::HITLOC_NONE, 0);

      assert(*bgs == Game::level_bgs);

      *bgs = nullptr;
    });
  }

  void ClientCommand::AddDevelopmentCommands()
  {
    Add("dropallbots", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      Game::SV_DropAllBots();
    });

    Add("entitylist", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      Game::Svcmd_EntityList_f();
    });

    Add("printentities", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      Game::G_PrintEntities();
    });

    Add("entitycount", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      Logger::Print("Entity count = {}\n", Game::level->num_entities);
    });

    // Also known as: "vis"
    Add("visionsetnaked", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("USAGE: visionSetNaked <name> <duration>\n");
        return;
      }

      auto duration = 1000;
      if (params->size() > 2)
      {
        const auto input = std::strtof(params->get(2), nullptr);
        duration = static_cast<int>(std::floorf(input * 1000.0f + 0.5f));
      }

      assert(ent->client);

      constexpr auto visMode = Game::visionSetMode_t::VISIONSET_NORMAL;
      const auto* name = params->get(1);

      ent->client->visionDuration[visMode] = duration;
      strncpy_s(ent->client->visionName[visMode], sizeof(Game::gclient_s::visionName[0]) / sizeof(char), name, _TRUNCATE);

      Game::SV_GameSendServerCommand(ent->s.number, Game::SV_CMD_RELIABLE, VA("%c \"%s\" %i", Game::MY_CMDS[visMode], name, duration));
    });

    Add("visionsetnight", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("USAGE: visionSetNight <name> <duration>\n");
        return;
      }

      auto duration = 1000;
      if (params->size() > 2)
      {
        const auto input = std::strtof(params->get(2), nullptr);
        duration = static_cast<int>(std::floorf(input * 1000.0f + 0.5f));
      }

      assert(ent->client);

      constexpr auto visMode = Game::visionSetMode_t::VISIONSET_NIGHT;
      const auto* name = params->get(1);

      ent->client->visionDuration[visMode] = duration;
      strncpy_s(ent->client->visionName[visMode], sizeof(Game::gclient_s::visionName[0]) / sizeof(char), name, _TRUNCATE);

      Game::SV_GameSendServerCommand(ent->s.number, Game::SV_CMD_RELIABLE, VA("%c \"%s\" %i", Game::MY_CMDS[visMode], name, duration));
    });

    Add("g_testCmd", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      assert(ent);

      ent->client->ps.stunTime = 1000 + Game::level->time; // 1000 is the default test stun time
      Logger::Debug("playerState_s.stunTime is {}", ent->client->ps.stunTime);
    });

    Add("dumpEntInfo", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      G_DumpEntityDebugInfoToConsole(false);
    });

    Add("dumpEntInfoCSV", []([[maybe_unused]] Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
    {
      G_DumpEntityDebugInfoToCSV("");
    });
  }

  void ClientCommand::AddScriptFunctions()
  {
    GSC::Script::AddFunction("DropAllBots", [] // gsc: DropAllBots();
    {
      Game::SV_DropAllBots();
    });
  }

  void ClientCommand::AddScriptMethods()
  {
    GSC::Script::AddMethod("Noclip", [](const Game::scr_entref_t entref) // gsc: self Noclip();
    {
      auto* ent = GSC::Script::Scr_GetPlayerEntity(entref);

      CheatsScopedLock cheatsLock;
      Cmd_Noclip_f(ent, nullptr);
    });

    GSC::Script::AddMethod("Ufo", [](const Game::scr_entref_t entref) // gsc: self Ufo();
    {
      auto* ent = GSC::Script::Scr_GetPlayerEntity(entref);

      CheatsScopedLock cheatsLock;
      Cmd_UFO_f(ent, nullptr);
    });

    // PlayerCmd_Suicide zeroes the health before calling player_die, which
    // ignores players in noclip or ufo, so they end up with no health but never
    // die. The stock scripts do this to anyone touching a trigger_hurt.
    //
    // Skip these players instead, the same as G_Damage does. Also check pm_type,
    // which is what player_die goes by, since it lags behind the flags.
    //
    GSC::Script::AddMethod("Suicide", [](const Game::scr_entref_t entref) // gsc: self Suicide();
    {
      const auto* ent = GSC::Script::Scr_GetPlayerEntity(entref);
      const auto* client = ent->client;

      if ((client->flags & (Game::CF_BIT_NOCLIP | Game::CF_BIT_UFO)) ||
          client->ps.pm_type == Game::PM_NOCLIP || client->ps.pm_type == Game::PM_UFO)
      {
        return;
      }

      Utils::Hook::Call<void(Game::scr_entref_t)>(0x140197D20)(entref); // PlayerCmd_Suicide
    }, false, true);
  }

  const char* ClientCommand::EntInfoLine(const int entNum)
  {
    const auto* ent = &Game::g_entities[entNum];

    Game::XModel* model = nullptr;
    if (ent->model)
    {
      if (Components::ModelCache::modelsHaveBeenReallocated)
      {
        model = Components::ModelCache::cached_models_reallocated[ent->model];
      }
      else
      {
        model = Game::G_GetModel(ent->model);
      }
    }

    Game::vec3_t point, angles;

    point[0] = ent->r.currentOrigin[0] - (*Game::viewposNow)->current.vector[0];
    point[1] = ent->r.currentOrigin[1] - (*Game::viewposNow)->current.vector[1];
    point[2] = ent->r.currentOrigin[2] - (*Game::viewposNow)->current.vector[2];

    angles[0] = ent->r.currentAngles[0];
    angles[1] = ent->r.currentAngles[1];
    angles[2] = ent->r.currentAngles[2];

    const auto distance = std::sqrtf(point[0] * point[0] + point[1] * point[1]
      + point[2] * point[2]);

    const auto* team = (ent->client) ? Game::CG_GetTeamName(ent->client->sess.cs.team) : "";

    const auto* scriptLinkName = (ent->script_linkName) ? Game::SL_ConvertToString(ent->script_linkName) : "";

    const auto* target = (ent->target) ? Game::SL_ConvertToString(ent->target) : "";

    const auto* targetName = (ent->targetname) ? Game::SL_ConvertToString(ent->targetname) : "";

    const auto* codeClassname = (ent->script_classname) ? Game::SL_ConvertToString(ent->script_classname) : "";

    const auto* classname = (ent->classname) ? Game::SL_ConvertToString(ent->classname) : "";

    const auto* eventType = (ent->s.eType < Game::ET_EVENTS) ? Game::G_GetEntityTypeName(ent) : "";

    // See description of the format string in the function G_DumpEntityDebugInfoToCSV
    // If empty it means the item does not exist in the current version of the game or it was not possible to reverse it
    return VA("%i,%s,%.0f,%s,%s,%s,%s,%s,%s,%s,%s,%s,%.0f %.0f %.0f,%.0f %.0f %.0f,%i\n",
      entNum, eventType, distance, classname, codeClassname, (model) ? model->name : "",
      targetName, target, "", scriptLinkName, team, "",
      point[0], point[1], point[2], angles[0], angles[1], angles[2], 0);
  }

  void ClientCommand::G_DumpEntityDebugInfoToConsole(bool logfileOnly)
  {
    const auto channel = logfileOnly ? Game::CON_CHANNEL_LOGFILEONLY : Game::CON_CHANNEL_SERVER;

    Logger::Print(channel, "=====================================================================================\n");
    Logger::Print(channel, "============(entity dump begin)\n");
    Logger::Print(channel,
      "Number,Type,Distance,Classname,Code Classname,Model,"
      "Targetname,Target,Script Noteworthy,Script Linkname,Team,ParentNum,Origin,Angles,SentToClients\n");

    for (std::size_t i = 0; i < Game::MAX_GENTITIES; ++i)
    {
      const char* line = EntInfoLine(static_cast<int>(i));
      assert(line);
      Logger::Print(channel, "%s", line);
    }

    Logger::Print(channel, "(end entity dump)============\n");
    Logger::Print(channel, "=====================================================================================\n");
  }

  void ClientCommand::G_DumpEntityDebugInfoToCSV(const char* filenameSuffix)
  {
    assert(filenameSuffix);

    const auto* fileName = VA("%s%s%s%s", "EntInfo", (*filenameSuffix) ? "_" : "", filenameSuffix, ".csv");
    Logger::Print(Game::CON_CHANNEL_SERVER, "Opening file \"{}\" for writing.\n", fileName);

    // On x86 we open the file in the text mode. x64 doesn't seem to have a
    // text mode open at all (its only writer opens with "wb"), so here the
    // lines end in LF rather than CRLF. Nothing we know of reads this file
    // back, so it's probably fine.
    //
    Game::fileHandle_t h (Game::FS_FOpenFileWrite(fileName));
    if (!h)
    {
      Logger::PrintError(Game::CON_CHANNEL_SERVER, "Couldn't open file \"{}\" for writing.\n", fileName);
      return;
    }

    Game::FS_Write("Number,Type,Distance,Classname,Code Classname,Model,Targetname,Target,Script Noteworthy,Script Linkname,Team,Paren"
      "tNum,Origin,Angles,SentToClients\n", 147, h);

    for (std::size_t i = 0; i < Game::MAX_GENTITIES; ++i)
    {
      const char* line = EntInfoLine(static_cast<int>(i));
      const auto lineLen = std::strlen(line);

      assert(line);
      assert(lineLen);

      Game::FS_Write(line, static_cast<int>(lineLen), h);
    }

    Game::FS_FCloseFile(h);
    Logger::Print(Game::CON_CHANNEL_SERVER, "Done writing file.\n");
  }

  void ClientCommand::Cmd_Noclip_f(Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
  {
    if (!CheatsOk(ent))
      return;

    ent->client->flags ^= Game::CF_BIT_NOCLIP;

    const auto entNum = ent->s.number;
    Logger::Debug("Noclip toggled for entity {}", entNum);

    Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"%s\"", 0x65, (ent->client->flags & Game::CF_BIT_NOCLIP) ? "GAME_NOCLIPON" : "GAME_NOCLIPOFF"));
  }

  void ClientCommand::Cmd_UFO_f(Game::gentity_s* ent, [[maybe_unused]] const Command::ServerParams* params)
  {
    if (!CheatsOk(ent))
      return;

    ent->client->flags ^= Game::CF_BIT_UFO;

    const auto entNum = ent->s.number;
    Logger::Debug("UFO toggled for entity {}", entNum);

    Game::SV_GameSendServerCommand(entNum, Game::SV_CMD_CAN_IGNORE, VA("%c \"%s\"", 0x65, (ent->client->flags & Game::CF_BIT_UFO) ? "GAME_UFOON" : "GAME_UFOOFF"));
  }

  void ClientCommand::AddServerCommands()
  {
    Command::AddSV("give", [](const Command::Params* params)
    {
      if (!Dedicated::IsRunning())
      {
        Logger::Print("Server is not running.\n");
        return;
      }

      if (params->size() < 3)
      {
        Logger::Print("{} <entity> <weapon name|all|ammo>\n", params->get(0));
        return;
      }

      auto* ent = GetPlayerEntity(params->get(1));
      if (!ent)
      {
        Logger::Print("Bad entity: {}\n", params->get(1));
        return;
      }

      if (!CheatsOk(ent))
        return;

      Give(ent, params->get(2));
    });

    Command::AddSV("take", [](const Command::Params* params)
    {
      if (!Dedicated::IsRunning())
      {
        Logger::Print("Server is not running.\n");
        return;
      }

      if (params->size() < 3)
      {
        Logger::Print("{} <entity> <weapon name|all>\n", params->get(0));
        return;
      }

      auto* ent = GetPlayerEntity(params->get(1));
      if (!ent)
      {
        Logger::Print("Bad entity: {}\n", params->get(1));
        return;
      }

      if (!CheatsOk(ent))
        return;

      Take(ent, params->get(2));
    });
  }

  Game::gentity_s* ClientCommand::GetPlayerEntity(const char* input)
  {
    char* end;
    const auto entNum = std::strtoul(input, &end, 10);

    if (input == end || *end != '\0' || entNum >= Game::MAX_CLIENTS)
    {
      return nullptr;
    }

    auto* ent = &Game::g_entities[entNum];
    if (!ent->client || ent->client->sess.connected == Game::CON_DISCONNECTED)
    {
      return nullptr;
    }

    return ent;
  }

  void ClientCommand::Give(Game::gentity_s* ent, const char* weaponName)
  {
    if (ToLower(weaponName) == "ammo")
    {
      Logger::Debug("Giving max ammo to entity {}", ent->s.number);
      GiveMaxAmmo(ent);
      return;
    }

    if (ToLower(weaponName) == "all")
    {
      Logger::Debug("Giving all weapons to entity {}", ent->s.number);
      GiveAllWeapons(ent);
      return;
    }

    Game::level->initializing = 1;
    Logger::Debug("Giving weapon {} to entity {}", weaponName, ent->s.number);
    const auto weaponIndex = Game::G_GetWeaponIndexForName(weaponName);

    if (weaponIndex == 0)
    {
      Game::level->initializing = 0;
      return;
    }

    if (Game::BG_GetWeaponDef(weaponIndex)->inventoryType == Game::weapInventoryType_t::WEAPINVENTORY_ALTMODE)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR,
        "You can't directly spawn the altfire weapon '{}'. Spawn a weapon that has this altmode instead.\n", weaponName);
      Game::level->initializing = 0;
      return;
    }

    auto* weapEnt = Game::G_Spawn();
    std::memcpy(weapEnt->r.currentOrigin, ent->r.currentOrigin, sizeof(std::float_t[3]));
    G_GetItemClassname(static_cast<int>(weaponIndex), weapEnt);
    Game::G_SpawnItem(weapEnt, static_cast<int>(weaponIndex));

    weapEnt->active = 1;
    SetOffhandClass(ent, weaponIndex);

    Game::Touch_Item(weapEnt, ent, 0);
    weapEnt->active = 0;

    if (weapEnt->r.isInUse)
    {
      Logger::Debug("Freeing up entity {}", weapEnt->s.number);
      Game::G_FreeEntity(weapEnt);
    }

    Game::level->initializing = 0;

    GiveMaxAmmo(ent);
  }

  void ClientCommand::Take(Game::gentity_s* ent, const char* weaponName)
  {
    auto* client = ent->client;

    if (ToLower(weaponName) == "all")
    {
      Logger::Debug("Taking all weapons from entity {}", ent->s.number);

      SetGiveAll(ent, false);

      client->ps.weapCommon.weapon = 0;

      for (std::size_t i = 0; i < std::extent_v<decltype(Game::playerState_s::weaponsEquipped)>; ++i)
      {
        const auto index = client->ps.weaponsEquipped[i];
        if (index && Game::BG_GetWeaponDef(index)->inventoryType != Game::weapInventoryType_t::WEAPINVENTORY_ALTMODE)
        {
          Game::BG_TakePlayerWeapon(&client->ps, index);
        }
      }

      return;
    }

    const auto weaponIndex = Game::G_GetWeaponIndexForName(weaponName);
    if (weaponIndex == 0)
    {
      return;
    }

    Logger::Debug("Taking weapon {} from entity {}", weaponName, ent->s.number);
    Game::BG_TakePlayerWeapon(&client->ps, weaponIndex);
  }

  void ClientCommand::GiveMaxAmmo(Game::gentity_s* ent)
  {
    auto* client = ent->client;

    if (HasGiveAll(&client->ps))
    {
      GiveAllAmmo(ent, true);
      return;
    }

    for (std::size_t i = 0; i < std::extent_v<decltype(Game::playerState_s::weaponsEquipped)>; ++i)
    {
      const auto index = client->ps.weaponsEquipped[i];
      if (index)
      {
        Game::Add_Ammo(ent, index, client->ps.weapEquippedData[i].weaponModel, 998, 1);
      }
    }
  }

  void ClientCommand::GiveAllWeapons(Game::gentity_s* ent)
  {
    SetGiveAll(ent, true);
    GiveAllAmmo(ent, true);
  }

  void ClientCommand::SetOffhandClass(Game::gentity_s* ent, const unsigned int weaponIndex)
  {
    const auto offHandClass = Game::BG_GetWeaponDef(weaponIndex)->offhandClass;
    if (offHandClass == Game::OFFHAND_CLASS_NONE)
    {
      return;
    }

    auto* client = ent->client;
    if ((client->ps.weapCommon.offhandPrimary != offHandClass) && (client->ps.weapCommon.offhandSecondary != offHandClass))
    {
      switch (offHandClass)
      {
      case Game::OFFHAND_CLASS_FRAG_GRENADE:
      case Game::OFFHAND_CLASS_THROWINGKNIFE:
      case Game::OFFHAND_CLASS_OTHER:
        Logger::Debug("Setting offhandPrimary");
        client->ps.weapCommon.offhandPrimary = offHandClass;
        break;
      default:
        Logger::Debug("Setting offhandSecondary");
        client->ps.weapCommon.offhandSecondary = offHandClass;
        break;
      }
    }
  }

  // On x86 we call the game's G_GetItemClassname() (0x492630), but x64 has no
  // copy of it: it is inlined into the weapon drop at 0x14016C2E0, which spawns
  // an entity of its own. So we do what x86 does here, splitting the item by
  // our weapon limit since Weapon patches the game to split it that way.
  //
  void ClientCommand::G_GetItemClassname(const int item, Game::gentity_s* ent)
  {
    char classname[256];
    Game::Com_sprintf(classname, sizeof(classname), "weapon_%s",
      Game::BG_GetWeaponName(static_cast<unsigned int>(item % Weapon::WEAPON_LIMIT)));

    Game::G_SetString(&ent->script_classname, classname);
    Game::G_SetString(&ent->classname, classname);
  }

  bool ClientCommand::HasGiveAll(const Game::playerState_s* ps)
  {
    if (*Game::g_giveAll && (*Game::g_giveAll)->current.enabled)
    {
      return true;
    }

    if (!ps)
    {
      return false;
    }

    const auto clientNum = static_cast<std::size_t>(ps->clientNum);
    return clientNum < GiveAllClients.size() && GiveAllClients[clientNum];
  }

  void ClientCommand::SetGiveAll(Game::gentity_s* ent, const bool enabled)
  {
    const auto clientNum = ent->s.number;
    GiveAllClients[clientNum] = enabled;

    Game::SV_GameSendServerCommand(clientNum, Game::SV_CMD_RELIABLE, VA("%c %i %i", 23, clientNum, enabled ? 1 : 0));
  }

  void ClientCommand::GiveAll_Hk(std::uintptr_t* frame)
  {
    // The stub's call is where the read used to be, so the return address is
    // just past that call, 5 bytes in.
    //
    const std::unordered_map<std::uintptr_t, GiveAllSite>::const_iterator i (GiveAllSites.find(frame[REG_RETURN] - 5));
    assert(i != GiveAllSites.end());

    const GiveAllSite& site (i->second);
    const Game::playerState_s* ps (nullptr);

    switch (site.source)
    {
    case GiveAllSource::Stack:
      {
        // The site's rsp is what it was before the stub's call, that is, just
        // past the return address the call pushed.
        //
        const std::uintptr_t rsp (reinterpret_cast<std::uintptr_t>(frame + REG_RETURN + 1));
        ps = *reinterpret_cast<Game::playerState_s**>(rsp + site.location);
        break;
      }
    case GiveAllSource::PlayerState:
      ps = reinterpret_cast<Game::playerState_s*>(frame[site.location]);
      break;
    case GiveAllSource::Entity:
      if (const Game::gentity_s* ent = reinterpret_cast<Game::gentity_s*>(frame[site.location]); ent && ent->client)
      {
        ps = &ent->client->ps;
      }
      break;
    case GiveAllSource::PredictedPlayerState:
      ps = &Game::cgArray->predictedPlayerState;
      break;
    }

    frame[site.target] = HasGiveAll(ps) ? reinterpret_cast<std::uintptr_t>(&GiveAllDvar) : reinterpret_cast<std::uintptr_t>(*Game::g_giveAll);
  }

  void ClientCommand::PatchGiveAll()
  {
    // x64 registers g_giveAll read-only, which we don't want, so drop that
    // flag.
    //
    Utils::Hook::Replace32(0x14019EA01, 6, Game::DVAR_ROM | Game::DVAR_CHEAT | Game::DVAR_INTERNAL, Game::DVAR_CHEAT | Game::DVAR_INTERNAL);

    GiveAllDvar.name = "g_giveAll";
    GiveAllDvar.type = Game::DVAR_TYPE_BOOL;
    GiveAllDvar.current.enabled = true;

    // This one takes a bit of explaining, so let's start with what we are
    // after and get to the machine state after that.
    //
    // In the stock game g_giveAll is a global dvar. The weapon code reads it
    // in a number of places and, if it's enabled, behaves as if the player
    // has every weapon. On x64 most of these reads are in the inlined lookup
    // of a weapon's slot, which then answers with the last slot instead of
    // going through the player's weapons.
    //
    // Our give all command, however, is per client, and setting the real dvar
    // would hand it to everyone. We could teach each of those places about
    // GiveAllClients, but there are quite a few of them and they already do
    // exactly what we want once they see an enabled dvar. So what we do
    // instead is substitute the pointer each read gets: GiveAllDvar (which
    // looks like g_giveAll and is always enabled) if the player involved has
    // give all, and the real g_giveAll otherwise. Note that this keeps the
    // stock behavior intact, since HasGiveAll() is true for everyone while the
    // real dvar is enabled.
    //
    // As for the mechanics, on x64 every read is a 7-byte
    // 'mov reg, cs:g_giveAll', which we replace with a call to the stub and
    // two nops. The stub saves the flags and the general purpose registers
    // as a frame and calls GiveAll_Hk(), which finds the player and stores
    // the pointer into the frame slot of the register the mov would have
    // loaded. Once the stub restores everything, the next instruction sees
    // what the mov would have left, only possibly with our dvar.
    //
    // The awkward part is finding the player, since there is no convention as
    // to where it is at any given read. So each entry records that, which we
    // worked out from the disassembly by following the register that the
    // lookup then walks (the player state's weapon list at 0x220):
    //
    //   PlayerState           a register holds the playerState_s*
    //   Entity                a register holds the gentity_s*
    //   Stack                 a slot at this offset from the site's rsp holds
    //                         the playerState_s*
    //   PredictedPlayerState  the cgame's predicted player state
    //
    // Note also that a few reads are hoisted out of loops over one entity's
    // weapons and then repeated after the calls inside them. Each such copy
    // gets its own entry.
    //
    const GiveAllSite sites[] =
    {
      { 0x14008AB80, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x1400965FA, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009666A, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009850D, GiveAllSource::PlayerState,          REG_RSI, REG_RCX },
      { 0x140099D25, GiveAllSource::PlayerState,          REG_RDI, REG_RAX },
      { 0x140099E39, GiveAllSource::PlayerState,          REG_RDI, REG_RAX },
      { 0x14009AB6A, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009B742, GiveAllSource::PlayerState,          REG_R13, REG_RAX },
      { 0x14009BC4E, GiveAllSource::PlayerState,          REG_R14, REG_RAX },
      { 0x14009D3C7, GiveAllSource::PlayerState,          REG_R14, REG_RAX },
      { 0x14009D4EA, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009D76A, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009D95F, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009D9D5, GiveAllSource::PlayerState,          REG_RBX, REG_RAX },
      { 0x14009DA9D, GiveAllSource::PlayerState,          REG_RSI, REG_RAX },
      { 0x14009DB5D, GiveAllSource::PlayerState,          REG_RSI, REG_RAX },
      { 0x14009DDB3, GiveAllSource::PlayerState,          REG_RDI, REG_RAX },
      { 0x14009E290, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14009E5A0, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x1400B8E45, GiveAllSource::PredictedPlayerState, 0,       REG_R8  },
      { 0x1400B8EB2, GiveAllSource::PredictedPlayerState, 0,       REG_R8  },
      { 0x1400C0010, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x1400C0612, GiveAllSource::PlayerState,          REG_RSI, REG_RAX },
      { 0x1400C1041, GiveAllSource::PlayerState,          REG_RSI, REG_RAX },
      { 0x1400C1107, GiveAllSource::PlayerState,          REG_RSI, REG_RAX },
      { 0x1400C541E, GiveAllSource::PredictedPlayerState, 0,       REG_RAX },
      { 0x1400C82C9, GiveAllSource::PlayerState,          REG_R14, REG_RAX },
      { 0x1400C8397, GiveAllSource::PlayerState,          REG_R14, REG_RAX },
      { 0x1400C8431, GiveAllSource::PlayerState,          REG_R14, REG_RAX },
      { 0x1400C93E6, GiveAllSource::PredictedPlayerState, 0,       REG_RAX },
      { 0x1400CB4A3, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x1400DDD2C, GiveAllSource::PlayerState,          REG_RDI, REG_RAX },
      { 0x1400E33CB, GiveAllSource::PredictedPlayerState, 0,       REG_RAX },
      { 0x14016711E, GiveAllSource::Entity,               REG_RDI, REG_R8  },
      { 0x1401671A0, GiveAllSource::Entity,               REG_RDI, REG_R8  },
      { 0x1401672D4, GiveAllSource::Entity,               REG_RBP, REG_R8  },
      { 0x14016735F, GiveAllSource::Entity,               REG_RBP, REG_R8  },
      { 0x140168125, GiveAllSource::Entity,               REG_RDI, REG_R8  },
      { 0x1401681AC, GiveAllSource::Entity,               REG_RDI, REG_R8  },
      { 0x140168314, GiveAllSource::Stack,                0x98,    REG_RAX },
      { 0x14016843F, GiveAllSource::Stack,                0x98,    REG_RAX },
      { 0x1401685CA, GiveAllSource::Entity,               REG_RSI, REG_RAX },
      { 0x14016BF7F, GiveAllSource::PlayerState,          REG_R12, REG_RCX },
      { 0x14016E197, GiveAllSource::Entity,               REG_R14, REG_RAX },
      { 0x14016EDA3, GiveAllSource::PlayerState,          REG_R12, REG_R8  },
      { 0x14016EEBB, GiveAllSource::PlayerState,          REG_R12, REG_R8  },
      { 0x140187680, GiveAllSource::PlayerState,          REG_RCX, REG_RAX },
      { 0x14018862C, GiveAllSource::PlayerState,          REG_RDI, REG_RAX },
      { 0x14019734E, GiveAllSource::Entity,               REG_RBP, REG_RAX },
      { 0x1401973B5, GiveAllSource::PlayerState,          REG_R14, REG_RAX },
    };

    for (const GiveAllSite& site : sites)
    {
      GiveAllSites[site.address] = site;
      Utils::Hook(site.address, ClientCommand_GiveAll_Stub, HOOK_CALL).install()->quick();
      Utils::Hook::Nop(site.address + 5, 2);
    }

    // These are the same six callers of BG_GetAmmoPlayerMax() that we hook on
    // x86, which x64 luckily didn't inline.
    //
    for (const std::uintptr_t address : { 0x1400DAC0A, 0x1400DACA9, 0x140164995, 0x14016604A, 0x14016BE86, 0x14016D907 })
    {
      Utils::Hook(address, BG_GetAmmoPlayerMax_Hk, HOOK_CALL).install()->quick();
    }

    ServerCommands::OnCommand(23, [](const Command::Params* params)
    {
      const auto clientNum = std::strtoul(params->get(1), nullptr, 10);
      if (clientNum < GiveAllClients.size())
        GiveAllClients[clientNum] = std::strtol(params->get(2), nullptr, 10) != 0;

      return true;
    });

    Events::OnClientDisconnect([](const int clientNum)
    {
      if (static_cast<std::size_t>(clientNum) < GiveAllClients.size())
        GiveAllClients[clientNum] = false;
    });

    Events::OnVMShutdown([]
    {
      GiveAllClients.fill(false);
    });

    Events::OnCLDisconnected([]([[maybe_unused]] bool wasConnected)
    {
      GiveAllClients.fill(false);
    });

    Scheduler::Loop([]
    {
      if (!Dedicated::IsRunning())
        return;

      for (std::size_t i = 0; i < GiveAllClients.size(); ++i)
      {
        auto* ent = &Game::g_entities[i];
        if (ent->client && ent->client->sess.connected != Game::CON_DISCONNECTED && ent->health > 0 && HasGiveAll(&ent->client->ps))
          GiveAllAmmo(ent, false);
      }
    }, Scheduler::Pipeline::SERVER);
  }

  int ClientCommand::BG_GetAmmoPlayerMax_Hk(Game::playerState_s* ps, const unsigned int weaponIndex, const unsigned int weaponIndexToSkip)
  {
    const int result = Utils::Hook::Call<int(Game::playerState_s*, unsigned int, unsigned int)>(0x14009B3C0)(ps, weaponIndex, weaponIndexToSkip);

    if (result || !HasGiveAll(ps) || weaponIndex == weaponIndexToSkip)
      return result;

    return Game::BG_GetWeaponDef(weaponIndex)->iMaxAmmo;
  }

  void ClientCommand::GiveAllAmmo(Game::gentity_s* ent, const bool refill)
  {
    auto& common = ent->client->ps.weapCommon;
    const auto weaponCount = Game::BG_GetNumWeapons();

    std::vector<unsigned int> weapons;
    const auto addWeapon = [&](const unsigned int weapon)
    {
      if (weapon && weapon < weaponCount && std::ranges::find(weapons, weapon) == weapons.end())
        weapons.push_back(weapon);
    };

    addWeapon(common.weapon);
    addWeapon(common.primaryWeaponForAltMode);
    addWeapon(static_cast<unsigned int>(common.offHandIndex));

    if (common.weapon && common.weapon < weaponCount)
    {
      addWeapon(Game::BG_GetWeaponCompleteDef(common.weapon)->altWeaponIndex);
    }

    const auto isAmmoInUse = [&](const int ammoType)
    {
      return std::ranges::any_of(weapons, [&](const unsigned int weapon)
      {
        return Game::BG_GetWeaponDef(weapon)->iAmmoIndex == ammoType;
      });
    };

    const auto isClipInUse = [&](const int clipIndex)
    {
      return std::ranges::any_of(weapons, [&](const unsigned int weapon)
      {
        return Game::BG_GetWeaponDef(weapon)->iClipIndex == clipIndex;
      });
    };

    for (const auto weapon : weapons)
    {
      const auto* weaponDef = Game::BG_GetWeaponDef(weapon);
      auto allocated = false;

      if (std::ranges::find(common.ammoNotInClip, weaponDef->iAmmoIndex, &Game::GlobalAmmo::ammoType) == std::end(common.ammoNotInClip))
      {
        auto* ammo = std::ranges::find(common.ammoNotInClip, 0, &Game::GlobalAmmo::ammoType);
        if (ammo == std::end(common.ammoNotInClip))
        {
          ammo = std::ranges::find_if(common.ammoNotInClip, [&](const Game::GlobalAmmo& entry)
          {
            return !isAmmoInUse(entry.ammoType);
          });
        }

        if (ammo != std::end(common.ammoNotInClip))
        {
          ammo->ammoType = weaponDef->iAmmoIndex;
          ammo->ammoCount = 0;
          allocated = true;
        }
      }

      if (std::ranges::find(common.ammoInClip, weaponDef->iClipIndex, &Game::ClipAmmo::clipIndex) == std::end(common.ammoInClip))
      {
        auto* clip = std::ranges::find(common.ammoInClip, 0, &Game::ClipAmmo::clipIndex);
        if (clip == std::end(common.ammoInClip))
        {
          clip = std::ranges::find_if(common.ammoInClip, [&](const Game::ClipAmmo& entry)
          {
            return !isClipInUse(entry.clipIndex);
          });
        }

        if (clip != std::end(common.ammoInClip))
        {
          clip->clipIndex = weaponDef->iClipIndex;
          clip->ammoCount[0] = 0;
          clip->ammoCount[1] = 0;
          allocated = true;
        }
      }

      if (allocated || refill)
        Game::Add_Ammo(ent, weapon, 0, 998, 1);
    }
  }

  ClientCommand::ClientCommand()
  {
    AssertOffset(Game::playerState_s, stats, 0x150);

    // Hook call to ClientCommand in SV_ExecuteClientCommand so we may add custom commands
    Utils::Hook(0x140235672, ClientCommandStub, HOOK_CALL).install()->quick();

    CheatsEnabled = false;

    PatchGiveAll();
    AddCheatCommands();

    if (Dedicated::IsEnabled())
    {
      Events::OnSVInit(AddServerCommands);
    }

    AddScriptFunctions();
    AddScriptMethods();
#ifdef _DEBUG
    AddDevelopmentCommands();
#endif
  }
}

void ClientCommand_GiveAll_Hk(std::uintptr_t* frame)
{
  Components::ClientCommand::GiveAll_Hk(frame);
}
