#include <proto/rcon.pb.h>

#include "RCon.hpp"
#include "Events.hpp"
#include "Party.hpp"

namespace Components
{
  // Guard against password guessing and floods.
  //
  // There are three parts to it. First, each address may send one packet per
  // rcon_timeout (see admit()). Then, since that limit alone doesn't stop
  // many addresses (spoofed ones included), all of them share a budget of
  // failed attempts (see RConExecutor()). Once the budget is spent we drop
  // requests without looking at the password, which means that a handful of
  // addresses that send wrong passwords would lock out everyone, admin tools
  // included. So, finally, the sources that we trust (see trusted()) are
  // exempt from the budget.
  //
  // Note that all of this runs on the main thread: the packet handlers from
  // the event loop and RConExecutor() from the main pipeline, which runs
  // right after it.
  //
  // Note also that we measure time with the steady clock and not with
  // Sys_Milliseconds(), which wraps around after about 24 days. A dedicated
  // server can easily run for longer than that.
  //
  namespace
  {
    using clock = std::chrono::steady_clock;

    // Per-address limit (see admit()).
    //
    constexpr std::size_t max_tracked (4096);

    std::unordered_map<std::uint32_t, clock::time_point> last_packet;
    clock::time_point last_sweep;

    // Budget of failed attempts for the sources that we don't trust (see
    // RConExecutor()).
    //
    constexpr auto failure_window (std::chrono::seconds (1));
    constexpr int max_failures (10);

    clock::time_point failure_start;
    int failure_count (0);

    // Trusted sources (see trusted()).
    //
    constexpr auto trust_period (std::chrono::minutes (10));
    constexpr std::size_t max_trusted (64);

    struct trusted_source
    {
      std::uint32_t ip;
      clock::time_point time; // When it last got the password right.
    };

    std::vector<trusted_source> trusted_sources;
    std::string trusted_password;

    // The trust we have established for a source is only valid for the
    // password with which it authenticated.
    //
    // If the password has since changed, discard the entire table. In
    // particular, the administrator may have changed the password on the
    // assumption that someone unauthorized came to know the old one. We
    // shouldn't let such a source retain its exemption from the shared
    // budget.
    //
    void
    revoke_stale_trust (const std::string& password)
    {
      if (password != trusted_password)
      {
        trusted_sources.clear ();
        trusted_password = password;
      }
    }

    // See if we have reason to trust this source. We always trust the local
    // host. For other addresses, we must have seen a successful authentication
    // with the current password recently.
    //
    // Note that an address alone is insufficient to establish the identity
    // of the sender (the source address could have been spoofed). This is
    // why we only exempt trusted addresses from the shared budget and
    // continue to enforce the per-address limit. Someone impersonating
    // a trusted source would still be limited to one password attempt per
    // rcon_timeout.
    //
    bool
    trusted (const Network::Address& a,
             const std::string& password,
             clock::time_point now)
    {
      if (a.isLoopback ())
        return true;

      revoke_stale_trust (password);

      const std::uint32_t ip (a.getIP ().full);

      auto i (std::ranges::find (trusted_sources, ip, &trusted_source::ip));
      return i != trusted_sources.end () && now - i->time < trust_period;
    }

    // Remember the address of the source that has just supplied a valid
    // password.
    //
    // Note that getting an address into this table requires knowing the
    // password in the first place. So someone sending us authentication
    // requests with bogus passwords cannot cause the table to grow.
    //
    // We still place an upper bound on how many sources we remember since
    // there is no telling how many distinct addresses legitimate requests
    // may originate from. Once we reach this limit, we make room for the
    // new source by forgetting the one whose trust was established (or
    // renewed) the longest time ago.
    //
    void
    trust (const Network::Address& a,
           const std::string& password,
           clock::time_point now)
    {
      if (a.isLoopback ())
        return;

      revoke_stale_trust (password);

      const std::uint32_t ip (a.getIP ().full);

      if (auto i (std::ranges::find (trusted_sources, ip, &trusted_source::ip));
          i != trusted_sources.end ())
        i->time = now;
      else if (trusted_sources.size () < max_trusted)
        trusted_sources.push_back (trusted_source {ip, now});
      else
        *std::ranges::min_element (trusted_sources,
                                   {},
                                   &trusted_source::time) = {ip, now};
    }

