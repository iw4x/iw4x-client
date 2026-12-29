#include "Friends.hpp"

#include "Auth.hpp"
#include "Events.hpp"
#include "Party.hpp"
#include "PortMapping.hpp"
#include "TextRenderer.hpp"
#include "Toast.hpp"
#include "UIFeeder.hpp"

#include <ws2tcpip.h>

namespace Components
{
  namespace
  {
    // The protocol, which has to match tools/friends-server/protocol.go.
    //
    constexpr std::uint8_t ProtocolVersion = 1;
    constexpr auto LoginContext = "iw4x-friends-login-v1";
    constexpr auto DefaultPort = "28970";

    constexpr std::size_t MaxFriends = 100;
    constexpr std::size_t MaxName = 32;
    constexpr std::size_t MaxDetail = 64;
    constexpr std::size_t MaxLocal = 4;
    constexpr std::size_t MaxEndpoints = 8;
    constexpr std::size_t CookieSize = 32;

    constexpr std::uint8_t FlagJoinable = 1 << 0;
    constexpr std::uint8_t FlagInvited = 1 << 1; // They invited us.
    constexpr std::uint8_t FlagAsked = 1 << 2;   // We invited them.

    enum class Status : std::uint8_t
    {
      Offline,
      Menus,
      Lobby,
      Match,
      Server,
      Unknown, // Offline or they didn't add us (yet).
      Request, // They added us but we didn't add them (yet).
    };

    enum class RouteResult : std::uint8_t
    {
      Punch,
      Direct,
      Refused,
    };

    // The interval between two updates, which also keep our router from
    // forgetting about the server. We update more often while the player
    // looks at the list.
    //
    constexpr auto UpdateInterval = 15'000;
    constexpr auto UpdateIntervalOpen = 3'000;

    constexpr auto LoginInterval = 5'000;
    constexpr auto ServerTimeout = 50'000;

    constexpr auto JoinInterval = 400;
    constexpr auto JoinTimeout = 10'000;

    constexpr auto InviteInterval = 1'000;
    constexpr auto InviteTimeout = 5'000;

    // How long the player has to confirm that they want to remove a friend.
    //
    constexpr auto RemoveTimeout = 5'000;

    // How long we answer to a friend the server announced.
    //
    constexpr auto KnockTimeout = 20'000;

    constexpr auto FriendsFile = "players/friends.json";

    // popup_friends and its list.
    //
    constexpr auto Menu = "popup_friends";
    constexpr auto PrivateLobbyMenu = "menu_xboxlive_privatelobby";
    constexpr auto Feeder = 61.0f;

    // The key that opens it, and the menus it does so in (the last two are what
    // escape opens in a match). None of them have a field to type in.
    // Note that popup_friends closes itself on the same key.
    //
    constexpr auto MenuKey = 'f';
    constexpr const char* MenuKeyMenus[] = { "main_text", PrivateLobbyMenu, "menu_xboxlive_lobby", "class", "team_marinesopfor" };

    class Reader
    {
    public:
      explicit Reader(std::string_view data) : data_(data) {}

      [[nodiscard]] bool ok() const { return this->ok_; }

      std::string_view take(const std::size_t size)
      {
        if (!this->ok_ || this->data_.size() < size)
        {
          this->ok_ = false;
          return {};
        }

        const auto result = this->data_.substr(0, size);
        this->data_.remove_prefix(size);
        return result;
      }

      // Both the game and the protocol are little-endian.
      //
      template <typename T> T number()
      {
        T value{};
        if (const auto bytes = this->take(sizeof(T)); this->ok_) std::memcpy(&value, bytes.data(), sizeof(T));
        return value;
      }

      std::string string()
      {
        return std::string(this->take(this->number<std::uint8_t>()));
      }

      Network::Address endpoint()
      {
        const auto ip = this->number<std::uint32_t>();
        const auto port = this->number<std::uint16_t>();

        Network::Address address;
        address.setType(Game::NA_IP);
        address.setIP(ip);
        address.setPort(port);
        return address;
      }

      std::vector<Network::Address> endpoints()
      {
        std::vector<Network::Address> result;
        for (auto count = this->number<std::uint8_t>(); count && this->ok_; --count) result.push_back(this->endpoint());
        return result;
      }

    private:
      std::string_view data_;
      bool ok_ = true;
    };

    class Writer
    {
    public:
      template <typename T> void number(const T value)
      {
        this->data_.append(reinterpret_cast<const char*>(&value), sizeof(T));
      }

      void raw(const std::string_view value) { this->data_.append(value); }

      void string(const std::string_view value)
      {
        const auto size = std::min<std::size_t>(value.size(), 0xFF);
        this->number(static_cast<std::uint8_t>(size));
        this->raw(value.substr(0, size));
      }

      void endpoint(const std::uint32_t ip, const std::uint16_t port)
      {
        this->number(ip);
        this->number(port);
      }

      [[nodiscard]] const std::string& data() const { return this->data_; }

    private:
      std::string data_;
    };

    struct Friend
    {
      std::uint64_t id = 0;

      // The name they had when we last saw them.
      //
      std::string name;

