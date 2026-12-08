#include "Rumble.hpp"
#include "ConfigStrings.hpp"
#include "Controller.hpp"
#include "Events.hpp"
#include "RawFiles.hpp"

#include "../../Controller/Engine/Rumble.hpp"

#include "GSC/Script.hpp"

namespace Components
{
  // The fields the game reads at the places where we hook it.
  //
  static_assert(offsetof(Game::WeaponDef, notetrackSoundMapKeys) == 0x30);
  static_assert(offsetof(Game::centity_s, nextState.number) == 0xE8);
  static_assert(offsetof(Game::centity_s, nextState.eType) == 0xEC);
  static_assert(offsetof(Game::centity_s, nextState.weapon) == 0x1B4);
  static_assert(offsetof(Game::playerState_s, eFlags) == 0xB0);
  static_assert(offsetof(Game::playerState_s, viewlocked_entNum) == 0x170);

  void (*Rumble::CG_FireWeapon_Original)(int localClientNum, Game::centity_s* cent, int event, int param, unsigned short tagName, unsigned int weapon, bool isPlayerView);

  static Game::RumbleGlobals rumbleGlobArray[Game::MAX_GPAD_COUNT]{}; // We're only gonna use #0 anyway cause only one client

  // Normally these would be defined per-map, but let's just load all of them for good measure
  static const std::string rumbleStrings[] = {
      "riotshield_impact"
      ,"damage_heavy"
      ,"defaultweapon_fire"
      ,"pistol_fire"
      ,"defaultweapon_melee"
      ,"viewmodel_small"
      ,"viewmodel_medium"
      ,"viewmodel_large"
      ,"silencer_fire"
      ,"smg_fire"
      ,"assault_fire"
      ,"shotgun_fire"
      ,"heavygun_fire"
      ,"sniper_fire"
      ,"artillery_rumble"
      ,"grenade_rumble"
      ,"ac130_25mm_fire"
      ,"ac130_40mm_fire"
      ,"ac130_105mm_fire"
      ,"minigun_rumble"
  };

  // Types 5 and 7 are a 32-bit flag and float, respectively.
  //
  // Note that the offsets used to be the x86 ones, which on x64 land on the
  // graph pointers. Those are only set after parsing, so fadeWithDistance and
  // broadcast always ended up false.
  //
  const static Game::cspField_t rumbleFields[4] =
  {
    {"duration",         offsetof(Game::RumbleInfo, duration),         7},
    {"range",            offsetof(Game::RumbleInfo, range),            7},
    {"fadeWithDistance", offsetof(Game::RumbleInfo, fadeWithDistance), 5},
    {"broadcast",        offsetof(Game::RumbleInfo, broadcast),        5}
  };

  Dvar::Var Rumble::cl_debug_rumbles;
  Dvar::Var Rumble::cl_rumbleScale;

  bool Rumble::IsValidLocalClient(int localClientNum)
  {
    return localClientNum >= 0 && localClientNum < Game::MAX_GPAD_COUNT;
  }

  int Rumble::GetRumbleInfoIndexFromName(const char* rumbleName)
  {
    for (int i = 0; i < ConfigStrings::RUMBLE_CONFIGSTRINGS_COUNT-1; i++)
    {
      const char* configStringArr = ConfigStrings::CL_GetRumbleConfigString(i);
      if (configStringArr && *configStringArr)
      {
        const std::string& configString = configStringArr;

        if (configString == rumbleName)
        {
          return i;
        }
      }
    }

    return -1;
  }

  Game::ActiveRumble* Rumble::GetDuplicateRumbleIfExists([[maybe_unused]] Game::cg_s* cgameGlob, Game::ActiveRumble* arArray, Game::RumbleInfo* info, bool loop, Game::RumbleSourceType type, int entityNum, const float* pos)
  {
    assert(cgameGlob);
    assert(arArray);
    assert(type != Game::RUMBLESOURCE_INVALID);

    for (auto i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; i++)
    {
      Game::ActiveRumble* duplicateRumble = &arArray[i];
      if (duplicateRumble->rumbleInfo != info || duplicateRumble->loop != loop || duplicateRumble->sourceType != type)
        continue;

      bool isSame = false;
      if (type == Game::RUMBLESOURCE_ENTITY)
      {
        isSame = duplicateRumble->source.entityNum == entityNum;
      }
      else
      {
        if (type != Game::RUMBLESOURCE_POS)
          return duplicateRumble;
        if (duplicateRumble->source.pos[0] != *pos || duplicateRumble->source.pos[1] != pos[1])
          continue;
        isSame = duplicateRumble->source.pos[2] == pos[2];
      }

      if (isSame)
        return duplicateRumble;
    };

    return nullptr;
  }

  int Rumble::FindClosestToDyingActiveRumble(Game::cg_s* cgameGlob, Game::ActiveRumble* activeRumbleArray)
  {
    float oldestRumbleAge = 0.0f;
    int oldestRumbleIndex = 0;
    for (int i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; i++)
    {
      const Game::ActiveRumble* ar = &activeRumbleArray[i];
      assert(ar->rumbleInfo);
      assert(ar->sourceType != Game::RUMBLESOURCE_INVALID);

      if (ar->rumbleInfo && (ar->sourceType != Game::RUMBLESOURCE_ENTITY || ar->source.entityNum != cgameGlob->predictedPlayerState.clientNum))
      {
        auto rumbleInfo = ar->rumbleInfo;
        float timeDiff = static_cast<float>(cgameGlob->time - ar->startTime);
        float timeLived01 = timeDiff / rumbleInfo->duration;
        if (timeLived01 > oldestRumbleAge)
        {
          oldestRumbleIndex = i;
          oldestRumbleAge = timeLived01;
        }
      }
    };

    if (oldestRumbleAge == 0.0f)
    {
      Logger::Warning(Game::CON_CHANNEL_SYSTEM, "FindClosestToDyingActiveRumble(): Couldn't find a suitable rumble to stop, defaulting to index zero.\n");
    }

    return oldestRumbleIndex;
  }

  Game::ActiveRumble* Rumble::NextAvailableRumble(Game::cg_s* cgameGlob, Game::ActiveRumble* arArray)
  {
    for (auto i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; i++)
    {
      Game::ActiveRumble* candidate = &arArray[i];

      // Extreme guesswork™
      if (candidate->rumbleInfo == nullptr)
      {
        return candidate;
      }

      if (candidate->sourceType == Game::RUMBLESOURCE_INVALID)
      {
        return candidate;
      }

      if (candidate->startTime + candidate->rumbleInfo->duration < cgameGlob->time)
      {
        return candidate;
      }
    };

    auto index = FindClosestToDyingActiveRumble(cgameGlob, arArray);
    assert(index != Rumble::MAX_ACTIVE_RUMBLES);

    return &arArray[index];
  }