    // Return true if we can admit a packet from the specified address,
    // recording the time of admission. We admit at most one packet from
    // any given address within a period of timeout.
    //
    bool
    admit (const Network::Address& a,
           bool trusted,
           clock::time_point now,
           std::chrono::milliseconds timeout)
    {
      // One problem with keeping track of when we last admitted a packet
      // from each address is that the number of addresses we have to keep
      // track of is effectively under the sender's control. In particular,
      // someone sending us packets with spoofed source addresses could
      // cause us to allocate an entry for every packet they send.
      //
      // So we limit the number of addresses we are normally prepared to
      // keep track of to max_tracked. We can reclaim entries for addresses
      // from which we haven't admitted a packet in the last timeout
      // interval. We have to be somewhat careful about how often we do
      // this, though. If we were to go through the entire table every
      // time a packet arrives from a new address and the table is full,
      // processing each such packet would involve examining max_tracked
      // entries. Instead, we do this at most once per timeout.
      //
      // What should we do if the table is full and a packet arrives from
      // an address for which we have no entry? If we let the packet through
      // without recording its admission, we will be in exactly the same
      // situation when the next packet arrives from that address. So we
      // have little choice but to reject such packets.
      //
      // This is somewhat unfortunate for an admin who happens to be
      // trying to reach the server in the middle of a flood. We thus
      // allow ourselves to allocate another max_trusted entries for
      // addresses we trust. Note that these addresses are still subject
      // to the same per-address limit.
      //
      if (now - last_sweep >= timeout)
      {
        std::erase_if (last_packet,
                       [now, timeout] (const auto& p)
                       {
                         return now - p.second >= timeout;
                       });

        last_sweep = now;
      }

      const std::uint32_t ip (a.getIP ().full);

      if (auto i (last_packet.find (ip)); i != last_packet.end ())
      {
        if (now - i->second < timeout)
          return false;

        i->second = now;
        return true;
      }

      if (last_packet.size () >= max_tracked && !trusted)
        return false;

      last_packet.emplace (ip, now);
      return true;
    }
  }

  std::vector<std::size_t> RCon::RConAddresses;

  std::string RCon::Password;
  Network::Address RCon::PasswordTarget;

  Dvar::Var RCon::RConPassword;
  Dvar::Var RCon::RConLogRequests;
  Dvar::Var RCon::RConTimeout;

  std::string RCon::RConOutputBuffer;