      Status status = Status::Offline;
      bool joinable = false;
      bool invited = false; // They invited us.
      bool asked = false;   // We invited them.
      std::string detail;

      // Whether they ever were online for us, in which case they did add us
      // back at some point.
      //
      bool confirmed = false;
    };

    struct Request
    {
      std::uint64_t id = 0;
      std::string name;
      int seen = 0;
    };

    // What we tell our friends about ourselves.
    //
    struct Presence
    {
      Status status = Status::Menus;
      bool joinable = false;
      std::string name;
      std::string detail;
      std::uint32_t serverIP = 0;
      std::uint16_t serverPort = 0;
      std::uint16_t mappedPort = 0;

      bool operator==(const Presence&) const = default;
    };

    struct Join
    {
      std::uint64_t id = 0;
      std::uint64_t nonce = 0;
      int start = 0;
      int lastRequest = 0;
    };

    struct Invite
    {
      std::uint64_t id = 0;
      int start = 0;
      int lastRequest = 0;
    };

    // A row of the list. The first two are always there, which is how the
    // player shares their code and adds others.
    //
    struct Row
    {
      enum class Kind
      {
        Code,
        Add,
        Request,
        Friend,
        Hint
      };

      Kind kind;
      std::uint64_t id;
      std::string columns[3];
    };

    Dvar::Var FriendsServer;
    Dvar::Var FriendsAllowJoin;

    // Everything below belongs to the main thread, which is also where the
    // game hands us the packets.
    //
    std::vector<Friend> List;
    std::vector<Request> Requests;
    std::unordered_set<std::uint64_t> Ignored;

    std::vector<Row> Rows;
    Row::Kind SelectedKind = Row::Kind::Code;
    std::uint64_t SelectedId = 0;

    // The player that a second press of the delete key removes.
    //
    std::uint64_t RemovingId = 0;
    int RemovingSince = 0;

    std::string ServerName;
    Network::Address Server;
    bool Resolving = false;

    // Our session with the server, or 0 if we aren't logged in.
    //
    std::uint64_t Token = 0;
    int LastLogin = 0;
    int LastUpdate = 0;
    int LastHeard = 0;
    bool Dirty = false;
    Presence Published;

    // Whether we got the status of our friends since we logged in, so that we
    // don't announce everyone who already was online.
    //
    bool Synchronized = false;

    std::optional<Join> Joining;
    std::optional<Invite> Inviting;
    std::unordered_map<std::uint64_t, int> Knocks;

    // Return true if the interval has passed since the time, or if there is
    // no such time (0).
    //
    bool Elapsed(const int since, const int interval)
    {
      return !since || Game::Sys_Milliseconds() - since >= interval;
    }

    std::uint64_t OwnId()
    {
      return Steam::SteamUser()->GetSteamID().bits;
    }

    std::string FormatCode(const std::uint64_t id)
    {
      return std::format("{:04X}-{:04X}-{:04X}-{:04X}", id >> 48, (id >> 32) & 0xFFFF, (id >> 16) & 0xFFFF, id & 0xFFFF);
    }

    // Parse a friend code, ignoring its case, dashes, and any space around
    // or inside of it.
    //
    std::optional<std::uint64_t> ParseCode(const std::string_view text)
    {
      std::string digits;
      for (const auto c : text)
      {
        if (c == '-' || std::isspace(static_cast<unsigned char>(c))) continue;
        if (!std::isxdigit(static_cast<unsigned char>(c)) || digits.size() == 16) return {};
        digits += c;
      }

      if (digits.size() != 16) return {};

      const auto id = std::strtoull(digits.data(), nullptr, 16);
      if (!id) return {};
      return id;
    }

    // Return the text from another player without anything that the game
    // would draw as other than text.
    //
    std::string Clean(const std::string& text)
    {
      auto result = TextRenderer::StripAllTextIcons(TextRenderer::StripColors(text));
      std::erase_if(result, [](const char c) { return static_cast<unsigned char>(c) < 0x20 || c == 0x7F; });
      return result;
    }

    std::string DisplayName(const std::string& name, const std::uint64_t id)
    {
      return name.empty() ? FormatCode(id) : name;
    }

    Friend* Find(const std::uint64_t id)
    {
      const auto i = std::ranges::find(List, id, &Friend::id);
      return i != List.end() ? &*i : nullptr;
    }

    bool IsMenuOpen(const char* name)
    {
      auto* menu = Game::Menus_FindByName(Game::uiContext, name);
      return menu && Game::Menus_MenuIsInStack(Game::uiContext, menu);
    }

    bool InPrivateLobby()
    {
      return !Game::CL_IsCgameInitialized() && IsMenuOpen(PrivateLobbyMenu);
    }

    // Return true if the friends list is for inviting others rather than for
    // joining them. That is, in the lobby of a private match, be it ours or a
    // friend's, and in a match that we host.
    //
    bool IsInviting()
    {
      return Game::CL_IsCgameInitialized() ? Game::cgsArray[0].localServer : InPrivateLobby();
    }

    void Notify(const std::string& title, const std::string& text)
    {
      Toast::Show("cardicon_headshot", title, text, 3000);
    }