  void Rumble::InvalidateActiveRumble(Game::ActiveRumble* ar)
  {
    if (ar->rumbleInfo != nullptr)
      Controller::StopHapticEffect(
        static_cast<std::uint32_t>(ar->rumbleInfo->rumbleNameIndex + 1));

    ar->sourceType = Game::RUMBLESOURCE_INVALID;
    ar->rumbleInfo = nullptr;
    ar->startTime = -1;
  }

  void Rumble::CalcActiveRumbles(int localClientNum, Game::ActiveRumble* activeRumbleArray, const float* rumbleReceiverPos)
  {
    auto cg = Game::CL_GetLocalClientGlobals(localClientNum); // CG ?

    float finalRumbleHigh = -1.f;
    float finalRumbleLow = -1.f;
    bool anyRumble = false;

    for (auto i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; i++)
    {
      float scale;

      auto activeRumble = &activeRumbleArray[i];

      if (!activeRumble->rumbleInfo)
      {
        continue;
      }

      assert(activeRumble->sourceType != Game::RUMBLESOURCE_INVALID);

      // If a rumble is broadcasting, then all the players within its range
      // feel it (so it needs one; see CG_LoadRumble()). Otherwise, only the
      // player that it plays on does, and at full strength.
      //
      // A position has no such player, so always use the range there.
      //
      if (activeRumble->sourceType == Game::RUMBLESOURCE_ENTITY && !activeRumble->rumbleInfo->broadcast)
      {
        if (activeRumble->source.entityNum != cg->predictedPlayerState.clientNum)
        {
          continue;
        }

        scale = 1.f;
      }
      else
      {
        float distance = 0.f;

        // Compute rumble distance
        {
          if (activeRumble->sourceType == Game::RUMBLESOURCE_ENTITY)
          {
            auto entity = Game::CG_GetEntity(localClientNum, activeRumble->source.entityNum);
            auto receiver = Game::CG_GetEntity(localClientNum, rumbleGlobArray[localClientNum].receiverEntNum);
            auto x = receiver->pose.origin[0] - entity->pose.origin[0];
            auto y = receiver->pose.origin[1] - entity->pose.origin[1];
            auto z = receiver->pose.origin[2] - entity->pose.origin[2];

            distance = std::sqrtf((x * x) + (y * y) + (z * z));

          }
          else
          {
            auto x = (*rumbleReceiverPos - activeRumble->source.pos[0]);
            auto y = (rumbleReceiverPos[1] - activeRumble->source.pos[1]);
            auto z = (rumbleReceiverPos[2] - activeRumble->source.pos[2]);

            distance = std::sqrtf((x * x) + (y * y) + (z * z));
          }
        }

        if (distance <= activeRumble->rumbleInfo->range)
        {
          if (activeRumble->rumbleInfo->fadeWithDistance)
          {
            assert(activeRumble->rumbleInfo->range > 0.f);

            // Complete guesswork
            scale = 1.f - distance / activeRumble->rumbleInfo->range;
          }
          else
          {
            scale = 1.f;
          }
        }
        else
        {
          continue;
        }
      }

      assert(scale <= 1.f);
      assert(scale >= 0.f);

      scale *= activeRumble->scale / static_cast<float>(std::numeric_limits<uint8_t>().max());

      // Guesswork
      float duration01 = (cg->time - activeRumble->startTime) / activeRumble->rumbleInfo->duration;
      assert(duration01 >= 0.f);
      assert(duration01 <= 1.f);

      auto highGraph = activeRumble->rumbleInfo->highRumbleGraph;
      auto highValue = Game::GraphGetValueFromFraction(highGraph->knotCount, highGraph->knots, duration01);

      auto lowGraph = activeRumble->rumbleInfo->lowRumbleGraph;
      auto lowValue = Game::GraphGetValueFromFraction(lowGraph->knotCount, lowGraph->knots, duration01);

      finalRumbleHigh = std::max(finalRumbleHigh, highValue * scale);
      finalRumbleLow = std::max(finalRumbleLow, lowValue * scale);

      anyRumble = true;
    }

    if (anyRumble)
    {
      assert(finalRumbleHigh >= 0.F);
      assert(finalRumbleLow >= 0.F);
      Controller::GPad_SetHighRumble(localClientNum, finalRumbleHigh);
      Controller::GPad_SetLowRumble(localClientNum, finalRumbleLow);
    }
    else
    {
      Controller::GPad_SetHighRumble(localClientNum, 0.f);
      Controller::GPad_SetLowRumble(localClientNum, 0.f);
    }
  }