  void RCon::AddCommands()
  {
    Command::Add("rcon", [](const Command::Params* params)
    {
      if (params->size() < 2) return;

      const auto* operation = params->get(1);
      if (std::strcmp(operation, "login") == 0)
      {
        if (params->size() < 3) return;
        Password = params->get(2);
        PasswordTarget = {}; // Bound on first use, see below.
        return;
      }

      if (std::strcmp(operation, "logout") == 0)
      {
        Password.clear();
        PasswordTarget = {};
        return;
      }

      auto* addr = &Game::CL_GetLocalClientConnection(0)->netchan.remoteAddress;
      if (Password.empty())
      {
        Logger::Print("You need to be logged in and connected to a server!\n");
      }

      Network::Address target(addr);
      if (!target.isValid() || target.getIP().full == 0)
      {
        target = Party::Target();
      }

      if (target.isValid())
      {
        // Bind the password to the first server we use it with. It's sent in
        // cleartext, so we don't want to hand it to whatever other server we
        // happen to target later (say, the one we are connected to).
        //
        if (!Password.empty())
        {
          if (!PasswordTarget.isValid())
          {
            PasswordTarget = target;
          }
          else if (PasswordTarget != target)
          {
            Logger::Print("Your rcon password was used with {}, use 'rcon login' again to use it with {}\n", PasswordTarget.getString(), target.getString());
            return;
          }
        }

        Network::SendCommand(target, "rcon", Password + " " + params->join(1));
        return;
      }

      Logger::Print("You are connected to an invalid server\n");
    });

    Command::Add("rconSafe", [](const Command::Params* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("Usage: {} <command>\n", params->get(0));
        return;
      }

      const auto command = params->join(1);

      auto* addr = &Game::CL_GetLocalClientConnection(0)->netchan.remoteAddress;
      Network::Address target(addr);
      if (!target.isValid() || target.getIP().full == 0)
      {
        target = Party::Target();
      }

      if (!target.isValid())
      {
        Logger::Print("You are connected to an invalid server\n");
        return;
      }

      const auto& key = CryptoKeyRSA::GetPrivateKey();
      const auto signature = Utils::Cryptography::RSA::SignMessage(key, command);

      Proto::RCon::Command directive;
      directive.set_command(command);
      directive.set_signature(signature);

      Network::SendCommand(target, "rconSafe", directive.SerializeAsString());
    });