    std::optional<std::string> ReadClipboard()
    {
      if (!OpenClipboard(nullptr)) return {};

      std::optional<std::string> result;
      if (const auto handle = GetClipboardData(CF_TEXT))
      {
        if (const auto* text = static_cast<const char*>(GlobalLock(handle)))
        {
          result = std::string(text, strnlen(text, std::min<std::size_t>(GlobalSize(handle), 256)));
          GlobalUnlock(handle);
        }
      }

      CloseClipboard();
      return result;
    }

    bool WriteClipboard(const std::string& text)
    {
      const auto handle = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1);
      if (!handle) return false;

      if (auto* data = GlobalLock(handle))
      {
        std::memcpy(data, text.data(), text.size() + 1);
        GlobalUnlock(handle);

        if (OpenClipboard(nullptr))
        {
          EmptyClipboard();
          const auto done = SetClipboardData(CF_TEXT, handle) != nullptr;
          CloseClipboard();

          // The clipboard owns the memory now.
          //
          if (done) return true;
        }
      }

      GlobalFree(handle);
      return false;
    }

    void Load()
    {
      std::string data;
      if (!Utils::IO::ReadFile(FriendsFile, &data) || data.empty()) return;

      try
      {
        const auto json = nlohmann::json::parse(data);

        for (const auto& entry : json.value("friends", nlohmann::json::array()))
        {
          const auto id = ParseCode(entry.value("code", std::string{}));
          if (!id || Find(*id) || List.size() == MaxFriends) continue;

          Friend f;
          f.id = *id;
          f.name = Clean(entry.value("name", std::string{}));
          f.confirmed = entry.value("confirmed", false);
          List.push_back(std::move(f));
        }

        for (const auto& entry : json.value("ignored", nlohmann::json::array()))
        {
          if (const auto id = ParseCode(entry.get<std::string>())) Ignored.insert(*id);
        }
      }
      catch (const std::exception& ex)
      {
        Logger::PrintError(Game::CON_CHANNEL_ERROR, "Unable to read {}: {}\n", FriendsFile, ex.what());

        // Keep the file since we would otherwise overwrite it with an empty
        // list.
        //
        Utils::IO::WriteFile(std::format("{}.bak", FriendsFile), data);
      }
    }

    void Store()
    {
      nlohmann::json json;
      json["friends"] = nlohmann::json::array();
      json["ignored"] = nlohmann::json::array();

      for (const auto& f : List)
      {
        json["friends"].push_back({ { "code", FormatCode(f.id) }, { "name", f.name }, { "confirmed", f.confirmed } });
      }

      for (const auto id : Ignored)
      {
        json["ignored"].push_back(FormatCode(id));
      }

      // Names are in the code page of the game, not necessarily UTF-8.
      //
      Utils::IO::WriteFile(FriendsFile, json.dump(2, ' ', false, nlohmann::json::error_handler_t::replace));
    }

    const char* Describe(const Status status)
    {
      switch (status)
      {
      case Status::Menus:
        return "In the menus";
      case Status::Lobby:
        return "In a lobby";
      case Status::Match:
        return "Private match";
      case Status::Server:
        return "Playing";
      default:
        return "Offline";
      }
    }

    bool IsOnline(const Friend& f)
    {
      return f.status >= Status::Menus && f.status <= Status::Server;
    }

    std::string Describe(const Friend& f)
    {
      if (f.status == Status::Unknown && !f.confirmed) return "Offline or hasn't added you yet";

      std::string text = Describe(f.status);
      if (!f.detail.empty() && f.status != Status::Menus) text += std::format(": {}", f.detail);

      return f.joinable ? std::format("^2{}", text) : text;
    }

    // The same for the list, where a double-click may do more than join.
    //
    std::string DescribeRow(const Friend& f)
    {
      if (f.id == RemovingId) return "^1Press Delete again to remove";
      if (f.invited) return "^2Invited you. Double-click to join";

      if (IsOnline(f) && IsInviting())
      {
        return std::format("{}  {}", Describe(f.status), f.asked ? "^2Invited" : "^3Double-click to invite");
      }

      return Describe(f);
    }

    std::string ConnectionText()
    {
      if (Token) return {};
      return ServerName.empty() ? " (no friends server set)" : " (connecting...)";
    }

    void BuildRows()
    {
      Rows.clear();
      Rows.push_back({ Row::Kind::Code, 0, { "", std::format("Your friend code{}", ConnectionText()), std::format("{}  ^3Double-click to copy", FormatCode(OwnId())) } });
      Rows.push_back({ Row::Kind::Add, 0, { "^3+", "Add a friend", "Copy their code, then double-click here" } });

      for (const auto& r : Requests)
      {
        Rows.push_back({ Row::Kind::Request, r.id, { "^3!", DisplayName(r.name, r.id), r.id == RemovingId ? "^1Press Delete again to decline" : "^3Added you. Double-click to add them back" } });
      }

      auto order = List;
      std::ranges::stable_sort(order, [](const Friend& a, const Friend& b)
      {
        if (a.invited != b.invited) return a.invited;
        if (a.joinable != b.joinable) return a.joinable;
        if (IsOnline(a) != IsOnline(b)) return IsOnline(a);
        return _stricmp(a.name.data(), b.name.data()) < 0;
      });

      for (const auto& f : order)
      {
        Rows.push_back({ Row::Kind::Friend, f.id, { IsOnline(f) ? "^2*" : "", DisplayName(f.name, f.id), DescribeRow(f) } });
      }

      if (!List.empty() || !Requests.empty())
      {
        Rows.push_back({ Row::Kind::Hint, 0, { "", "", "Delete removes the selected player" } });
      }
    }

