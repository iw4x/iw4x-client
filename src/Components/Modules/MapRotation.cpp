#include "MapRotation.hpp"
#include "Events.hpp"
#include "Party.hpp"

namespace Components
{
  const Game::dvar_t* MapRotation::SVMapRotation;
  const Game::dvar_t* MapRotation::SVMapRotationCurrent;
  Dvar::Var MapRotation::SVRandomMapRotation;
  Dvar::Var MapRotation::SVDontRotate;
  Dvar::Var MapRotation::SVNextMap;

  MapRotation::RotationData MapRotation::DedicatedRotation;

  MapRotation::RotationData::RotationData()
    :index_(0)
  {
  }

  void MapRotation::RotationData::randomize()
  {
    // Code from https://en.cppreference.com/w/cpp/algorithm/random_shuffle
    std::random_device rd;
    std::mt19937 gen(rd());

    std::ranges::shuffle(this->rotationEntries_, gen);
  }

  void MapRotation::RotationData::addEntry(const std::string& key, const std::string& value)
  {
    this->rotationEntries_.emplace_back(key, value);
  }

  std::size_t MapRotation::RotationData::getEntriesSize() const noexcept
  {
    return this->rotationEntries_.size();
  }

  MapRotation::RotationData::rotationEntry& MapRotation::RotationData::getNextEntry()
  {
    const auto index = this->index_;
    ++this->index_ %= this->rotationEntries_.size();
    return this->rotationEntries_.at(index);
  }

  MapRotation::RotationData::rotationEntry& MapRotation::RotationData::peekNextEntry()
  {
    return this->rotationEntries_.at(this->index_);
  }

  void MapRotation::RotationData::setHandler(const std::string& key, const rotationCallback& callback)
  {
    this->rotationHandlers_[key] = callback;
  }

  void MapRotation::RotationData::callHandler(const rotationEntry& entry) const
  {
    if (const auto itr = this->rotationHandlers_.find(entry.first); itr != this->rotationHandlers_.end())
    {
      itr->second(entry.second);
    }
  }

  void MapRotation::RotationData::parse(const std::string& data)
  {
    const auto tokens = Utils::String::Split(data, ' ');

    for (std::size_t i = 0; !tokens.empty() && i < (tokens.size() - 1); i += 2)
    {
      const auto& key = tokens[i];
      const auto& value = tokens[i + 1];

      if (!this->containsHandler(key))
      {
        throw MapRotationParseError(std::format("Invalid key '{}'", key));
      }

      this->addEntry(key, value);
    }
  }

  bool MapRotation::RotationData::empty() const noexcept
  {
    return this->rotationEntries_.empty();
  }

  bool MapRotation::RotationData::contains(const std::string& key, const std::string& value) const
  {
    return std::ranges::any_of(this->rotationEntries_, [&](const auto& entry)
    {
      return entry.first == key && entry.second == value;
    });
  }

  bool MapRotation::RotationData::containsHandler(const std::string& key) const
  {
    return this->rotationHandlers_.contains(key);
  }

  void MapRotation::RotationData::clear() noexcept
  {
    this->rotationEntries_.clear();
  }

  nlohmann::json MapRotation::RotationData::to_json() const
  {
    std::vector<std::string> mapVector;
    std::vector<std::string> gametypeVector;

    for (const auto& [key, val] : this->rotationEntries_)
    {
      if (key == "map"s)
      {
        mapVector.emplace_back(val);
      }
      else if (key == "gametype"s)
      {
        gametypeVector.emplace_back(val);
      }
    }

    auto mapRotationJSON = nlohmann::json
    {
      { "maps", mapVector },
      { "gametypes", gametypeVector },
    };

    return mapRotationJSON;
  }