    Command::AddSV("RconWhitelistAdd", [](const Command::Params* params)
    {
      if (params->size() < 2)
      {
        Logger::Print("Usage: %s <ip-address>\n", params->get(0));
        return;
      }

      Network::Address address(params->get(1));
      const auto hash = std::hash<std::uint32_t>()(*reinterpret_cast<const std::uint32_t*>(address.getIP().bytes));

      if (address.isValid() && std::ranges::find(RConAddresses, hash) == RConAddresses.end())
      {
        RConAddresses.push_back(hash);
      }
    });
  }

  bool RCon::IsRateLimitCheckDisabled()
  {
    static std::optional<bool> flag;
    if (!flag.has_value())
    {
      flag.emplace(Flags::HasFlag("disable-rate-limit-check"));
    }
    return flag.value();
  }

  void RCon::RConExecutor(const Network::Address& address, std::string data)
  {
    Utils::String::Trim(data);

    const auto pos = data.find_first_of(' ');
    if (pos == std::string::npos)
    {
      Logger::PrintFail2Ban("Invalid packet from IP address: {}\n", Network::AdrToString(address));
      Logger::Print(Game::CON_CHANNEL_NETWORK, "Invalid RCon request from {}\n", Network::AdrToString(address));
      return;
    }

    auto password = data.substr(0, pos);
    auto command = data.substr(pos + 1);

    // B3 sends the password inside quotes :S
    if (!password.empty() && password[0] == '"' && password.back() == '"')
    {
      password.pop_back();
      password.erase(password.begin());
    }

    const auto svPassword = RConPassword.get<std::string>();
    if (svPassword.empty())
    {
      Logger::Print(Game::CON_CHANNEL_NETWORK, "RCon request from {} dropped. No password set!\n", address.getString());
      return;
    }

    const auto now (clock::now ());
    const bool t (trusted (address, svPassword, now));

    if (!t)
    {
      if (now - failure_start >= failure_window)
      {
        failure_start = now;
        failure_count = 0;
      }

      if (failure_count >= max_failures)
      {
        Logger::PrintFail2Ban ("Invalid packet from IP address: {}\n",
                               Network::AdrToString (address));
        Logger::Print (Game::CON_CHANNEL_NETWORK,
                       "RCon request from {} dropped. "
                       "Too many failed attempts!\n",
                       Network::AdrToString (address));
        return;
      }
    }

    if (!Utils::Cryptography::CompareConstantTime (svPassword, password))
    {
      if (!t)
        ++failure_count;

      Logger::PrintFail2Ban ("Invalid packet from IP address: {}\n",
                             Network::AdrToString (address));
      Logger::Print (Game::CON_CHANNEL_NETWORK,
                     "Invalid RCon password sent from {}\n",
                     Network::AdrToString (address));
      return;
    }

    trust (address, svPassword, now);

    RConOutputBuffer.clear();

#ifndef _DEBUG
    if (RConLogRequests.get<bool>())
#endif
    {
      Logger::Print(Game::CON_CHANNEL_NETWORK, "Executing RCon request from {}: {}\n", Network::AdrToString(address), command);
    }

    Logger::PipeOutput([](const std::string& output)
    {
      RConOutputBuffer.append(output);
    });

    Command::Execute(command, true);

    Logger::PipeOutput(nullptr);

    Network::SendCommand(address, "print", RConOutputBuffer);
    RConOutputBuffer.clear();
  }

  void RCon::RConSafeExecutor(const Network::Address& address, std::string command)
  {
    RConOutputBuffer.clear();

#ifndef _DEBUG
    if (RConLogRequests.get<bool>())
#endif
    {
      Logger::Print(Game::CON_CHANNEL_NETWORK, "Executing Safe RCon request from {}: {}\n", address.getString(), command);
    }

    Logger::PipeOutput([](const std::string& output)
    {
      RConOutputBuffer.append(output);
    });

    Command::Execute(command, true);

    Logger::PipeOutput(nullptr);

    Network::SendCommand(address, "print", RConOutputBuffer);
    RConOutputBuffer.clear();
  }

  RCon::RCon()
  {
    AssertOffset(Game::clientConnection_t, netchan.remoteAddress, 0x401D8);

    Events::OnSVInit(AddCommands);

    if (!Dedicated::IsEnabled())
    {
      return;
    }

    Events::OnDvarInit([]
    {
      RConPassword =  Dvar::Register<const char*>("rcon_password", "", Game::DVAR_NONE, "The password for rcon");
      RConLogRequests = Dvar::Register<bool>("rcon_log_requests", false, Game::DVAR_NONE, "Print remote commands in log");
      RConTimeout = Dvar::Register<int>("rcon_timeout", 500, 100, 10000, Game::DVAR_NONE, "");
    });

    Network::OnClientPacket("rcon", [](const Network::Address& address, [[maybe_unused]] const std::string& data)
    {
      const auto hash = std::hash<std::uint32_t>()(*reinterpret_cast<const std::uint32_t*>(address.getIP().bytes));
      if (!RConAddresses.empty() && std::ranges::find(RConAddresses, hash) == RConAddresses.end())
      {
        return;
      }

      if (!IsRateLimitCheckDisabled ())
      {
        const auto now (clock::now ());
        const bool t (trusted (address, RConPassword.get<std::string> (), now));

        if (!admit (address,
                    t,
                    now,
                    std::chrono::milliseconds (RConTimeout.get<int> ())))
        {
          Logger::PrintFail2Ban ("Invalid packet from IP address: {}\n",
                                 Network::AdrToString (address));
          return;
        }
      }

      auto rconData = data;
      Scheduler::Once([address, s = std::move(rconData)]
      {
        RConExecutor(address, s);
      }, Scheduler::Pipeline::MAIN);
    });

    Network::OnClientPacket("rconSafe", [](const Network::Address& address, [[maybe_unused]] const std::string& data) -> void
    {
      const auto hash = std::hash<std::uint32_t>()(*reinterpret_cast<const std::uint32_t*>(address.getIP().bytes));
      if (!RConAddresses.empty() && std::ranges::find(RConAddresses, hash) == RConAddresses.end())
      {
        return;
      }

      if (!IsRateLimitCheckDisabled ())
      {
        const auto now (clock::now ());
        const bool t (trusted (address, RConPassword.get<std::string> (), now));

        if (!admit (address,
                    t,
                    now,
                    std::chrono::milliseconds (RConTimeout.get<int> ())))
        {
          Logger::PrintFail2Ban ("Invalid packet from IP address: {}\n",
                                 Network::AdrToString (address));
          return;
        }
      }

      if (!CryptoKeyRSA::HasPublicKey())
      {
        return;
      }

      auto& key = CryptoKeyRSA::GetPublicKey();
      if (!key.isValid())
      {
        Logger::PrintError(Game::CON_CHANNEL_NETWORK, "RSA public key is invalid\n");
        return;
      }

      Proto::RCon::Command directive;
      if (!directive.ParseFromString(data))
      {
        Logger::PrintFail2Ban("Invalid packet from IP address: {}\n", Network::AdrToString(address));
        Logger::PrintError(Game::CON_CHANNEL_NETWORK, "Unable to parse secure command from {}\n", Network::AdrToString(address));
        return;
      }

      if (!Utils::Cryptography::RSA::VerifyMessage(key, directive.command(), directive.signature()))
      {
        Logger::PrintFail2Ban("Invalid packet from IP address: {}\n", Network::AdrToString(address));
        Logger::PrintError(Game::CON_CHANNEL_NETWORK, "RSA signature verification failed for message from {}\n", Network::AdrToString(address));
        return;
      }

      std::string rconData = directive.command();
      Scheduler::Once([address, s = std::move(rconData)]
      {
        RConSafeExecutor(address, s);
      }, Scheduler::Pipeline::MAIN);
    });
  }

  Utils::Cryptography::RSA::Key RCon::CryptoKeyRSA::LoadPublicKey()
  {
    Utils::Cryptography::RSA::Key key;
    std::string data;

    if (!Utils::IO::ReadFile("./rsa-public.key", &data))
    {
      return key;
    }

    key.set(data);
    return key;
  }

  Utils::Cryptography::RSA::Key RCon::CryptoKeyRSA::GetPublicKeyInternal()
  {
    auto key = LoadPublicKey();
    return key;
  }

  Utils::Cryptography::RSA::Key& RCon::CryptoKeyRSA::GetPublicKey()
  {
    static auto key = GetPublicKeyInternal();
    return key;
  }

  bool RCon::CryptoKeyRSA::LoadPrivateKey(Utils::Cryptography::RSA::Key& key)
  {
    std::string data;
    if (!Utils::IO::ReadFile("./rsa-private.key", &data))
    {
      return false;
    }

    key.set(data);
    return key.isValid();
  }

  Utils::Cryptography::RSA::Key RCon::CryptoKeyRSA::GenerateKeyPair()
  {
    auto key = Utils::Cryptography::RSA::GenerateKey(4096);
    if (!key.isValid())
    {
      throw std::runtime_error("Failed to generate RSA key!");
    }

    if (!Utils::IO::WriteFile("./rsa-private.key", key.serialize(PK_PRIVATE)))
    {
      throw std::runtime_error("Failed to write RSA private key!");
    }

    if (!Utils::IO::WriteFile("./rsa-public.key", key.serialize(PK_PUBLIC)))
    {
      throw std::runtime_error("Failed to write RSA public key!");
    }

    return key;
  }

  Utils::Cryptography::RSA::Key RCon::CryptoKeyRSA::LoadOrGeneratePrivateKey()
  {
    Utils::Cryptography::RSA::Key key;
    if (LoadPrivateKey(key))
    {
      return key;
    }

    return GenerateKeyPair();
  }

  Utils::Cryptography::RSA::Key RCon::CryptoKeyRSA::GetPrivateKeyInternal()
  {
    auto key = LoadOrGeneratePrivateKey();
    return key;
  }

  Utils::Cryptography::RSA::Key& RCon::CryptoKeyRSA::GetPrivateKey()
  {
    static auto key = GetPrivateKeyInternal();
    return key;
  }

  bool RCon::CryptoKeyRSA::HasPublicKey()
  {
    return Utils::IO::FileExists("./rsa-public.key");
  }
}