    void Add(const std::uint64_t id, const std::string& name = {})
    {
      if (id == OwnId())
      {
        Notify("^1Friends", "That is your own friend code.");
        return;
      }

      if (Find(id))
      {
        Notify("Friends", "They are already on your list.");
        return;
      }

      if (List.size() >= MaxFriends)
      {
        Notify("^1Friends", "Your friends list is full.");
        return;
      }

      Friend f;
      f.id = id;
      f.name = name;
      f.status = Status::Unknown;
      List.push_back(std::move(f));

      Ignored.erase(id);
      std::erase_if(Requests, [id](const Request& r) { return r.id == id; });

      Store();
      BuildRows();
      Dirty = true;

      Notify("Friends", std::format("Added {}.", DisplayName(name, id)));
    }

    // Find the friend (or the player who added us) that the text names,
    // either by their code or by their name.
    //
    std::optional<std::uint64_t> Lookup(const std::string& text)
    {
      if (const auto id = ParseCode(text)) return id;

      for (const auto& f : List)
      {
        if (!_stricmp(f.name.data(), text.data())) return f.id;
      }

      for (const auto& r : Requests)
      {
        if (!_stricmp(r.name.data(), text.data())) return r.id;
      }

      return {};
    }

    // Take the player off the list or, if they aren't on it, stop showing
    // that they added us.
    //
    void Remove(const std::uint64_t id)
    {
      if (!std::erase_if(List, [id](const Friend& f) { return f.id == id; })) Ignored.insert(id);
      std::erase_if(Requests, [id](const Request& r) { return r.id == id; });

      Store();
      BuildRows();
      Dirty = true;
    }

    void FailJoin(const std::string& message)
    {
      Joining.reset();

      // Don't put an error over the match that we are still in.
      //
      if (Game::CL_IsCgameInitialized()) Notify("^1Friends", message);
      else Party::ConnectError(message);
    }

    void StartJoin(const std::uint64_t id)
    {
      const auto* f = Find(id);
      if (!f) return;

      // What we know about them can be a few seconds old, so if they are
      // online, then leave it to the server to say whether we can join.
      //
      if (!IsOnline(*f))
      {
        Notify("Friends", std::format("{} can't be joined right now.", DisplayName(f->name, id)));
        return;
      }

      Join join;
      join.id = id;
      join.nonce = Utils::Cryptography::Rand::GenerateLong();
      join.start = Game::Sys_Milliseconds();
      Joining = join;

      if (Game::CL_IsCgameInitialized()) Notify("Friends", std::format("Joining {}...", DisplayName(f->name, id)));
      else Command::Execute("openmenu popup_reconnectingtoparty");
    }

    bool HasRoom()
    {
      const auto capacity = *Game::party_maxplayers ? (*Game::party_maxplayers)->current.integer : 18;
      return Game::PartyHost_CountMembers(Game::g_lobbyData) < capacity;
    }

    void StartInvite(const std::uint64_t id)
    {
      const auto* f = Find(id);
      if (!f) return;

      const auto name = DisplayName(f->name, id);

      if (!IsInviting() || !Dvar::Var("party_host").get<bool>()) Notify("Friends", "Only the host of a private match can invite friends.");
      else if (!FriendsAllowJoin.get<bool>()) Notify("Friends", "Set friends_allowJoin to 1 to let friends join you.");
      else if (!HasRoom()) Notify("Friends", "Your lobby is full.");
      else if (!IsOnline(*f)) Notify("Friends", std::format("{} is offline.", name));
      else if (f->asked) Notify("Friends", std::format("You already invited {}.", name));
      else Inviting = Invite{ id, Game::Sys_Milliseconds() };
    }

    // Connect to where we found the friend. If we are in a game, then leave
    // it first, the same as the connect command does.
    //
    void FinishJoin(const Network::Address& target, const bool server)
    {
      Joining.reset();

      const auto connect = [target, server]
      {
        if (server) Party::Connect(target);
        else Party::ConnectPrivately(target);
      };

      if (!Game::CL_IsCgameInitialized())
      {
        connect();
        return;
      }

      Command::Execute("disconnect", false);

      Scheduler::Schedule([connect, start = Game::Sys_Milliseconds()]
      {
        if (Game::CL_IsCgameInitialized()) return Game::Sys_Milliseconds() - start > JoinTimeout;

        connect();
        return true;
      }, Scheduler::Pipeline::MAIN, 100ms);
    }

    // Return the display name of the mode and the map.
    //
    std::string Activity(const char* gametype, std::string map)
    {
      if (const auto i = map.find_last_of("/\\"); i != std::string::npos) map = map.substr(i + 1);
      if (const auto i = map.find('.'); i != std::string::npos) map = map.substr(0, i);

      const auto* mode = Game::UI_GetGameTypeDisplayName(gametype);
      const auto* name = Game::UI_GetMapDisplayName(map.data());

      return Clean(std::format("{} on {}", mode ? mode : gametype, name ? name : map.data())).substr(0, MaxDetail);
    }