  void Rumble::PlayRumbleInternal(int localClientNum, const char* rumbleName, bool loop, Game::RumbleSourceType type, int entityNum, const float* pos, double scale, bool updateDuplicates)
  {
    assert(type != Game::RumbleSourceType::RUMBLESOURCE_INVALID);
    assert(rumbleName);
    assert(*rumbleName);
    assert(IsValidLocalClient(localClientNum));

    if (!IsValidLocalClient(localClientNum))
    {
      return;
    }

    int rumbleIndex = GetRumbleInfoIndexFromName(rumbleName);

    const auto logError = [&](const std::string& view)
      {
        // Note that view may contain server-supplied text, so we never use it
        // as a format string.
        //
        if ((*Game::sv_running)->current.value)
        {
          Components::Logger::Error(Game::ERR_DROP, "{}", view);
        }
        else
        {
          Components::Logger::Warning(Game::CON_CHANNEL_SCRIPT, "{}", view);
        }
      };

    if (rumbleIndex < 0)
    {
      // Should we play it anyway?
      logError(std::format("Could not play rumble {} because it was not registered!\n", rumbleName));
      return;
    }

    auto rumbleInfo = &rumbleGlobArray[localClientNum].infos[rumbleIndex];

    assert(rumbleInfo);

    if (rumbleInfo->rumbleNameIndex < 0)
    {
      logError(std::format("Could not play rumble {} because it was not registered and loaded. Make sure to precache rumble before playing from script!", rumbleName));
      return;
    }

    auto cg = Game::CL_GetLocalClientGlobals(localClientNum); // should be CG?

    auto activeRumble = GetDuplicateRumbleIfExists(cg, rumbleGlobArray[localClientNum].activeRumbles, rumbleInfo, loop, type, entityNum, pos);
    bool rumbleIsDuplicate = activeRumble;

    if (activeRumble)
    {
      // All good
    }
    else
    {
      activeRumble = NextAvailableRumble(cg, rumbleGlobArray[localClientNum].activeRumbles);
      assert(activeRumble);

      InvalidateActiveRumble(activeRumble);
    }

    if (!rumbleIsDuplicate || updateDuplicates)
    {
      if (type == Game::RUMBLESOURCE_ENTITY)
      {
        auto entity = Game::CG_GetEntity(localClientNum, entityNum);
        if (!rumbleInfo->broadcast)
        {
          if ((entity->nextValid & 1) == 0)
          {
            // Next snap is not valid
            return;
          }

          if (entity->nextState.eType != 1)
          {
            logError(
              std::format(
                "Non-player entity #{} of type {} at ({}, {}, {}) is trying to play non-broadcasting rumble \"{}\" on themselves.\n",
                entityNum,
                entity->nextState.eType,
                entity->prevState.pos.trBase[0],
                entity->prevState.pos.trBase[1],
                entity->prevState.pos.trBase[2],
                rumbleName
              )
            );
            return;
          }
        }

        activeRumble->source.entityNum = entityNum;
      }
      else if (type == Game::RUMBLESOURCE_POS)
      {
        std::memcpy(activeRumble->source.pos, pos, ARRAYSIZE(activeRumble->source.pos) * sizeof(float));
      }
      else
      {
        assert(false); // Wrong type
      }
    }

    if (scale < 0.0 || scale > 1.0)
    {
      Logger::Warning(Game::CON_CHANNEL_SYSTEM, "Rumble \"{}\" has invalid scale value of {}.\n", rumbleName, scale);
      scale = 1.0;
    }
    activeRumble->sourceType = type;
    activeRumble->startTime = cg->time;
    activeRumble->rumbleInfo = rumbleInfo;
    activeRumble->loop = loop;
    activeRumble->scale = static_cast<uint8_t>(scale * 255.0);

    if (!loop || !rumbleIsDuplicate)
    {
      ::Controller::haptic::effect effect;

      if (::Controller::engine::effect_from_rumble(
          *rumbleInfo, static_cast<float>(scale), loop, effect))
        Controller::PlayHapticEffect(effect);
    }

    if (!cg->nextSnap || (cg->predictedPlayerState.clientNum == cg->clientNum && cg->predictedPlayerState.pm_type != Game::PM_SPECTATOR))
      CalcActiveRumbles(
        localClientNum,
        rumbleGlobArray[localClientNum].activeRumbles,
        rumbleGlobArray[localClientNum].receiverPos);
  }

  void Rumble::CG_PlayRumbleOnEntity(int localClientNum, const char* rumbleName, int entityNum)
  {
    PlayRumbleInternal(localClientNum, rumbleName, 0, Game::RUMBLESOURCE_ENTITY, entityNum, nullptr, cl_rumbleScale.get<float>(), false);
  }

  void Rumble::CG_PlayRumbleOnPosition(int localClientNum, const char* rumbleName, const float* pos)
  {
    PlayRumbleInternal(localClientNum, rumbleName, 0, Game::RUMBLESOURCE_POS, 0, pos, cl_rumbleScale.get<float>(), false);
  }

  void Rumble::CG_PlayRumbleLoopOnEntity(int localClientNum, const char* rumbleName, int entityNum)
  {
    PlayRumbleInternal(localClientNum, rumbleName, true, Game::RUMBLESOURCE_ENTITY, entityNum, nullptr, cl_rumbleScale.get<float>(), false);
  }

  void Rumble::CG_PlayRumbleLoopOnPosition(int localClientNum, const char* rumbleName, const float* pos)
  {
    PlayRumbleInternal(localClientNum, rumbleName, true, Game::RUMBLESOURCE_POS, 0, pos, cl_rumbleScale.get<float>(), false);
  }

  void Rumble::CG_PlayRumbleOnClient(int localClientNum, const char* rumbleName)
  {
    auto clientGlob = Game::CL_GetLocalClientGlobals(localClientNum);

    assert(clientGlob->nextSnap);

    if (clientGlob->nextSnap)
    {
      PlayRumbleInternal(
        localClientNum,
        rumbleName,
        0,
        Game::RUMBLESOURCE_ENTITY,
        clientGlob->predictedPlayerState.clientNum,
        nullptr,
        cl_rumbleScale.get<float>(),
        false
      );
    }
  }

  void Rumble::CG_PlayRumbleOnClientSafe(int localClientNum, const char* rumbleName)
  {
    if (GetRumbleInfoIndexFromName(rumbleName) >= 0)
    {
      PlayRumbleInternal(localClientNum, rumbleName, 0, Game::RUMBLESOURCE_ENTITY, Game::CL_GetLocalClientGlobals(localClientNum)->predictedPlayerState.clientNum, 0, cl_rumbleScale.get<float>(), false);
    }
    else
    {
      Game::Com_PrintWarning(14, "Can't play rumble asset '%s' because it is not registered.\n", rumbleName);
    }
  }

  void Rumble::Rumble_Strcpy(char* member, char* keyValue)
  {
    strcpy(member, keyValue);
  }

  bool Rumble::ParseRumbleGraph(Game::RumbleGraph* graph, const char* buffer, const char* fileName)
  {
#define MAX_RUMBLE_GRAPH_KNOTS 16

    auto buffer_ = buffer;
    assert(graph);
    Game::Com_BeginParseSession(fileName);
    auto knotCountStr = Game::Com_Parse(&buffer_);
    auto parsedKnotCount = atoi(knotCountStr);
    if (parsedKnotCount <= MAX_RUMBLE_GRAPH_KNOTS)
    {
      if (parsedKnotCount >= 0)
      {
        graph->knotCount = static_cast<unsigned short>(parsedKnotCount);

        if (graph->knotCount)
        {
          for (auto i = 0; i < graph->knotCount; i++)
          {
            auto knot = &graph->knots[i];

            const char* parsedCharacterA = Game::Com_Parse(&buffer_);
            if (!*parsedCharacterA)
              break;
            if (*parsedCharacterA == '}')
              break;

            float floatA = static_cast<float>(atof(parsedCharacterA));

            const char* parsedCharacterB = Game::Com_Parse(&buffer_);
            if (!*parsedCharacterB || *parsedCharacterB == '}')
              break;
            float floatB = static_cast<float>(atof(parsedCharacterB));

            if (i >= MAX_RUMBLE_GRAPH_KNOTS)
            {
              Logger::Error(Game::ERR_DROP, "knotCountIndex doesn't index MAX_RUMBLE_GRAPH_KNOTS: {} not in [0, {}])", i, MAX_RUMBLE_GRAPH_KNOTS);
            }

            (*knot)[0] = floatA;
            (*knot)[1] = floatB;
          };
        }

        Game::Com_EndParseSession();

        return true;
      }
      else
      {
        Game::Com_EndParseSession();
        Logger::Error(Game::ERR_DROP, "Negative graph nots on {}", fileName);
        return false;
      }
    }
    else
    {
      Game::Com_EndParseSession();
      Logger::Error(Game::ERR_DROP, "Too many graph nots on {}", fileName);
      return false;
    }
  }

