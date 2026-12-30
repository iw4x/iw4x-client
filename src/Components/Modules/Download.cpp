#include <Utils/InfoString.hpp>
#include <Utils/WebIO.hpp>

#include "Download.hpp"
#include "Events.hpp"
#include "MapRotation.hpp"
#include "Maps.hpp"
#include "ModList.hpp"
#include "Node.hpp"
#include "Party.hpp"
#include "ServerInfo.hpp"

#include <mongoose.h>

#define MG_OVERRIDE_LOG_FN

namespace Components
{
  static mg_mgr Mgr;

  Dvar::Var Download::SV_wwwDownload;
  Dvar::Var Download::SV_wwwBaseUrl;

  Dvar::Var Download::UIDlTimeLeft;
  Dvar::Var Download::UIDlProgress;
  Dvar::Var Download::UIDlTransRate;

  Download::ClientDownload Download::CLDownload;

  std::jthread Download::ServerThread;
  volatile bool Download::Terminate;
  bool Download::ServerRunning;

  std::string Download::MongooseLogBuffer;

#pragma region Client

  namespace
  {
    constexpr std::size_t MAX_DOWNLOAD_NAME_LENGTH = 64;
    constexpr std::size_t MAX_MOD_LIST_SIZE = 4 * 1024 * 1024;

    bool IsSafeNameChar(const char c)
    {
      return (c >= 'a' && c <= 'z') ||
             (c >= 'A' && c <= 'Z') ||
             (c >= '0' && c <= '9') || c == '_'
                                    || c == '-';
    }
  }

  bool Download::IsValidModName(const std::string& mod)
  {
    // Make sure it looks like mods/<name>. We also accept a backslash since
    // it's just as safe.
    //
    const auto prefix = Utils::String::ToLower(mod.substr(0, 5));
    if (mod.size() <= 5 || mod.size() > MAX_DOWNLOAD_NAME_LENGTH || (prefix != "mods/" && prefix != "mods\\"))
    {
      return false;
    }

    const auto name = mod.substr(5);
    if (name.starts_with('.') || Utils::String::Contains(name, ".."))
    {
      return false;
    }

    return std::ranges::all_of(name, [](const char c) { return IsSafeNameChar(c) || c == '.'; });
  }

  bool Download::IsValidMapName(const std::string& map)
  {
    if (map.empty() || map.size() > MAX_DOWNLOAD_NAME_LENGTH)
    {
      return false;
    }

    return std::ranges::all_of(map, IsSafeNameChar);
  }

  void Download::InitiateMapDownload(const std::string& map, bool needPassword)
  {
    InitiateClientDownload(map, needPassword, true);
  }

  void Download::InitiateClientDownload(const std::string& mod, bool needPassword, bool map, bool downloadOnly)
  {
    if (CLDownload.running_) return;

    if (map ? !IsValidMapName(mod) : !IsValidModName(mod))
    {
      Party::ConnectError(map ? "Invalid join response: Bad map name." : "Invalid join response: Bad mod name.");
      return;
    }

    Scheduler::Once([]
    {
      UIDlTimeLeft.set(Utils::String::FormatTimeSpan(0));
      UIDlProgress.set("Fetching file list");
      UIDlTransRate.set("0.0 MB/s");
    }, Scheduler::Pipeline::MAIN);

    Command::Execute("openmenu mod_download_popmenu", false);

    if (needPassword)
    {
      const auto password = Dvar::Var("password").get<std::string>();
      if (password.empty())
      {
        // shouldn't ever happen but this is safe
        Party::ConnectError("A password is required to connect to this server!");
        return;
      }

      CLDownload.hashedPassword_ = Utils::String::DumpHex(Utils::Cryptography::SHA256::Compute(password), "");
    }

    CLDownload.running_ = true;
    CLDownload.isMap_ = map;
    CLDownload.mod_ = mod;
    CLDownload.terminateThread_ = false;
    CLDownload.downloadOnly_ = downloadOnly;
    CLDownload.totalBytes_ = 0;
    CLDownload.lastTimeStamp_ = 0;
    CLDownload.downBytes_ = 0;
    CLDownload.timeStampBytes_ = 0;
    CLDownload.isPrivate_ = needPassword;
    CLDownload.target_ = Party::Target();
    CLDownload.thread_ = std::jthread(ModDownloader, &CLDownload);
  }