    Presence Observe()
    {
      Presence p;
      p.name = Clean(Dvar::Name.get<std::string>()).substr(0, MaxName);
      p.mappedPort = PortMapping::GetExternalPort();

      const auto allow = FriendsAllowJoin.get<bool>();

      if (Game::CL_IsCgameInitialized())
      {
        const auto& cgs = Game::cgsArray[0];
        p.detail = Activity(cgs.gametype, cgs.mapname);

        if (cgs.localServer)
        {
          p.status = Status::Match;
          p.joinable = allow && Dvar::Var("party_host").get<bool>() && HasRoom();
          return p;
        }

        // Friends can only follow us to a dedicated server. If we are in
        // someone's private match, then only the host can let them in.
        //
        const auto target = Party::Target();
        if (Party::IsTargetPrivate())
        {
          p.status = Status::Match;
          return p;
        }

        p.status = Status::Server;
        if (target.getType() == Game::NA_IP && !target.isLocal())
        {
          p.joinable = allow;
          p.serverIP = target.getIP().full;
          p.serverPort = target.getPort();
        }
      }
      else if (InPrivateLobby())
      {
        p.status = Status::Lobby;
        p.detail = Activity((*Game::ui_gametype)->current.string, (*Game::ui_mapname)->current.string);
        p.joinable = allow && Dvar::Var("party_host").get<bool>() && HasRoom();
      }
      else if (IsMenuOpen("menu_xboxlive_lobby"))
      {
        // Someone else's lobby, which is theirs to let friends into.
        //
        p.status = Status::Lobby;
      }

      return p;
    }

    void SendUpdate(const Presence& p)
    {
      Writer w;
      w.number(Token);
      w.number(p.status);
      w.number(static_cast<std::uint8_t>(p.joinable ? FlagJoinable : 0));
      w.string(p.name);
      w.string(p.detail);
      w.endpoint(p.serverIP, p.serverPort);
      w.number(p.mappedPort);

      const auto locals = std::clamp<std::size_t>(*Game::numIP, 0, MaxLocal);
      w.number(static_cast<std::uint8_t>(locals));
      for (std::size_t i = 0; i < locals; ++i) w.endpoint(Game::localIP[i].full, Network::GetPort());

      w.number(static_cast<std::uint8_t>(List.size()));
      for (const auto& f : List) w.number(f.id);

      Network::SendCommand(Server, "frUpdate", w.data());

      Published = p;
      LastUpdate = Game::Sys_Milliseconds();
      Dirty = false;
    }

    void SendHello()
    {
      Writer w;
      w.number(ProtocolVersion);
      w.string(Auth::GetPublicKey());
      Network::SendCommand(Server, "frHello", w.data());

      LastLogin = Game::Sys_Milliseconds();
    }

    void SendJoin()
    {
      Writer w;
      w.number(Token);
      w.number(Joining->id);
      w.number(Joining->nonce);
      Network::SendCommand(Server, "frJoin", w.data());

      Joining->lastRequest = Game::Sys_Milliseconds();
    }

    void SendInvite()
    {
      Writer w;
      w.number(Token);
      w.number(Inviting->id);
      Network::SendCommand(Server, "frInvite", w.data());

      Inviting->lastRequest = Game::Sys_Milliseconds();
    }

    void SendNonce(const Network::Address& address, const char* command, const std::uint64_t nonce)
    {
      Writer w;
      w.number(nonce);
      Network::SendCommand(address, command, w.data());
    }

    void LogOut()
    {
      Token = 0;
      Synchronized = false;
      Requests.clear();

      for (auto& f : List)
      {
        f.status = Status::Unknown;
        f.joinable = false;
        f.invited = false;
        f.asked = false;
        f.detail.clear();
      }

      BuildRows();
    }

    // Look up the server's address. This can block for seconds, so we do it
    // off the main thread.
    //
    void Resolve()
    {
      Resolving = true;

      Scheduler::Once([name = ServerName]
      {
        auto host = name;
        std::string port = DefaultPort;
        if (const auto i = name.rfind(':'); i != std::string::npos)
        {
          host = name.substr(0, i);
          port = name.substr(i + 1);
        }

        addrinfo hints{};
        hints.ai_family = AF_INET;
        hints.ai_socktype = SOCK_DGRAM;

        Network::Address address;
        addrinfo* result = nullptr;
        if (getaddrinfo(host.data(), port.data(), &hints, &result) == 0 && result)
        {
          const auto* found = reinterpret_cast<const sockaddr_in*>(result->ai_addr);
          address.setType(Game::NA_IP);
          address.setIP(found->sin_addr.s_addr);
          address.setPort(ntohs(found->sin_port));
          freeaddrinfo(result);
        }

        Scheduler::Once([name, address]
        {
          Resolving = false;
          LastLogin = Game::Sys_Milliseconds();

          // The player may have changed the server in the meantime.
          //
          if (name != ServerName) return;

          Server = address;
          if (Server.isValid()) SendHello();
          else Logger::Print("Friends: Unable to find the friends server '{}'\n", name);
        }, Scheduler::Pipeline::MAIN);
      }, Scheduler::Pipeline::ASYNC);
    }