  void MapRotation::ParseRotation(const std::string& data)
  {
    try
    {
      DedicatedRotation.parse(data);
    }
    catch (const std::exception& ex)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "{}. {} contains invalid data!\n", ex.what(), SVMapRotation->name);
    }

    Logger::Debug("DedicatedRotation size after parsing is '{}'", DedicatedRotation.getEntriesSize());
  }

  void MapRotation::RandomizeMapRotation()
  {
    if (SVRandomMapRotation.get<bool>())
    {
      Logger::Print(Game::CON_CHANNEL_SERVER, "Randomizing the map rotation\n");
      DedicatedRotation.randomize();
    }
    else
    {
      Logger::Debug("Map rotation was not randomized");
    }
  }

  void MapRotation::LoadMapRotation()
  {
    static auto loaded = false;
    if (loaded)
    {
      // Load the rotation once
      return;
    }

    loaded = true;

    const std::string mapRotation = SVMapRotation->current.string;
    // People may have sv_mapRotation empty because they only use 'addMap' or 'addGametype'
    if (!mapRotation.empty())
    {
      Logger::Debug("{} is not empty. Parsing...", SVMapRotation->name);
      ParseRotation(mapRotation);
      RandomizeMapRotation();
    }
    else if (!DedicatedRotation.empty())
    {
      // They added maps or game modes using 'addMap' or 'addGametype'
      RandomizeMapRotation();
    }
  }

  void MapRotation::AddMapRotationCommands()
  {
    Command::AddSV("addMap", [](const Command::Params* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("{} <map name> : add a map to the map rotation\n", params->get(0));
        return;
      }

      DedicatedRotation.addEntry("map", params->get(1));
    });

    Command::AddSV("addGametype", [](const Command::Params* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("{} <gametype> : add a game mode to the map rotation\n", params->get(0));
        return;
      }

      DedicatedRotation.addEntry("gametype", params->get(1));
    });

    // x64 compiles out map_rotate along with the rest of the operator
    // commands, presumably since its playlists did the rotating. So we
    // register it here, which is where x86 does it as well.
    //
    Command::AddSV("map_rotate", [](const Command::Params* params)
    {
      if (Dedicated::DeferMapCommand(params))
        return;

      SV_MapRotate_f();
    });
  }

  bool MapRotation::Contains(const std::string& key, const std::string& value)
  {
    return DedicatedRotation.contains(key, value);
  }

  nlohmann::json MapRotation::to_json()
  {
    return DedicatedRotation.to_json();
  }

  bool MapRotation::ShouldRotate()
  {
    if (!Dedicated::IsEnabled() && Dvar::Var("party_host").get<bool>())
    {
      Logger::Warning(Game::CON_CHANNEL_SERVER, "Not performing map rotation as we are hosting a party!\n");
      SVDontRotate.set(true);
      return false;
    }

    if (Dedicated::IsEnabled() && SVDontRotate.get<bool>())
    {
      Logger::Print(Game::CON_CHANNEL_SERVER, "Not performing map rotation as sv_dontRotate is true\n");
      SVDontRotate.set(true);
      return false;
    }

    if (Party::IsEnabled() && Dvar::Var("party_host").get<bool>())
    {
      Logger::Warning(Game::CON_CHANNEL_SERVER, "Not performing map rotation as we are hosting a lobby server!\n");
      return false;
    }

    return true;
  }

  void MapRotation::ApplyMap(const std::string& map)
  {
    assert(!map.empty());

    if (Game::dvar_cheats->current.enabled)
    {
      Command::Execute(std::format("devmap {}", map), true);
    }
    else
    {
      Command::Execute(std::format("map {}", map), true);
    }
  }

  void MapRotation::ApplyGametype(const std::string& gametype)
  {
    assert(!gametype.empty());
    Game::Dvar_SetStringByName("g_gametype", gametype.data());
  }

  void MapRotation::ApplyExec(const std::string& name)
  {
    assert(!name.empty());
    Command::Execute(std::format("exec game_settings/{}", name), false);
  }

  void MapRotation::RestartCurrentMap()
  {
    std::string svMapname = (*Game::sv_mapname)->current.string;

    if (svMapname.empty())
    {
      Logger::Print(Game::CON_CHANNEL_SERVER, "{} dvar is empty! Defaulting to mp_afghan\n", (*Game::sv_mapname)->name);
      svMapname = "mp_afghan"s;
    }

    ApplyMap(svMapname);
  }

  void MapRotation::ApplyRotation(RotationData& rotation)
  {
    assert(!rotation.empty());

    // Continue to apply gametype until a map is found
    std::size_t i = 0;
    while (i < rotation.getEntriesSize())
    {
      const auto& entry = rotation.getNextEntry();
      rotation.callHandler(entry);
      Logger::Print("MapRotation: applying key '{}' with value '{}'\n", entry.first, entry.second);

      if (entry.first == "map"s)
      {
        // Map was found so we exit the loop
        break;
      }

      ++i;
    }

    if (i == rotation.getEntriesSize())
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "Map rotation does not contain any map. Restarting\n");
      RestartCurrentMap();
    }
  }

  void MapRotation::ApplyMapRotationCurrent(const std::string& data)
  {
    assert(!data.empty());

    // Ook, ook, eek
    Logger::Warning(Game::CON_CHANNEL_SERVER, "You are using deprecated {}\n", SVMapRotationCurrent->name);

    RotationData rotationCurrent;
    rotationCurrent.setHandler("map", ApplyMap);
    rotationCurrent.setHandler("gametype", ApplyGametype);
    rotationCurrent.setHandler("exec", ApplyExec);

    try
    {
      Logger::Debug("Parsing {}", SVMapRotationCurrent->name);
      rotationCurrent.parse(data);
    }
    catch (const std::exception& ex)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "{}. {} contains invalid data!\n", ex.what(), SVMapRotationCurrent->name);
    }

    Game::Dvar_SetString(SVMapRotationCurrent, "");

    if (rotationCurrent.empty())
    {
      Logger::Print(Game::CON_CHANNEL_SERVER, "{} is empty or contains invalid data. Restarting map\n", SVMapRotationCurrent->name);
      RestartCurrentMap();
      return;
    }

    ApplyRotation(rotationCurrent);
  }

  void MapRotation::SetNextMap(RotationData& rotation)
  {
    assert(!rotation.empty());

    const auto& entry = rotation.peekNextEntry();
    if (entry.first == "map"s)
    {
      SVNextMap.set(entry.second);
    }
    else
    {
      ClearNextMap();
    }
  }

  void MapRotation::SetNextMap(const char* value)
  {
    assert(value);
    SVNextMap.set(value);
  }

  void MapRotation::ClearNextMap()
  {
    SVNextMap.set("");
  }

  void MapRotation::SV_MapRotate_f()
  {
    if (!ShouldRotate())
    {
      return;
    }

    Logger::Print(Game::CON_CHANNEL_SERVER, "Rotating map...\n");

    // This takes priority because of backwards compatibility
    const std::string mapRotationCurrent = SVMapRotationCurrent->current.string;
    if (!mapRotationCurrent.empty())
    {
      Logger::Debug("Applying {}", SVMapRotationCurrent->name);
      ApplyMapRotationCurrent(mapRotationCurrent);
      ClearNextMap();
      return;
    }

    LoadMapRotation();
    if (DedicatedRotation.empty())
    {
      Logger::Print(Game::CON_CHANNEL_SERVER, "{} is empty or contains invalid data. Restarting map\n", SVMapRotation->name);
      RestartCurrentMap();
      SetNextMap("map_restart");
      return;
    }

    ApplyRotation(DedicatedRotation);
    SetNextMap(DedicatedRotation);
  }

  void MapRotation::RegisterMapRotationDvars()
  {
    SVMapRotation = Game::Dvar_RegisterString("sv_mapRotation", "", Game::DVAR_NONE, "List of maps for the server to play");
    SVMapRotationCurrent = Game::Dvar_RegisterString("sv_mapRotationCurrent", "", Game::DVAR_NONE, "Current map in the map rotation");
    SVRandomMapRotation = Dvar::Register<bool>("sv_randomMapRotation", false, Game::DVAR_ARCHIVE, "Randomize map rotation when true");
    SVDontRotate = Dvar::Register<bool>("sv_dontRotate", false, Game::DVAR_NONE, "Do not perform map rotation");
    SVNextMap = Dvar::Register<const char*>("sv_nextMap", "", Game::DVAR_SERVERINFO, "");
  }

  // Rotate the map when the level ends, and then end it.
  //
  // x86's ExitLevel() adds map_rotate to the command buffer first, but x64
  // compiles that command out, and the call to it went with it. So we add it
  // ourselves before going on to the game's ExitLevel().
  //
  void MapRotation::ExitLevel_Hk()
  {
    Game::Cbuf_AddText(0, "map_rotate\n");
    Utils::Hook::Call<void()>(0x14019CAF0)(); // ExitLevel
  }

  MapRotation::MapRotation()
  {
    Events::OnSVInit(AddMapRotationCommands);
    Utils::Hook(0x1401A3FE5, ExitLevel_Hk, HOOK_JUMP).install()->quick(); // GScr_ExitLevel

    DedicatedRotation.setHandler("map", ApplyMap);
    DedicatedRotation.setHandler("gametype", ApplyGametype);
    DedicatedRotation.setHandler("exec", ApplyExec);

    Events::OnDvarInit(RegisterMapRotationDvars);
  }
}