  bool Download::ParseModList(ClientDownload* download, const std::string& list)
  {
    if (!download) return false;
    download->files_.clear();

    nlohmann::json listData;
    try
    {
      listData = nlohmann::json::parse(list);
    }
    catch (const nlohmann::json::parse_error& ex)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "JSON Parse Error: {}\n", ex.what());
      return false;
    }

    if (!listData.is_array())
    {
      return false;
    }

    download->totalBytes_ = 0;
    const nlohmann::json::array_t listDataArray = listData;

    for (auto& file : listDataArray)
    {
      if (!file.is_object()) return false;

      try
      {
        const auto hash = file.at("hash").get<std::string>();
        const auto name = file.at("name").get<std::string>();
        const auto size = file.at("size").get<std::size_t>();

        ClientDownload::File fileEntry;
        fileEntry.name = name;
        fileEntry.hash = hash;
        fileEntry.size = size;
        fileEntry.isMap = download->isMap_;

        if (!fileEntry.name.empty() && fileEntry.allowed())
        {
          download->files_.push_back(fileEntry);
          download->totalBytes_ += fileEntry.size;
        }
      }
      catch (const nlohmann::json::exception& ex)
      {
        Logger::PrintError(Game::CON_CHANNEL_ERROR, "JSON Error: {}\n", ex.what());
        return false;
      }
    }

    return true;
  }

  std::string Download::
  GetFilePath (const ClientDownload* d, const ClientDownload::File& f)
  {
    return std::format ("{}{}/{}", d->isMap_ ? "usermaps/" : "", d->mod_, f.name);
  }

  void Download::
  EndParty (ClientDownload* d, std::string reason)
  {
    d->thread_.detach ();
    d->clear ();

    Scheduler::Once ([reason = std::move (reason)] ()
    {
      Dvar::Var ("partyend_reason").set (reason);

      Command::Execute ("closemenu mod_download_popmenu");
      Command::Execute ("openmenu menu_xboxlive_partyended");
    },
    Scheduler::Pipeline::CLIENT);
  }

  bool Download::DownloadFile(ClientDownload* download, unsigned int index)
  {
    if (!download || download->files_.size() <= index) return false;

    auto file = download->files_[index];

    assert(file.allowed());

    const auto path = GetFilePath(download, file);

    if (Utils::IO::FileExists(path))
    {
      Scheduler::Once([name = file.name]
      {
        UIDlProgress.set(std::format("Checking {}", name));
      }, Scheduler::Pipeline::MAIN);

      auto data = Utils::IO::ReadFile(path);
      if (data.size() == file.size && Utils::String::DumpHex(Utils::Cryptography::SHA256::Compute(data), "") == file.hash)
      {
        download->downBytes_ += file.size;
        return true;
      }
    }

    auto host = "http://" + download->target_.getString();
    auto fastHost = SV_wwwBaseUrl.get<std::string>();
    if (Utils::String::StartsWith(fastHost, "https://"))
    {
      download->thread_.detach();
      download->clear();

      Scheduler::Once([]
      {
        Command::Execute("closemenu mod_download_popmenu");
        Party::ConnectError("HTTPS not supported for downloading!");
      }, Scheduler::Pipeline::CLIENT);

      return false;
    }

    if (!Utils::String::StartsWith(fastHost, "http://"))
    {
      fastHost = "http://" + fastHost;
    }

    std::string url;

    // file directory for fasthost looks like this
    // /-usermaps
    //  /-mp_test
    //    -mp_test.ff
    //    -mp_test.iwd
    //   /-mp_whatever
    //    /-mp_whatever.ff
    // /-mods
    //  /-mod1
    //    -mod1.iwd
    //    -mod.ff
    //  /-mod2
    //   ...
    if (SV_wwwDownload.get<bool>())
    {
      if (!Utils::String::EndsWith(fastHost, "/")) fastHost.append("/");
      url = fastHost + path;
    }
    else
    {
      url = host + "/file/" + (download->isMap_ ? "map/" : "") + file.name;
    }

    // Log the url before we add the password hash to it. The server accepts
    // the hash on its own, so it's as good as the password itself.
    //
    Logger::Print("Downloading from url {}\n", url);

    if (!SV_wwwDownload.get<bool>() && download->isPrivate_)
    {
      url.append("?password=" + download->hashedPassword_);
    }

    FileDownload fDownload;
    fDownload.file = file;
    fDownload.index = index;
    fDownload.download = download;
    fDownload.downloading = true;
    fDownload.receivedBytes = 0;

    Utils::String::Replace(url, " ", "%20");

    Scheduler::Once([name = file.name]
    {
      UIDlProgress.set(std::format("Requesting {}", name));
    }, Scheduler::Pipeline::MAIN);

    download->valid_ = true;

    fDownload.downloading = true;

    Utils::WebIO webIO;
    webIO.setMaxResponseSize(std::max<std::size_t>(file.size, 1)); // Zero would mean no limit.
    webIO.setFollowRedirects(false);

    // The fasthost is chosen by the server, so don't let it point us at
    // loopback or LAN services, unless the game server itself is on such a
    // network.
    //
    if (SV_wwwDownload.get<bool>() && !download->target_.isLocal() && !download->target_.isLoopback())
    {
      webIO.setAllowPrivateHosts(false);
    }

    webIO.setProgressCallback([&fDownload, &webIO](std::size_t bytes, std::size_t)
    {
      if(!fDownload.downloading || fDownload.download->terminateThread_)
      {
        webIO.cancelDownload();
        return;
      }

      DownloadProgress(&fDownload, bytes - fDownload.receivedBytes);
    });

    auto result = false;
    fDownload.buffer = webIO.get(url, &result);
    if (!result) fDownload.buffer.clear();

    fDownload.downloading = false;

    download->valid_ = false;

    if (fDownload.buffer.size() != file.size || Utils::Cryptography::SHA256::Compute(fDownload.buffer, true) != file.hash)
    {
      return false;
    }

    if (download->isMap_) Utils::IO::CreateDir("usermaps/" + download->mod_);
    Utils::IO::WriteFile(path, fDownload.buffer);

    return true;
  }

  void Download::ModDownloader(ClientDownload* download)
  {
    if (!download) download = &CLDownload;

    try
    {
      ModDownloaderInternal(download);
    }
    catch (const std::exception& ex)
    {
      Logger::PrintError(Game::CON_CHANNEL_ERROR, "Download failed: {}\n", ex.what());

      if (download->terminateThread_) return;

      if (download->thread_.joinable())
      {
        download->thread_.detach();
      }

      download->clear();

      Scheduler::Once([]
      {
        Command::Execute("closemenu mod_download_popmenu");
        Party::ConnectError("Failed to download the mod!");
      }, Scheduler::Pipeline::CLIENT);
    }
  }

  void Download::ModDownloaderInternal(ClientDownload* download)
  {
    const auto host = "http://" + download->target_.getString();

    const auto listUrl = host + (download->isMap_ ? "/map" : "/list") + (download->isPrivate_ ? ("?password=" + download->hashedPassword_) : "");

    const auto list = Utils::WebIO("IW4x", listUrl).setTimeout(5000)->setMaxResponseSize(MAX_MOD_LIST_SIZE)->setFollowRedirects(false)->get();
    if (list.empty())
    {
      if (download->terminateThread_) return;

      download->thread_.detach();
      download->clear();

      Scheduler::Once([]
      {
        Command::Execute("closemenu mod_download_popmenu");
        Party::ConnectError("Failed to download the modlist!");
      }, Scheduler::Pipeline::CLIENT);

      return;
    }

    if (download->terminateThread_) return;

    if (!ParseModList(download, list))
    {
      if (download->terminateThread_) return;

      download->thread_.detach();
      download->clear();

      Scheduler::Once([]
      {
        Command::Execute("closemenu mod_download_popmenu");
        Party::ConnectError("Failed to parse the modlist!");
      }, Scheduler::Pipeline::CLIENT);

      return;
    }

    if (download->terminateThread_) return;

    static std::string mod;
    mod = download->mod_;

    for (std::size_t i = 0; i < download->files_.size(); ++i)
    {
      if (download->terminateThread_) return;

      if (!DownloadFile(download, static_cast<unsigned int>(i)))
      {
        if (download->terminateThread_) return;

        EndParty(download, std::format("Failed to download file: {}!", download->files_[i].name));
        return;
      }
    }

    // Mods and user maps are usually built for x86, so convert their zones
    // now, while the download menu is up, and not once they load (see
    // ZoneConvert). Note that this includes the zones that were here before
    // the download, since these may not be converted yet.
    //
    for (const auto& file : download->files_)
    {
      if (download->terminateThread_) return;

      if (!file.name.ends_with(".ff")) continue;

      Scheduler::Once([name = file.name]
      {
        UIDlProgress.set(std::format("Converting {}", name));
      }, Scheduler::Pipeline::MAIN);

      if (const auto error = ZoneConvert::UpdateUserZone(GetFilePath(download, file)))
      {
        if (download->terminateThread_) return;

        Logger::PrintError(Game::CON_CHANNEL_ERROR, "{}\n", *error);

        EndParty(download, std::format("Failed to convert file: {}!", file.name));
        return;
      }
    }

    if (download->terminateThread_) return;

    download->thread_.detach();
    download->clear();

    if (download->isMap_)
    {
      Scheduler::Once([]
      {
        Command::Execute("reconnect", false);
      }, Scheduler::Pipeline::CLIENT);
    }
    else
    {
      // Run this on the main thread
      Scheduler::Once([download]
        {
          Game::Dvar_SetString(*Game::fs_gameDirVar, mod.data());

          auto statFile = (*Game::fs_basepath)->current.string + "\\players\\"s + mod + "\\iw4x.stat"s;
          bool statFileExists = Utils::IO::FileExists(statFile);

          Logger::Print("Mod {} downloaded!\n", mod);
          mod.clear();

          Command::Execute("closemenu mod_download_popmenu");

          if (!statFileExists && !download->downloadOnly_)
          {
            Logger::Print("Opening stats menu...\n");
            Command::Execute("openmenu stats_mod_warning");
          }
          else {
            if (ModList::cl_modVidRestart.get<bool>())
            {
              Logger::Print("Restarting video...\n");
              Command::Execute("vid_restart");
            }

            if (!download->downloadOnly_)
            {
              Logger::Print("Reconnecting to server...\n");
              Command::Execute("reconnect");
            }
          }
        }, Scheduler::Pipeline::MAIN);
      }
  }

  void Download::DownloadProgress(FileDownload* fDownload, std::size_t bytes)
  {
    fDownload->receivedBytes += bytes;
    fDownload->download->downBytes_ += bytes;
    fDownload->download->timeStampBytes_ += bytes;

    static volatile bool framePushed = false;

    if (!framePushed)
    {
      double progress = 0;
      if (fDownload->download->totalBytes_)
      {
        progress = (100.0 / fDownload->download->totalBytes_) * fDownload->download->downBytes_;
      }

      static std::uint32_t dlIndex, dlSize, dlProgress;
      dlIndex = fDownload->index + 1;
      dlSize = static_cast<std::uint32_t>(fDownload->download->files_.size());
      dlProgress = static_cast<std::uint32_t>(progress);

      framePushed = true;
      Scheduler::Once([]
      {
        framePushed = false;
        UIDlProgress.set(std::format("({}/{}) {}%", dlIndex, dlSize, dlProgress));
      }, Scheduler::Pipeline::MAIN);
    }

    auto delta = Game::Sys_Milliseconds() - fDownload->download->lastTimeStamp_;
    if (delta > 300)
    {
      const auto doFormat = fDownload->download->lastTimeStamp_ != 0;
      fDownload->download->lastTimeStamp_ = Game::Sys_Milliseconds();

      const auto dataLeft = fDownload->download->totalBytes_ - fDownload->download->downBytes_;

      int timeLeft = 0;
      if (fDownload->download->timeStampBytes_)
      {
        const double timeLeftD = ((1.0 * dataLeft) / fDownload->download->timeStampBytes_) * delta;
        timeLeft = static_cast<int>(timeLeftD);
      }

      if (doFormat)
      {
        static std::size_t dlTsBytes;
        static int dlDelta, dlTimeLeft;
        dlTimeLeft = timeLeft;
        dlDelta = delta;
        dlTsBytes = fDownload->download->timeStampBytes_;

        Scheduler::Once([]
        {
          UIDlTimeLeft.set(Utils::String::FormatTimeSpan(dlTimeLeft));
          UIDlTransRate.set(Utils::String::FormatBandwidth(dlTsBytes, dlDelta));
        }, Scheduler::Pipeline::MAIN);
      }

      fDownload->download->timeStampBytes_ = 0;
    }
  }