  void Rumble::ReadRumbleGraph(Game::RumbleGraph* graph, const char* rumbleFileName)
  {
    assert(graph);
    assert(rumbleFileName);

    // Size the buffer for whatever Com_LoadInfoString() may write into it.
    // See RawFiles::LOAD_INFO_STRING_BUFFER_SIZE for details.
    //
    std::vector<char> buff(RawFiles::LOAD_INFO_STRING_BUFFER_SIZE);
    std::string path = std::format("rumble/{}", rumbleFileName);

    [[maybe_unused]] auto graphBefore = graph;

    Game::I_strncpyz(graph->graphName, rumbleFileName, sizeof(graph->graphName));
    auto data = Game::Com_LoadInfoString(path.data(), "rumble graph file", "RUMBLEGRAPHFILE", buff.data());

    assert(graph == graphBefore);

    graph->knotCount = 0;
    if (!ParseRumbleGraph(graph, data, rumbleFileName))
    {
      Logger::Error(Game::ERR_DROP, "Error in parsing rumble file {}", rumbleFileName);
    }

  }

  int Rumble::LoadRumbleGraph(Game::RumbleGraph* rumbleGraphArray, Game::RumbleInfo* info, const char* highRumbleFileName, const char* lowRumbleFileName)
  {
    info->highRumbleGraph = 0;
    info->lowRumbleGraph = 0;

    auto i = 0;

    for (i = 0; i < 64; ++i)
    {
      auto rumbleGraph = &rumbleGraphArray[i];
      if (!rumbleGraph->knotCount)
        break;
      if (!_strnicmp(rumbleGraph->graphName, highRumbleFileName, 0x7FFFFFFF)) // TODO change that
        info->highRumbleGraph = rumbleGraph;
      if (!_strnicmp(rumbleGraph->graphName, lowRumbleFileName, 0x7FFFFFFF))
        info->lowRumbleGraph = rumbleGraph;
    }
    if (!info->highRumbleGraph || !info->lowRumbleGraph)
    {
      while (i < 64)
      {
        auto rumbleGraph = &rumbleGraphArray[i];

        if (!info->highRumbleGraph)
        {
          ReadRumbleGraph(rumbleGraph, highRumbleFileName);
          info->highRumbleGraph = rumbleGraph;
          i++;
        }
        else if (!info->lowRumbleGraph)
        {
          ReadRumbleGraph(rumbleGraph, lowRumbleFileName);
          info->lowRumbleGraph = rumbleGraph;
          i++;
        }
        else
        {
          break;
        }
      }

      if (!info->highRumbleGraph || !info->lowRumbleGraph)
      {
        Components::Logger::Error(Game::ERR_DROP, "No more room to allocate rumble graph");
      }
    }

    return 1;
  }

  int Rumble::CG_LoadRumble(Game::RumbleGraph* rumbleGraphArray, Game::RumbleInfo* info, const char* rumbleName, int rumbleNameIndex)
  {
    assert(info);
    assert(rumbleName);

    std::string path = std::format("rumble/{}", rumbleName);
    // As above.
    //
    std::vector<char> buff(RawFiles::LOAD_INFO_STRING_BUFFER_SIZE);

    [[maybe_unused]] auto infoPtr = info;
    const char* str = Game::Com_LoadInfoString(path.data(), "rumble info file", "RUMBLE", buff.data());
    assert(infoPtr == info);

    const std::string highRumbleFile = Game::Info_ValueForKey(str, "highRumbleFile");
    const std::string lowRumbleFile = Game::Info_ValueForKey(str, "lowRumbleFile");

    if (!Game::ParseConfigStringToStruct(info, rumbleFields, 4, str, 0, 0, Rumble_Strcpy))
    {
      return 0;
    }

    if (info->broadcast)
    {
      if (info->range == 0.0)
      {
        Components::Logger::Error(Game::ERR_DROP, "Rumble file {} cannot have broadcast because its range is zero\n", rumbleName);
      }
    }

    if (!LoadRumbleGraph(rumbleGraphArray, info, highRumbleFile.data(), lowRumbleFile.data()))
      return 0;

    info->rumbleNameIndex = rumbleNameIndex;
    info->duration = info->duration * 1000.f;

    return 1;
  }

  void Rumble::CG_RegisterRumbles(int localClientNum)
  {
    const auto myRumbleGlobal = &rumbleGlobArray[localClientNum];
    const int maxRumbleGraphIndex = ConfigStrings::RUMBLE_CONFIGSTRINGS_COUNT;

    for (int i = 1; i < maxRumbleGraphIndex; i++)
    {
      auto rumbleConf = ConfigStrings::CL_GetRumbleConfigString(i - 1);
      if (*rumbleConf)
      {
        CG_LoadRumble(myRumbleGlobal->graphs, &rumbleGlobArray[localClientNum].infos[i - 1], rumbleConf, i);
      }
    }
  }

  void Rumble::CG_RegisterGraphics_Hk(int localClientNum, void* b)
  {
    // Call original function
    Utils::Hook::Call<void(int, void*)>(0x1400D9810)(localClientNum, b);

    CG_RegisterRumbles(localClientNum);
  }

  int Rumble::G_RumbleIndex(const char* name)
  {
    assert(name);

    if (*name)
    {
      auto rumbleToLookFor = Game::SL_FindLowercaseString(name);
      int i;

      for (i = 1; i <= ConfigStrings::RUMBLE_CONFIGSTRINGS_COUNT; ++i)
      {
        auto rumble = ConfigStrings::SV_GetRumbleConfigStringConst(i - 1);
        if (rumble == Game::scr_const->_)
          break;
        if (rumble == rumbleToLookFor)
          return i;
      }

      if (i >= ConfigStrings::RUMBLE_CONFIGSTRINGS_COUNT)
      {
        Logger::Print("WARNING: Rumble not registered, {}\n", name);
      }
      else
      {
        ConfigStrings::SV_SetRumbleConfigString(i - 1, name);
        return i;
      }
    }

    return 0;
  }