    void Frame()
    {
      if (const auto name = FriendsServer.get<std::string>(); name != ServerName)
      {
        ServerName = name;
        Server = {};
        LastLogin = 0;
        LogOut();
      }

      std::erase_if(Knocks, [](const auto& knock) { return Elapsed(knock.second, KnockTimeout); });

      if (Joining)
      {
        if (Elapsed(Joining->start, JoinTimeout))
        {
          const auto* f = Find(Joining->id);
          FailJoin(std::format("Unable to reach {}. Their router or yours may not allow it.", f ? DisplayName(f->name, f->id) : "your friend"));
        }
        else if (Token && Elapsed(Joining->lastRequest, JoinInterval))
        {
          SendJoin();
        }
      }

      if (Inviting && Elapsed(Inviting->start, InviteTimeout))
      {
        const auto* f = Find(Inviting->id);
        Notify("^1Friends", std::format("Unable to invite {}.", f ? DisplayName(f->name, f->id) : "your friend"));
        Inviting.reset();
      }

      if (RemovingId && Elapsed(RemovingSince, RemoveTimeout))
      {
        RemovingId = 0;
        BuildRows();
      }

      if (ServerName.empty() || Resolving) return;

      if (Token && Elapsed(LastHeard, ServerTimeout)) LogOut();

      if (!Token)
      {
        // Look the server up again each time, in case it moved.
        //
        if (Elapsed(LastLogin, LoginInterval)) Resolve();
        return;
      }

      const auto presence = Observe();

      if (presence.joinable && presence.status != Status::Server) PortMapping::Request();

      const auto interval = IsMenuOpen(Menu) ? UpdateIntervalOpen : UpdateInterval;
      if (Elapsed(LastUpdate, interval) || ((Dirty || presence != Published) && Elapsed(LastUpdate, 1'000)))
      {
        SendUpdate(presence);
      }

      // Note that the server only takes the invite once it knows that we can
      // be joined, so this goes after the update.
      //
      if (Inviting && Published.joinable && Elapsed(Inviting->lastRequest, InviteInterval)) SendInvite();
    }

    // Handle a packet that only the server may send. The handler gets what
    // follows our token, if the packet has one.
    //
    void OnServerPacket(const char* command, const bool token, const std::function<void(Reader&)>& handler)
    {
      Network::OnClientPacket(command, [token, handler](const Network::Address& address, const std::string& data)
      {
        if (!Server.isValid() || address != Server) return;

        Reader r(data);
        if (token && (!Token || r.number<std::uint64_t>() != Token || !r.ok())) return;

        LastHeard = Game::Sys_Milliseconds();
        handler(r);
      });
    }

    void HandleChallenge(Reader& r)
    {
      const auto cookie = std::string(r.take(CookieSize));
      if (!r.ok() || Token) return;

      const auto key = Auth::GetPublicKey();
      const auto hash = Utils::Cryptography::SHA512::Compute(LoginContext + cookie + key);

      Writer w;
      w.number(ProtocolVersion);
      w.string(key);
      w.raw(cookie);
      w.string(Auth::Sign(hash));
      Network::SendCommand(Server, "frLogin", w.data());
    }

    void HandleWelcome(Reader& r)
    {
      const auto token = r.number<std::uint64_t>();
      if (!r.ok() || Token) return;

      Token = token;
      Dirty = true;
      LastUpdate = 0;

      Logger::Print("Friends: Connected to the friends server\n");
      BuildRows();
    }

    void HandleState(Reader& r)
    {
      auto renamed = false;

      for (auto count = r.number<std::uint8_t>(); count; --count)
      {
        const auto id = r.number<std::uint64_t>();
        const auto status = r.number<Status>();
        const auto flags = r.number<std::uint8_t>();
        const auto name = Clean(r.string());
        const auto detail = Clean(r.string());
        if (!r.ok()) break;

        if (status == Status::Request)
        {
          if (Find(id) || Ignored.contains(id)) continue;

          const auto i = std::ranges::find(Requests, id, &Request::id);
          if (i != Requests.end())
          {
            i->name = name;
            i->seen = Game::Sys_Milliseconds();
            continue;
          }

          Requests.push_back({ id, name, Game::Sys_Milliseconds() });
          if (!Game::CL_IsCgameInitialized()) Notify("Friend request", std::format("{} added you as a friend.", DisplayName(name, id)));
          continue;
        }

        auto* f = Find(id);
        if (!f) continue;

        const auto wasOnline = IsOnline(*f);
        const auto wasInvited = f->invited;

        f->status = status;
        f->joinable = IsOnline(*f) && (flags & FlagJoinable);
        f->invited = f->joinable && (flags & FlagInvited);
        f->asked = IsOnline(*f) && (flags & FlagAsked);
        f->detail = detail;

        if (f->asked && Inviting && Inviting->id == id)
        {
          Inviting.reset();
          Notify("Friends", std::format("Invited {}.", DisplayName(f->name, id)));
        }

        if (IsOnline(*f))
        {
          if ((!name.empty() && f->name != name) || !f->confirmed) renamed = true;
          if (!name.empty()) f->name = name;
          f->confirmed = true;

          // Unlike the rest, this is worth interrupting a match for.
          //
          if (f->invited && !wasInvited)
          {
            Notify("Invite", std::format("{} invited you to their match.{}", DisplayName(f->name, id), Game::CL_IsCgameInitialized() ? " Press Escape, then F to join." : " Press F to join."));
          }
          else if (!wasOnline && Synchronized && !Game::CL_IsCgameInitialized())
          {
            Notify("Friends", std::format("{} is online.", DisplayName(f->name, id)));
          }
        }
      }

      // The server leaves out requests that are no longer there, and it may
      // take more than one packet to list them all.
      //
      std::erase_if(Requests, [](const Request& request) { return Elapsed(request.seen, 2 * UpdateInterval + 5'000); });

      if (renamed) Store();
      Synchronized = true;
      BuildRows();
    }

    // The server introduces us to the friend we want to join.
    //
    void HandleRoute(Reader& r)
    {
      const auto nonce = r.number<std::uint64_t>();
      const auto result = r.number<RouteResult>();
      const auto endpoints = r.endpoints();
      if (!r.ok() || !Joining || Joining->nonce != nonce) return;

      switch (result)
      {
      case RouteResult::Punch:
        for (const auto& e : endpoints | std::views::take(MaxEndpoints)) SendNonce(e, "frPunch", nonce);
        break;
      case RouteResult::Direct:
        if (!endpoints.empty() && !endpoints.front().isLocal()) FinishJoin(endpoints.front(), true);
        break;
      default:
        FailJoin("Your friend can't be joined right now.");
        break;
      }
    }

    // A friend wants to join us. The server only announces those who are on
    // our list, but we check that ourselves, too, before we send anything to
    // an address that it gives us.
    //
    void HandleKnock(Reader& r)
    {
      const auto nonce = r.number<std::uint64_t>();
      const auto id = r.number<std::uint64_t>();
      const auto endpoints = r.endpoints();
      if (!r.ok() || !Find(id) || !Published.joinable || !FriendsAllowJoin.get<bool>()) return;

      Knocks[nonce] = Game::Sys_Milliseconds();
      for (const auto& e : endpoints | std::views::take(MaxEndpoints)) SendNonce(e, "frPunch", nonce);
    }

    void OnPeerPacket(const char* command, const std::function<void(const Network::Address&, std::uint64_t)>& handler)
    {
      Network::OnClientPacket(command, [handler](const Network::Address& address, const std::string& data)
      {
        Reader r(data);
        const auto nonce = r.number<std::uint64_t>();
        if (r.ok()) handler(address, nonce);
      });
    }

    const char* GetText(const unsigned int index, const int column)
    {
      if (index >= Rows.size() || column < 0 || column > 2) return "";
      return Rows[index].columns[column].data();
    }

    // Remember what the row stands for rather than its index, since the rows
    // can move while the player double-clicks one of them.
    //
    void Select(const unsigned int index)
    {
      if (index >= Rows.size()) return;

      SelectedKind = Rows[index].kind;
      SelectedId = Rows[index].id;
    }

    void Activate()
    {
      switch (SelectedKind)
      {
      case Row::Kind::Code:
        if (WriteClipboard(FormatCode(OwnId()))) Notify("Friends", "Copied your friend code.");
        break;
      case Row::Kind::Add:
        if (const auto text = ReadClipboard(); const auto id = text ? ParseCode(*text) : std::nullopt) Add(*id);
        else Notify("^1Friends", "Copy your friend's code first, then try again.");
        break;
      case Row::Kind::Request:
        if (const auto i = std::ranges::find(Requests, SelectedId, &Request::id); i != Requests.end())
        {
          // Note that adding them takes the request away.
          //
          const auto request = *i;
          Add(request.id, request.name);
        }
        break;
      case Row::Kind::Friend:
        if (const auto* f = Find(SelectedId); f && !f->invited && IsInviting()) StartInvite(SelectedId);
        else StartJoin(SelectedId);
        break;
      case Row::Kind::Hint:
        break;
      }
    }

    // Remove the selected friend, or decline the selected request, if the
    // player asks for it twice.
    //
    void RemoveSelected()
    {
      if (SelectedKind != Row::Kind::Friend && SelectedKind != Row::Kind::Request) return;

      if (RemovingId == SelectedId)
      {
        RemovingId = 0;
        Remove(SelectedId);
        return;
      }

      RemovingId = SelectedId;
      RemovingSince = Game::Sys_Milliseconds();
      BuildRows();
    }

    bool (*UI_KeyEvent_Original)(int localClientNum, int key, int down);

    // Open the friends list with a key, since not every menu has a button for
    // it. In the list, let enter do what a double-click does, and delete
    // remove the selected player.
    //
    bool UI_KeyEvent_Hk(const int localClientNum, const int key, const int down)
    {
      const auto* menu = down ? Game::Menu_GetFocused(Game::uiContext) : nullptr;

      if (menu && menu->window.name)
      {
        const auto isFocused = [menu](const char* name) { return !_stricmp(menu->window.name, name); };

        if (key == MenuKey && std::ranges::any_of(MenuKeyMenus, isFocused))
        {
          Game::Menus_OpenByName(Game::uiContext, Menu);
          return true;
        }

        if ((key == Game::K_ENTER || key == Game::K_DEL) && isFocused(Menu))
        {
          // Leave the close button to the menu.
          //
          const auto i = menu->cursorItem[0];
          const auto* item = i >= 0 && i < menu->itemCount ? menu->items[i] : nullptr;

          if (item && item->special == Feeder)
          {
            // Go by the row that is highlighted, which may not be the one that
            // was last clicked.
            //
            Select(item->cursorPos[0]);

            if (key == Game::K_ENTER) Activate();
            else RemoveSelected();
            return true;
          }
        }
      }

      return UI_KeyEvent_Original(localClientNum, key, down);
    }

    void AddCommands()
    {
      Command::Add("friends_add", [](const Command::Params* params)
      {
        // Someone who added us can also go by their name.
        //
        const auto id = params->size() < 2 ? std::nullopt : Lookup(params->join(1));
        if (!id)
        {
          Logger::Print("USAGE: friends_add <friend code>\n");
          return;
        }

        const auto i = std::ranges::find(Requests, *id, &Request::id);
        Add(*id, i != Requests.end() ? std::string(i->name) : std::string());
      });

      const auto named = [](const char* name, void (*action)(std::uint64_t))
      {
        Command::Add(name, [name, action](const Command::Params* params)
        {
          const auto id = params->size() < 2 ? std::nullopt : Lookup(params->join(1));
          if (id) action(*id);
          else Logger::Print("USAGE: {} <name or friend code>\n", name);
        });
      };

      named("friends_remove", Remove);
      named("friends_join", StartJoin);
      named("friends_invite", StartInvite);

      // This is what the invite button of the private match lobby runs. The
      // game would open the friends list of Steam, which we don't have.
      //
      Command::Add("xshowfriendslist", []
      {
        Command::Execute(std::format("openmenu {}", Menu));
      });

      Command::Add("friends_list", []
      {
        Logger::Print("Your friend code is {}{}\n", FormatCode(OwnId()), ConnectionText());
        for (const auto& f : List) Logger::Print("{}  {}: {}\n", FormatCode(f.id), DisplayName(f.name, f.id), Describe(f));
        for (const auto& r : Requests) Logger::Print("{}  {}: Added you\n", FormatCode(r.id), DisplayName(r.name, r.id));
      });
    }
  }

  Friends::Friends()
  {
    if (Dedicated::IsEnabled()) return;

    // Only the first instance of the game has the GUID that belongs to our
    // key (see User::GetSteamID()), so others can't log in.
    //
    if (!Singleton::IsFirstInstance()) return;

    Events::OnDvarInit([]
    {
      FriendsServer = Dvar::Register<const char*>("friends_server", "", Game::DVAR_ARCHIVE, "Address of the friends server");
      FriendsAllowJoin = Dvar::Register<bool>("friends_allowJoin", true, Game::DVAR_ARCHIVE, "Let your friends join your private matches and the server you are on");
    });

    OnServerPacket("frChallenge", false, HandleChallenge);
    OnServerPacket("frWelcome", false, HandleWelcome);
    OnServerPacket("frExpired", true, [](Reader&) { LastLogin = 0; LogOut(); });
    OnServerPacket("frState", true, HandleState);
    OnServerPacket("frRoute", true, HandleRoute);
    OnServerPacket("frKnock", true, HandleKnock);

    // Answer the friend's packets once theirs get through to us. They
    // connect to wherever our answer comes from.
    //
    OnPeerPacket("frPunch", [](const Network::Address& address, const std::uint64_t nonce)
    {
      if (Knocks.contains(nonce)) SendNonce(address, "frPunchAck", nonce);
    });

    OnPeerPacket("frPunchAck", [](const Network::Address& address, const std::uint64_t nonce)
    {
      if (Joining && Joining->nonce == nonce) FinishJoin(address, false);
    });

    UIFeeder::Add(Feeder, [] { return static_cast<unsigned int>(Rows.size()); }, GetText, Select);

    UIScript::Add("LoadFriends", []([[maybe_unused]] const UIScript::Token& token, [[maybe_unused]] const Game::uiInfo_s* info)
    {
      BuildRows();
      Dirty = true;
    });

    UIScript::Add("JoinFriend", []([[maybe_unused]] const UIScript::Token& token, [[maybe_unused]] const Game::uiInfo_s* info)
    {
      Activate();
    });

    UI_KeyEvent_Original = Utils::Hook::Detour(0x14026DE90, 5, &UI_KeyEvent_Hk);

    AddCommands();

    Scheduler::OnGameInitialized([]
    {
      Load();
      BuildRows();
      Scheduler::Loop(Frame, Scheduler::Pipeline::MAIN, 100ms);
    }, Scheduler::Pipeline::MAIN);

    Scheduler::OnGameShutdown([]
    {
      if (!Token) return;

      Writer w;
      w.number(Token);
      Network::SendCommand(Server, "frBye", w.data());
    });
  }
}