#pragma endregion

#pragma region Server

  void Download::LogFn(char c, [[maybe_unused]] void* param)
  {
    // Truncate & print if buffer is 1024 characters in length or otherwise only print when we reached a 'new line'
    if (!std::isprint(static_cast<unsigned char>(c)) || MongooseLogBuffer.size() == 1024)
    {
      Logger::Print(Game::CON_CHANNEL_NETWORK, "{}\n", MongooseLogBuffer);
      MongooseLogBuffer.clear();
      return;
    }

    MongooseLogBuffer.push_back(c);
  }

  void Download::ReplyError(mg_connection* connection, int code, std::string messageOverride)
  {
    std::string msg{};
    switch(code)
    {
    case 400:
      msg = "Bad request";
      break;

    case 403:
      msg = "Forbidden";
      break;

    case 404:
      msg = "Not found";
      break;
    }

    if (!messageOverride.empty())
    {
      msg = messageOverride;
    }

    mg_http_reply(connection, code, "Content-Type: text/plain\r\n", "%s", msg.c_str());
  }

  void Download::Reply(mg_connection* connection, const std::string& contentType, const std::string& data)
  {
    const auto formatted = std::format("Content-Type: {}\r\nAccess-Control-Allow-Origin: *\r\n", contentType);
    mg_http_reply(connection, 200, formatted.c_str(), "%s", data.c_str());
  }

  bool VerifyPassword([[maybe_unused]] mg_connection* c, [[maybe_unused]] const mg_http_message* hm)
  {
    const std::string g_password = *Game::g_password ? (*Game::g_password)->current.string : "";
    if (g_password.empty()) return true;

    // SHA256 hashes are 64 characters long but we're gonna be safe here
    char buffer[128]{};
    const auto len = mg_http_get_var(&hm->query, "password", buffer, sizeof(buffer));

    if (len <= 0)
    {
      Download::ReplyError(c, 403, "Password Required");
      return false;
    }

    const auto password = std::string(buffer, len);
    if (password != Utils::String::DumpHex(Utils::Cryptography::SHA256::Compute(g_password), ""))
    {
      Download::ReplyError(c, 403, "Invalid Password");
      return false;
    }

    return true;
  }

  // A file on its way to a client. The connection owns it through fn_data,
  // which is null on every other connection.
  //
  struct FileTransfer
  {
    std::ifstream stream;
    std::uint64_t remaining;
    std::uint64_t lastProgress; // When the client last took some of the data, in ms.
  };

  // Mongoose has no timeout of its own, so a client that stops reading but
  // stays connected would keep its transfer and the file open forever. Any
  // progress counts, so this doesn't limit how slow a client can be.
  //
  constexpr std::uint64_t FILE_TRANSFER_TIMEOUT = 60 * 1000;

  // Queue the next chunk once the previous one is out. Mongoose keeps
  // everything we queue in memory until the client has received it, so
  // queueing a whole iwd costs its size for each client downloading it.
  //
  static void SendNextChunk(mg_connection* c, FileTransfer* transfer)
  {
    // Only used by the mongoose thread.
    //
    static std::array<char, 64 * 1024> chunk;

    if (c->send.len > 0 || c->is_closing || c->is_draining)
    {
      return;
    }

    const auto count = static_cast<std::size_t>(std::min<std::uint64_t>(transfer->remaining, chunk.size()));

    // If the file got shorter in the meantime, then we can't keep the
    // Content-Length we promised. Hang up so that the download fails right
    // away instead of waiting for the rest.
    //
    if (count > 0 && (!transfer->stream.read(chunk.data(), static_cast<std::streamsize>(count)) || !mg_send(c, chunk.data(), count)))
    {
      c->is_closing = TRUE;
      return;
    }

    transfer->remaining -= count;

    if (transfer->remaining == 0)
    {
      c->is_draining = TRUE;
    }
  }

  struct FileHash
  {
    std::uint64_t size;
    std::string hash;
  };

  // Return the size and hash of a file, or nullopt if it's missing or empty.
  //
  // Hashing the mod takes a while and every client that needs a file asks for
  // it, so we reuse a hash for as long as the file's size and modification
  // time stay the same. That way a file replaced on a running server is still
  // picked up by the next request.
  //
  static std::optional<FileHash> HashFile(const std::filesystem::path& path)
  {
    struct CacheEntry
    {
      std::uintmax_t size;
      std::filesystem::file_time_type time;
      FileHash hash;
    };

    // Only used by the mongoose thread.
    //
    static std::unordered_map<std::string, CacheEntry> cache;

    std::error_code error;

    const auto size = std::filesystem::file_size(path, error);
    if (error || size == 0)
    {
      return {};
    }

    const auto time = std::filesystem::last_write_time(path, error);
    if (error)
    {
      return {};
    }

    const auto key = path.generic_string();
    const auto entry = cache.find(key);
    if (entry != cache.end() && entry->second.size == size && entry->second.time == time)
    {
      return entry->second.hash;
    }

    FileHash result{ size, Utils::Cryptography::SHA256::ComputeFile(key, true) };
    if (result.hash.empty())
    {
      return {};
    }

    // Don't keep the hash of a file that changed while we were reading it.
    //
    if (std::filesystem::file_size(path, error) == size && std::filesystem::last_write_time(path, error) == time)
    {
      cache.insert_or_assign(key, CacheEntry{ size, time, result });
    }

    return result;
  }

  std::optional<std::string> Download::InfoHandler([[maybe_unused]] mg_connection* c, [[maybe_unused]] const mg_http_message* hm)
  {
    if (!(*Game::sv_running)->current.enabled)
    {
      // Game is not running ,cannot return info
      return std::nullopt;
    }

    const auto status = ServerInfo::GetInfo();
    const auto host = ServerInfo::GetHostInfo();

    std::unordered_map<std::string, nlohmann::json> info;
    info["status"] = status.to_json();
    info["host"] = host.to_json();
    info["map_rotation"] = MapRotation::to_json();
    info["dedicated"] = Dedicated::com_dedicated->current.integer;

    std::vector<nlohmann::json> players;

    // Build player list
    for (std::size_t i = 0; i < Game::MAX_CLIENTS; ++i)
    {
      std::unordered_map<std::string, nlohmann::json> playerInfo;
      // Insert default values
      playerInfo["score"] = 0;
      playerInfo["ping"] = 0;
      playerInfo["name"] = "Unknown Soldier";
      playerInfo["test_client"] = 0;

      if (Dedicated::IsRunning())
      {
        if (Game::svs_clients[i].header.state < Game::CS_ACTIVE) continue;
        if (!Game::svs_clients[i].gentity || !Game::svs_clients[i].gentity->client) continue;

        playerInfo["score"] = Game::SV_GameClientNum_Score(static_cast<int>(i));
        playerInfo["ping"] = Game::svs_clients[i].ping;
        playerInfo["name"] = Game::svs_clients[i].name;
        playerInfo["test_client"] = Game::svs_clients[i].bIsTestClient;
      }
      else
      {
        // Score and ping are irrelevant
        const auto* name = Game::PartyHost_GetMemberName(Game::g_lobbyData, static_cast<int>(i));
        if (!name || !*name) continue;

        playerInfo["name"] = name;
      }

      players.emplace_back(playerInfo);
    }

    info["players"] = players;
    std::string out = nlohmann::json(info).dump();

    return { out };
  }

  std::optional<std::string> Download::ListHandler([[maybe_unused]] mg_connection* c, [[maybe_unused]] const mg_http_message* hm)
  {
    nlohmann::json jsonList;

    if (!VerifyPassword(c, hm))
    {
      // Custom reply done in VerifyPassword
      return {};
    }

    const std::filesystem::path fsGame = (*Game::fs_gameDirVar)->current.string;

    if (!fsGame.empty())
    {
      std::vector<nlohmann::json> fileList;

      const auto path = (*Game::fs_basepath)->current.string / fsGame;
      auto list = FileSystem::GetSysFileList(path.generic_string(), "iwd", false);
      list.emplace_back("mod.ff");

      for (const auto& file : list)
      {
        auto filename = path / file;

        if (Utils::String::ToLower(file).find("_svr_") != std::string::npos) // Files that are 'server only' are skipped
        {
          continue;
        }

        const auto fileHash = HashFile(filename);
        if (!fileHash)
        {
          continue;
        }

        std::unordered_map<std::string, nlohmann::json> jsonFileList;
        jsonFileList["name"] = file;
        jsonFileList["size"] = fileHash->size;
        jsonFileList["hash"] = fileHash->hash;

        fileList.emplace_back(jsonFileList);
      }

      jsonList = fileList;
    }

    std::string out = jsonList.dump();

    return { out };
  }

  std::optional<std::string> Download::MapHandler([[maybe_unused]] mg_connection* c, [[maybe_unused]] const mg_http_message* hm)
  {
    nlohmann::json jsonList;

    if (!VerifyPassword(c, hm))
    {
      // Custom reply done in VerifyPassword
      return {};
    }

    const std::string mapName = Party::IsInUserMapLobby() ? (*Game::ui_mapname)->current.string : Maps::GetUserMap()->getName();
    if ((Maps::GetUserMap()->isValid() || Party::IsInUserMapLobby()) && !mapName.empty())
    {
      std::vector<nlohmann::json> fileList;

      const std::filesystem::path basePath = (*Game::fs_basepath)->current.string;
      const auto path = basePath / "usermaps" / mapName;

      for (std::size_t i = 0; i < ARRAYSIZE(Maps::UserMapFiles); ++i)
      {
        const auto filename = std::format("{}\\{}{}", path.generic_string(), mapName, Maps::UserMapFiles[i]);

        std::unordered_map<std::string, nlohmann::json> file;
        const auto fileHash = HashFile(filename);
        if (!fileHash)
        {
          continue;
        }

        file["name"] = mapName + Maps::UserMapFiles[i];
        file["size"] = fileHash->size;
        file["hash"] = fileHash->hash;

        fileList.emplace_back(file);
      }

      jsonList = fileList;
    }

    std::string out = jsonList.dump();

    return { out };
  }

  std::optional<std::string> Download::FileHandler(mg_connection* c, const mg_http_message* hm)
  {
    if (!VerifyPassword(c, hm))
    {
      // Custom reply done in VerifyPassword
      return {};
    }

    std::string url(hm->uri.ptr, hm->uri.len);

    Utils::String::Replace(url, "\\", "/");

    if (!url.starts_with("/file/"))
    {
      ReplyError(c, 400);
      return {};
    }

    url = url.substr(6); // Strip /file/
    Utils::String::Replace(url, "%20", " ");

    // Make sure the request is a bare file name (optionally prefixed with
    // map/), never a path. Note that we also reject control characters since
    // a NUL would cut off the extension we check below.
    //
    {
      const auto name = url.starts_with("map/") ? url.substr(4) : url;
      if (name.empty() || Utils::String::Contains(name, "..") || Utils::String::Contains(name, ":") || Utils::String::Contains(name, "/")
        || std::ranges::any_of(name, [](const char ch) { return static_cast<unsigned char>(ch) < 0x20; }))
      {
        ReplyError(c, 403);
        return {};
      }
    }

    auto isMap = false;
    if (url.starts_with("map/"))
    {
      isMap = true;
      url = url.substr(4); // Strip map/

      std::string mapName = (Party::IsInUserMapLobby() ? (*Game::ui_mapname)->current.string : Maps::GetUserMap()->getName());
      auto isValidFile = false;
      for (std::size_t i = 0; i < ARRAYSIZE(Maps::UserMapFiles); ++i)
      {
        if (url == (mapName + Maps::UserMapFiles[i]))
        {
          isValidFile = true;
          break;
        }
      }

      if ((!Maps::GetUserMap()->isValid() && !Party::IsInUserMapLobby()) || !isValidFile)
      {
        ReplyError(c, 403);
        return {};
      }

      url = std::format("usermaps\\{}\\{}", mapName, url);
    }
    else
    {
      // The filesystem is case-insensitive, so the server-only check has to
      // be as well.
      //
      if ((!url.ends_with(".iwd") && url != "mod.ff") || Utils::String::ToLower(url).find("_svr_") != std::string::npos)
      {
        ReplyError(c, 403);
        return {};
      }
    }

    const std::string fsGame = (*Game::fs_gameDirVar)->current.string;
    const auto path = std::format("{}\\{}{}", (*Game::fs_basepath)->current.string, isMap ? ""s : (fsGame + "\\"s), url);

    auto transfer = std::make_unique<FileTransfer>();
    std::streamoff size = -1;

    if (isMap || !fsGame.empty())
    {
      transfer->stream.open(path, std::ios::binary | std::ios::ate);
      if (transfer->stream.is_open())
      {
        size = transfer->stream.tellg();
        transfer->stream.seekg(0, std::ios::beg);
      }
    }

    if (size < 0)
    {
      ReplyError(c, 404);
      return {};
    }

    transfer->remaining = static_cast<std::uint64_t>(size);
    transfer->lastProgress = mg_millis();

    mg_printf(c, "%s", "HTTP/1.1 200 OK\r\n");
    mg_printf(c, "%s", "Content-Type: application/octet-stream\r\n");
    mg_printf(c, "Content-Length: %llu\r\n", transfer->remaining);
    mg_printf(c, "%s", "Connection: close\r\n");
    mg_printf(c, "%s", "\r\n");

    // EventHandler sends the file itself, starting once the header is out.
    //
    c->fn_data = transfer.release();

    return {};
  }

  std::optional<std::string> Download::ServerListHandler([[maybe_unused]] mg_connection* c, [[maybe_unused]] const mg_http_message* hm)
  {
    std::vector<std::string> servers;

    const auto nodes = Node::GetNodes();
    for (const auto& node : nodes)
    {
      const auto address = node.address.getString();
      servers.emplace_back(address);
    }

    nlohmann::json jsonList = servers;
    std::string out = jsonList.dump();

    return { out };
  }

  void Download::EventHandler(mg_connection* c, const int ev, void* ev_data, void* fn_data)
  {
    if (auto* transfer = static_cast<FileTransfer*>(fn_data))
    {
      if (ev == MG_EV_CLOSE)
      {
        c->fn_data = nullptr;
        delete transfer;
      }
      else if (ev == MG_EV_WRITE)
      {
        transfer->lastProgress = mg_millis();
        SendNextChunk(c, transfer);
      }
      else if (ev == MG_EV_POLL)
      {
        if (mg_millis() - transfer->lastProgress > FILE_TRANSFER_TIMEOUT)
        {
          c->is_closing = TRUE;
          return;
        }

        SendNextChunk(c, transfer);
      }

      return;
    }

    using callback = std::function<std::optional<std::string>(mg_connection*, const mg_http_message*)>;

    static const auto handlers = []() -> std::unordered_map<std::string, callback>
    {
      std::unordered_map<std::string, callback> f;

      f["/file"] = FileHandler;
      f["/info"] = InfoHandler;
      f["/list"] = ListHandler;
      f["/map"] = MapHandler;
      f["/serverlist"] = ServerListHandler;

      return f;
    }();

    // A request without a length is only delivered once its connection closes.
    // There is nobody left to reply to, and a transfer started now would
    // never be freed.
    //
    if (ev != MG_EV_HTTP_MSG || c->is_closing)
    {
      return;
    }

    auto* hm = static_cast<mg_http_message*>(ev_data);
    const std::string url(hm->uri.ptr, hm->uri.len);

    auto handled = false;
    for (auto i = handlers.begin(); i != handlers.end();)
    {
      if (url.starts_with(i->first))
      {
        if (const auto reply = i->second(c, hm))
        {
          Reply(c, "application/json", reply.value());
        }

        handled = true;
        break;
      }

      ++i;
    }

    if (!handled)
    {
      mg_http_serve_opts opts{};
      opts.root_dir = BASEGAME "/html"; // Serve local dir
      mg_http_serve_dir(c, hm, &opts);
    }

    // The response isn't complete yet. Leave is_resp set so that mongoose
    // doesn't handle another request on this connection in the meantime.
    //
    if (c->fn_data)
    {
      return;
    }

    c->is_resp = FALSE; // This is important, the lack of this line of code will make the server die (in-game)
    c->is_draining = TRUE;
  }