  void Rumble::RegisterWeaponRumbles(Game::WeaponDef* weapDef)
  {
    assert(weapDef);

    auto fireRumble = weapDef->fireRumble;
    if (fireRumble && *fireRumble)
    {
      G_RumbleIndex(fireRumble);
    }

    auto meleeImpactRumble = weapDef->meleeImpactRumble;
    if (meleeImpactRumble && *meleeImpactRumble)
    {
      G_RumbleIndex(meleeImpactRumble);
    }

    auto turretBarrelSpinRumble = weapDef->turretBarrelSpinRumble;
    if (turretBarrelSpinRumble && *turretBarrelSpinRumble)
    {
      G_RumbleIndex(turretBarrelSpinRumble);
    }

    for (auto i = 0; i < 16; ++i)
    {
      if (!weapDef->notetrackRumbleMapKeys[i])
        break;

      auto noteTrackRumbleMap = weapDef->notetrackRumbleMapValues;
      if (noteTrackRumbleMap[i])
      {
        auto str = Game::SL_ConvertToString(noteTrackRumbleMap[i]);
        G_RumbleIndex(str);
      }
    }
  }

  void Rumble::CG_FireWeapon_Rumble(int localClientNum, Game::centity_s* cent, Game::WeaponDef* weaponDef, bool isPlayerView)
  {
    assert(cent);
    assert(weaponDef);

    bool freeView = true;

    if (weaponDef)
    {
      auto rumbleName = weaponDef->fireRumble;
      if (rumbleName && *rumbleName)
      {
        auto cg = Game::CL_GetLocalClientGlobals(localClientNum); // should be CG instead

        if (cent->nextState.eType != 12
          || (cg->predictedPlayerState.eFlags & Game::EF_VEHICLE_ACTIVE) == 0
          || cg->predictedPlayerState.viewlocked_entNum != cent->nextState.number)
        {
          freeView = false;
        }

        if (isPlayerView || freeView)
        {
          CG_PlayRumbleOnClient(localClientNum, weaponDef->fireRumble);
        }
      }
    }
  }

  void Rumble::CG_FireWeapon_Hk(int localClientNum, Game::centity_s* cent, int event, int param, unsigned short tagName, unsigned int weapon, bool isPlayerView)
  {
    CG_FireWeapon_Original(localClientNum, cent, event, param, tagName, weapon, isPlayerView);

    // On x86 we go in where the game plays the fire sound, which x64 inlines.
    // So here we first do what the game does with its arguments before it
    // plays the sound. No weapon means the entity's, while a turret counts as
    // the player's view only while their view is locked to it. Otherwise the
    // player's view fires the weapon of their viewmodel. If the game ever
    // changes how it picks the weapon, then this copy of its logic would
    // quietly drift, but that seems unlikely for a shipped game.
    //
    if (weapon == 0)
    {
      weapon = cent->nextState.weapon;
    }

    if (weapon == 0 || weapon >= Game::BG_GetNumWeapons())
    {
      return;
    }

    auto* cg = Game::CL_GetLocalClientGlobals(localClientNum);

    if (cent->nextState.eType == Game::ET_TURRET)
    {
      isPlayerView = (cg->predictedPlayerState.eFlags & 0xC00) != 0 &&
                     cg->predictedPlayerState.viewlocked_entNum == cent->nextState.number;
    }

    if (isPlayerView)
    {
      weapon = Utils::Hook::Call<unsigned int(Game::playerState_s*, unsigned int)>(0x14009C7F0)(&cg->predictedPlayerState, weapon); // BG_GetViewmodelWeaponIndex
    }

    CG_FireWeapon_Rumble(localClientNum, cent, Game::BG_GetWeaponDef(weapon), isPlayerView);
  }

  Game::WeaponDef* Rumble::BG_GetWeaponDef_RegisterRumble_Hk(unsigned int weapIndex)
  {
    auto weapDef = Game::BG_GetWeaponDef(weapIndex);

    RegisterWeaponRumbles(weapDef);

    return weapDef;
  }

  void Rumble::SCR_UpdateRumble()
  {
    auto connectionState = Game::CL_GetLocalClientConnectionState(0);

    int controllerIndex = Game::CL_ControllerIndexFromClientNum(0);
    if (connectionState != 9 || (*Game::cl_paused)->current.enabled)
    {
      Controller::GPad_StopRumbles(controllerIndex);
    }
    else
    {
      Controller::GPad_UpdateFeedbacks();
    }
  }

  void Rumble::RemoveInactiveRumbles(int localClientNum, Game::ActiveRumble* activeRumbleArray)
  {
    auto cg = Game::CL_GetLocalClientGlobals(localClientNum);

    for (int i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; i++)
    {
      auto ar = &activeRumbleArray[i];

      if (!ar->rumbleInfo)
      {
        continue;
      }

      assert(ar->sourceType != Game::RUMBLESOURCE_INVALID);

      // This is not what the game does but... it sounds logical
      if (ar->rumbleInfo->duration < cg->time - ar->startTime)
      {
        InvalidateActiveRumble(ar);
        continue;
      }

      if (ar->sourceType == Game::RUMBLESOURCE_ENTITY)
      {
        auto entity = Game::CG_GetEntity(localClientNum, ar->source.entityNum);

        //auto snap = &cg->predictedPlayerState;
        //auto eFlags =
        //  ar->source.entityNum == snap->clientNum ?
        //  snap->eFlags :
        //  entity->nextState.lerp.eFlags;

        // EF_LOOP_RUMBLE Seems to never be set
        // I don't know where to look for it
        // So we need to comment it out in the meantime otherwise no rumble ever plays
        if (!entity->nextValid/* || (eFlags & Game::EF_LOOP_RUMBLE) == 0*/)
        {
          InvalidateActiveRumble(ar);
          continue;
        }
      }
    }
  }

  void Rumble::CG_UpdateRumble(int localClientNum)
  {
    assert(IsValidLocalClient(localClientNum));

    if (!IsValidLocalClient(localClientNum))
    {
      return;
    }

    auto cg = Game::CL_GetLocalClientGlobals(localClientNum);

    // Stop rumbling when we watch someone else, that is, as a spectator and
    // during the killcam. Note that we have to compare against clientNum,
    // our slot on the server. Our local client number is 0 regardless, so it
    // only matches on a listen server, where we happen to be in slot 0 as
    // well. Anywhere else we would stop every rumble on its first frame.
    //
    if (cg->nextSnap && (cg->predictedPlayerState.clientNum != cg->clientNum || cg->predictedPlayerState.pm_type == Game::PM_SPECTATOR))
    {
      for (int i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; i++)
      {
        auto ar = &rumbleGlobArray[localClientNum].activeRumbles[i];

        if (ar->startTime < 0)
        {
          continue;
        }

        InvalidateActiveRumble(ar);
      }

      Controller::GPad_SetLowRumble(localClientNum, 0.0);
      Controller::GPad_SetHighRumble(localClientNum, 0.0);
    }
    else
    {
      RemoveInactiveRumbles(localClientNum, rumbleGlobArray[localClientNum].activeRumbles);
      CalcActiveRumbles(localClientNum, rumbleGlobArray[localClientNum].activeRumbles, rumbleGlobArray[localClientNum].receiverPos);
    }
  }

  void Rumble::CG_SetRumbleReceiver()
  {
    constexpr int localClientIndex = 0; // :(

    rumbleGlobArray[localClientIndex].receiverEntNum = Game::CL_GetLocalClientGlobals(localClientIndex)->predictedPlayerState.clientNum;

    std::memcpy(
      rumbleGlobArray[localClientIndex].receiverPos,
      Game::CL_GetLocalClientGlobals(localClientIndex)->refdef.view.org,
      sizeof(float) * ARRAYSIZE(rumbleGlobArray[localClientIndex].receiverPos
      )
    );

    // R_EndDobjScene
    Utils::Hook::Call<void()>(0x14001F740)();
  }

  // Note that on x64 CG_UpdateEntInfo() returns the number of the turret the
  // local player is using (or ENTITYNUM_NONE) and CG_DrawActiveFrame() goes on
  // to index cg_entities with it. So we have to pass it through: dropping it
  // leaves whatever CG_UpdateRumble() happened to leave in eax, which under
  // wine seems to be harmless but on Windows crashes on the first frame.
  //
  int Rumble::CG_UpdateEntInfo_Hk(int localClientNum)
  {
    int r (Utils::Hook::Call<int(int)>(0x1400D2790)(localClientNum)); // Call original
    CG_UpdateRumble(localClientNum);
    return r;
  }