#pragma endregion

  Download::Download()
  {
    AssertSize(Game::va_info_t, 0x804);
    AssertSize(jmp_buf, 0x100);
    AssertSize(Game::TraceThreadInfo, 0x10);

    if (Dedicated::IsEnabled())
    {
      if (!Flags::HasFlag("disable-mongoose"))
      {
#ifdef _DEBUG
        mg_log_set(MG_LL_INFO);
#else
        mg_log_set(MG_LL_ERROR);
#endif

#ifdef MG_OVERRIDE_LOG_FN
        mg_log_set_fn(LogFn, nullptr);
#endif

        mg_mgr_init(&Mgr);

        Events::OnNetworkInit([]() -> void
        {
          const auto* nc = mg_http_listen(&Mgr, Utils::String::VA(":%hu", Network::GetPort()), &EventHandler, nullptr);
          if (!nc)
          {
            Logger::PrintError(Game::CON_CHANNEL_ERROR, "Failed to bind TCP socket, mod download won't work!\n");
            Terminate = true;
          }
        });

        ServerRunning = true;
        Terminate = false;
        ServerThread = Utils::Thread::CreateNamedThread("Mongoose", []() -> void
        {
          Com_InitThreadData();

          while (!Terminate)
          {
            mg_mgr_poll(&Mgr, 1000);
          }
        });
      }
    }
    else
    {
      Events::OnDvarInit([]() -> void
      {
        UIDlTimeLeft = Dvar::Register<const char*>("ui_dl_timeLeft", "", Game::DVAR_NONE, "");
        UIDlProgress = Dvar::Register<const char*>("ui_dl_progress", "", Game::DVAR_NONE, "");
        UIDlTransRate = Dvar::Register<const char*>("ui_dl_transRate", "", Game::DVAR_NONE, "");
      });

      UIScript::Add("mod_download_cancel", []([[maybe_unused]] const UIScript::Token& token, [[maybe_unused]] const Game::uiInfo_s* info)
      {
        CLDownload.clear();
      });
    }

    Events::OnDvarInit([]
    {
      SV_wwwDownload = Dvar::Register<bool>("sv_wwwDownload", false, Game::DVAR_NONE, "Set to true to enable downloading maps/mods from an external server.");
      SV_wwwBaseUrl = Dvar::Register<const char*>("sv_wwwBaseUrl", "", Game::DVAR_NONE, "Set to the base url for the external map download.");
    });
  }

  bool Download::ClientDownload::File::allowed() const
  {
    if (Utils::String::Contains(name, "..") || Utils::String::Contains(name, ":"))
    {
      return false;
    }

    if (Utils::String::Contains(name, "\\") || Utils::String::Contains(name, "/"))
    {
      return false;
    }

    if (isMap)
    {
      if (name.ends_with(".arena"))
      {
        return true;
      }

      if (name.ends_with(".iwd"))
      {
        return true;
      }

      if (name.ends_with(".ff"))
      {
        return true;
      }
    }
    else
    {
      // Plain and simple
      if (name == "mod.ff")
      {
        return true;
      }
      if (name.ends_with(".iwd"))
      {
        return true;
      }
    }

    return false;
  }
}