  void Rumble::DebugRumbles()
  {
    Game::Font_s* font = Game::R_RegisterFont("fonts/smallFont", 0);
    auto height = Game::R_TextHeight(font);
    auto scale = 0.55f;

    auto activeRumbles = rumbleGlobArray[0].activeRumbles;

    for (std::size_t i = 0; i < Rumble::MAX_ACTIVE_RUMBLES; ++i)
    {
      float color[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
      std::stringstream str;
      str << std::format("{} => ", i);

      if (activeRumbles[i].rumbleInfo == nullptr)
      {
        str << "INACTIVE";
      }
      else
      {
        auto activeRumble = &activeRumbles[i];
        auto cg = Game::CL_GetLocalClientGlobals(0); // CG ?
        float duration01 = (cg->time - activeRumble->startTime) / activeRumble->rumbleInfo->duration;

        auto highGraph = activeRumble->rumbleInfo->highRumbleGraph;
        auto highValue = Game::GraphGetValueFromFraction(highGraph->knotCount, highGraph->knots, duration01);

        auto lowGraph = activeRumble->rumbleInfo->lowRumbleGraph;
        auto lowValue = Game::GraphGetValueFromFraction(lowGraph->knotCount, lowGraph->knots, duration01);

        str << std::format("HIGH: {} / LOW: {} (Time left: {:.0f}%)", highValue * scale, lowValue * scale, duration01 * 100);

        color[0] = 0.f;
        color[2] = 1.f;
      }

      Game::R_AddCmdDrawText(str.str().data(), std::numeric_limits<int>::max(), font, 15.0f, (height * scale + 1) * (i + 1) + 4.0f, scale, scale, 0.0f, color, Game::ITEM_TEXTSTYLE_NORMAL);
    }
  }

  void Rumble::LoadConstantRumbleConfigStrings()
  {
    static_assert(ARRAYSIZE(rumbleStrings) < ConfigStrings::RUMBLE_CONFIGSTRINGS_COUNT);

    for (int i = 0; i < static_cast<int>(ARRAYSIZE(rumbleStrings)); i++)
    {
      // this registers the config string as constant
      ConfigStrings::SV_SetRumbleConfigString(i, rumbleStrings[i].data());
    }
  }

  int Rumble::CCS_GetChecksum_Hk()
  {
    LoadConstantRumbleConfigStrings();
    return Utils::Hook::Call<int()>(0x1402720D0)();
  }

  void Rumble::SV_InitGameProgs_Hk(int savegame, int migrate)
  {
    LoadConstantRumbleConfigStrings();

    // Note that on x86 the game passes savegame alone. What migrate does on
    // x64 we don't really know (host migration, presumably), so we just pass
    // it on.
    //
    return Utils::Hook::Call<void(int, int)>(0x140231A30)(savegame, migrate);
  }

  void Rumble::CG_GetImpactEffectForWeapon_Hk(int localClientNum, const int sourceEntityNum, const int weaponIndex, const int surfType, const int impactFlags, Game::FxEffectDef** outFx, Game::snd_alias_list_t** outSnd)
  {
    CG_PlayRumbleOnClient(localClientNum, "riotshield_impact");
    Utils::Hook::Call<void(int, int, int, int, int, Game::FxEffectDef**, Game::snd_alias_list_t**)>(0x1400C38E0)(localClientNum, sourceEntityNum, weaponIndex, surfType, impactFlags, outFx, outSnd);
  }

  void Rumble::CG_ExplosiveImpactOnShieldEvent(int localClientNum)
  {
    CG_PlayRumbleOnClient(localClientNum, "riotshield_impact");
    Utils::Hook::Call<void(int)>(0x1400C3120)(localClientNum);
  }

  void Rumble::CG_ExplosiveSplashOnShieldEvent(int localClientNum, int weaponIndex)
  {
    CG_PlayRumbleOnClient(localClientNum, "riotshield_impact");
    Utils::Hook::Call<void(int, int)>(0x1400C3160)(localClientNum, weaponIndex);
  }

  void Rumble::PlayNoteMappedRumbleAliases(int localClientNum, const char* noteName, Game::WeaponDef* weapDef)
  {
    if (*weapDef->notetrackRumbleMapKeys)
    {
      const auto stringID = Game::SL_FindLowercaseString(noteName);
      if (stringID)
      {
        for (auto i = 0; i < 16; ++i)
        {
          if (!weapDef->notetrackRumbleMapKeys[i])
            break;

          const auto values = weapDef->notetrackRumbleMapValues;
          if (values[i] && weapDef->notetrackRumbleMapKeys[i] == stringID)
          {
            const auto rumbleName = Game::SL_ConvertToString(values[i]);
            if (rumbleName)
            {
              CG_PlayRumbleOnClientSafe(localClientNum, rumbleName);
            }
          }
        }
      }
    }
  }

  void Rumble::InitDvars()
  {
    cl_debug_rumbles = Dvar::Register<bool>("cl_debug_rumbles", false, Game::DVAR_SAVED, "Debug rumbles on the screen");
    cl_rumbleScale = Dvar::Register<float>("cl_rumbleScale", 0.6f, 0.f, 1.f, Game::DVAR_ARCHIVE, "Rumble multiplier for the controller");
  }

  void Rumble::CG_StopRumble(int localClientNum, int entityNum, const char* rumbleName)
  {
    const auto activeRumbles = rumbleGlobArray[localClientNum].activeRumbles;
    for (size_t i = 0; i < MAX_ACTIVE_RUMBLES; i++)
    {
      auto activeRumble = &activeRumbles[i];

      if (activeRumble->startTime > 0 && activeRumble->sourceType == Game::RumbleSourceType::RUMBLESOURCE_ENTITY)
      {
        assert(activeRumble->rumbleInfo);
        if (activeRumble->source.entityNum == entityNum)
        {
          const std::string& otherRumbleName = ConfigStrings::CL_GetRumbleConfigString(activeRumble->rumbleInfo->rumbleNameIndex - 1);
          if (otherRumbleName == rumbleName)
          {
            InvalidateActiveRumble(activeRumble);
            return;
          }
        }
      }
    }
  }

  void Rumble::CG_EntityEvent_Hk(int localClientNum, Game::centity_s* cent, int event, bool isPlayerView)
  {
    // On x86 we go in after the game's check for no event. Here we go in at
    // the start, so we do that check ourselves. Nothing the game did before
    // that point is left for it to depend on, so we can just carry on past it.
    //
    if (!event)
    {
      return;
    }

    if (CG_EntityEvents_Hk(cent, static_cast<rumble_entity_event_t>(event)))
    {
      return;
    }

    Utils::Hook::Call<void(int, Game::centity_s*, int, bool)>(0x1400ACF79)(localClientNum, cent, event, isPlayerView);
  }

  bool Rumble::CG_EntityEvents_Hk(Game::centity_s* entity, rumble_entity_event_t event)
  {
    const auto rumbleIndex = entity->nextState.eventParm;

    // Ignore rumble events with an invalid or unused index. Note that
    // eventParm comes straight from the server snapshot.
    //
    if (event >= EV_PLAY_RUMBLE_ON_ENT && event <= EV_STOP_RUMBLE)
    {
      const auto* rumbleName = ConfigStrings::CL_GetRumbleConfigString(rumbleIndex);
      if (!rumbleName || !*rumbleName)
      {
        return true;
      }
    }

    switch (event)
    {
    case EV_PLAY_RUMBLE_ON_ENT:
    {
      const auto rumbleName = ConfigStrings::CL_GetRumbleConfigString(rumbleIndex);
      CG_PlayRumbleOnEntity(0, rumbleName, entity->nextState.clientNum);
      return true;
    }

    case EV_PLAY_RUMBLE_ON_POS:
    {
      const auto rumbleName = ConfigStrings::CL_GetRumbleConfigString(rumbleIndex);
      CG_PlayRumbleOnPosition(0, rumbleName, entity->pose.origin);
      return true;
    }

    case EV_PLAY_RUMBLELOOP_ON_ENT:
    {
      const auto rumbleName = ConfigStrings::CL_GetRumbleConfigString(rumbleIndex);
      CG_PlayRumbleLoopOnEntity(0, rumbleName, entity->nextState.clientNum);
      return true;
    }

    case EV_PLAY_RUMBLELOOP_ON_POS:
    {
      const auto rumbleName = ConfigStrings::CL_GetRumbleConfigString(rumbleIndex);
      CG_PlayRumbleLoopOnPosition(0, rumbleName, entity->pose.origin);
      return true;
    }

    case EV_STOP_RUMBLE:
    {
      const auto rumbleName = ConfigStrings::CL_GetRumbleConfigString(rumbleIndex);
      CG_StopRumble(0, entity->nextState.clientNum, rumbleName);
      return true;
    }

    case EV_STOP_ALL_RUMBLES:
      CG_StopAllRumbles();
      return true;
    }

    return false;
  }

  void Rumble::CG_StopAllRumbles()
  {
    for (size_t i = 0; i < ARRAYSIZE(rumbleGlobArray[0].activeRumbles); i++)
    {
      InvalidateActiveRumble(&rumbleGlobArray[0].activeRumbles[i]);
    }

    Controller::GPad_SetHighRumble(0, 0.0);
    Controller::GPad_SetLowRumble(0, 0.0);
    Controller::GPad_StopRumbles(0);
  }

  void Rumble::Scr_PlayRumbleOnEntity(Game::scr_entref_t entref)
  {
    Scr_PlayRumbleOnEntity_Internal(entref, EV_PLAY_RUMBLE_ON_ENT);
  }

  void Rumble::Scr_PlayRumbleLoopOnEntity(Game::scr_entref_t entref)
  {
    Scr_PlayRumbleOnEntity_Internal(entref, EV_PLAY_RUMBLELOOP_ON_ENT);
  }

  void Rumble::Scr_PlayRumbleOnEntity_Internal(Game::scr_entref_t entref, rumble_entity_event_t event)
  {
    auto entity = Game::GetEntity(entref);
    const auto rumbleName = Game::Scr_GetString(0);
    const auto index = G_RumbleIndex(rumbleName);

    if (!index)
    {
      Logger::Error(Game::ERR_SCRIPT, "unknown rumble name '{}'", rumbleName);
      return;
    }

    entity->r.svFlags &= 0xFEu;
    if (Game::Scr_GetNumParam() == 1)
    {
      if (event == EV_PLAY_RUMBLELOOP_ON_ENT)
      {
        auto client = entity->client;
        if (client)
        {
          const auto newFlags = client->ps.eFlags | Game::EF_LOOP_RUMBLE;
          client->ps.eFlags = newFlags;
        }
        else
        {
          entity->s.lerp.eFlags |= Game::EF_LOOP_RUMBLE;
        }
      }

      Game::G_AddEvent(entity, static_cast<Game::entity_event_t>(event), index - 1);
    }
    else
    {
      Game::Scr_Error("Incorrect number of parameters.\n");
    }
  }

  void Rumble::Scr_PlayRumbleOnPosition_Internal(rumble_entity_event_t event)
  {
    const auto rumbleName = Game::Scr_GetString(0);
    const auto index = G_RumbleIndex(rumbleName);

    if (!index)
    {
      Logger::Error(Game::ERR_SCRIPT, "unknown rumble name '{}'", rumbleName);
      return;
    }

    float vec[3]{};
    Game::Scr_GetVector(1u, vec);

    const auto entity = Game::G_TempEntity(vec, static_cast<Game::entity_event_t>(event));
    entity->s.eventParm = index - 1;
  }

  void Rumble::Scr_PlayRumbleLoopOnPosition()
  {
    if (Game::Scr_GetNumParam() != 2)
    {
      Game::Scr_ParamError(0, "PlayRumbleLoopOnPosition [rumble name] [pos]");
    }

    Scr_PlayRumbleOnPosition_Internal(EV_PLAY_RUMBLELOOP_ON_POS);
  }

  void Rumble::Scr_PlayRumbleOnPosition()
  {
    if (Game::Scr_GetNumParam() != 2)
    {
      Game::Scr_ParamError(0, "PlayRumbleOnPosition [rumble name] [pos]");
    }

    Scr_PlayRumbleOnPosition_Internal(EV_PLAY_RUMBLE_ON_POS);
  }

  void Rumble::CG_Turret_UpdateBarrelSpinRumble(int localClientNum, Game::centity_s* cent)
  {
    // Update barrel spin sound
    Utils::Hook::Call<void(int, Game::centity_s*)>(0x14024E3C0)(localClientNum, cent);

    // Then rumble
    const auto weapon = Game::BG_GetWeaponDef(cent->nextState.weapon);

    if (weapon->turretBarrelSpinEnabled)
    {
      const auto rumble = weapon->turretBarrelSpinRumble;
      if (rumble)
      {
        if (*rumble && cent->pose.___u10.turret.playerUsing)
        {
          const auto time = Game::cgArray->time;
          const auto BG_Turret_ComputeBarrelSpinRate = Utils::Hook::Call<float(Game::WeaponDef*, Game::LerpEntityStateTurret*, int)>(0x1400966E0);

          const auto spinRate = BG_Turret_ComputeBarrelSpinRate(weapon, &cent->nextState.lerp.u.turret, time);

          if (spinRate > 0.f)
          {
            PlayRumbleInternal(
              localClientNum,
              rumble,
              0,
              Game::RUMBLESOURCE_ENTITY,
              Game::cgArray->predictedPlayerState.clientNum,
              0,
              spinRate * cl_rumbleScale.get<float>(),
              true
            );
          }
        }
      }
    }
  }

  void Rumble::MeleeRumble_Hook(Game::gentity_s* targetEntity, Game::WeaponDef* weaponDef)
  {
    if (targetEntity && targetEntity->client)
    {
      if (weaponDef->meleeImpactRumble && *weaponDef->meleeImpactRumble)
      {
        const auto index = G_RumbleIndex(weaponDef->meleeImpactRumble);

        if (!index)
        {
          return;
        }

        targetEntity->r.svFlags &= 0xFEu;
        Game::G_AddEvent(targetEntity, static_cast<Game::entity_event_t>(EV_PLAY_RUMBLE_ON_ENT), index - 1);
      }
    }
  }

  Rumble::Rumble()
  {
    // WeaponMelee rumble
    Utils::Hook(0x1401894BE, Rumble_MeleeRumble_Stub, HOOK_JUMP).install()->quick();

    // Parse CG_EntityEvents for new events
    Utils::Hook(0x1400ACF70, CG_EntityEvent_Hk, HOOK_JUMP).install()->quick();

    // CG_setRumbleReceiver
    Utils::Hook(0x1400B8CB5, CG_SetRumbleReceiver, HOOK_CALL).install()->quick();

    // Client & server
    Utils::Hook(0x1400FFD0C, CCS_GetChecksum_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x140239D17, SV_InitGameProgs_Hk, HOOK_CALL).install()->quick();

    // Rumble action
    CG_FireWeapon_Original = Utils::Hook::Detour(0x1400C31C0, 5, &CG_FireWeapon_Hk);

    // CG_BulletHitClientShield
    Utils::Hook(0x1400C15AF, CG_GetImpactEffectForWeapon_Hk, HOOK_CALL).install()->quick();

    //  CG_ExplosiveImpactOnShield
    Utils::Hook(0x1400ADEAB, CG_ExplosiveImpactOnShieldEvent, HOOK_CALL).install()->quick();

    // CG_ExplosiveSplashOnShieldEvent
    Utils::Hook(0x1400ADEC2, CG_ExplosiveSplashOnShieldEvent, HOOK_CALL).install()->quick();

    // PlayNoteMappedRumbleAliases
    Utils::Hook(0x1400C7BC8, Rumble_PlayNoteMappedSoundAliases_Stub, HOOK_JUMP).install()->quick();

    // CG_Turret_UpdateBarrelSpinRumble
    Utils::Hook(0x1400D5365, CG_Turret_UpdateBarrelSpinRumble, HOOK_CALL).install()->quick();

    Events::OnDvarInit([]() {
      InitDvars();
      });

    // Frame rumble update
    Utils::Hook(0x1401F4440, SCR_UpdateRumble, HOOK_CALL).install()->quick();
    // Note that x64 inlines the entity sounds into CG_UpdateEntInfo(), which
    // on x86 come after it, so we now update the rumbles after both. That
    // shouldn't make any difference you could feel, but it's worth knowing
    // if the timing ever seems off.
    //
    Utils::Hook(0x1400B847D, CG_UpdateEntInfo_Hk, HOOK_CALL).install()->quick();

    // rumble loading
    Utils::Hook(0x14016CD29, BG_GetWeaponDef_RegisterRumble_Hk, HOOK_CALL).install()->quick();
    Utils::Hook(0x1400D6B7C, CG_RegisterGraphics_Hk, HOOK_CALL).install()->quick();

    // CG_PlayRumble_f
    Command::Add("playrumble", [](const Command::Params* params) {
      if (Game::CL_GetLocalClientGlobals(0)->nextSnap)
      {
        if (params->size() == 2)
        {
          auto rumbleName = params->get(1);
          CG_PlayRumbleOnClient(0, rumbleName);
        }
        else
        {
          Game::Com_Printf(0, "USAGE: playrumble <rumblename>\n");
        }
      }
      });

    GSC::Script::AddFunction("PlayRumbleOnPosition", Scr_PlayRumbleOnPosition, false, true);
    GSC::Script::AddFunction("PlayRumbleLoopOnPosition", Scr_PlayRumbleLoopOnPosition, false, true);

    GSC::Script::AddMethod("PlayRumbleOnEntity", Scr_PlayRumbleOnEntity, false, true);
    GSC::Script::AddMethod("PlayRumbleLoopOnEntity", Scr_PlayRumbleLoopOnEntity, false, true);

    // Debug
    Scheduler::Loop([]() {
      if (cl_debug_rumbles.get<bool>())
      {
        DebugRumbles();
      }
      }, Scheduler::Pipeline::RENDERER);

  }

}

void Rumble_PlayNoteMappedRumbleAliases(int localClientNum, const char* noteName, Game::WeaponDef* weapDef)
{
  Components::Rumble::PlayNoteMappedRumbleAliases(localClientNum, noteName, weapDef);
}

void Rumble_MeleeRumble_Hook(Game::gentity_s* targetEntity, Game::WeaponDef* weaponDef)
{
  Components::Rumble::MeleeRumble_Hook(targetEntity, weaponDef);
}
