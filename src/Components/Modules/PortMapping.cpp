#include "Events.hpp"
#include "PortMapping.hpp"

#include <natupnp.h>

namespace Components
{
  Dvar::Var PortMapping::NETUPnP;

  namespace
  {
    // How many ports to try if another device already has ours.
    //
    constexpr auto PortAttempts = 5;

    // Windows looks for the router in the background and has no mappings to
    // offer until it is found.
    //
    constexpr auto DiscoveryAttempts = 5;
    constexpr auto DiscoveryInterval = 2'000;

    std::atomic<std::uint16_t> ExternalPort = 0;

    HANDLE StopEvent = nullptr;
    HANDLE Worker = nullptr;

    template <typename T>
    class ComPtr
    {
    public:
      ComPtr() = default;
      ~ComPtr() { this->reset(); }

      ComPtr(const ComPtr&) = delete;
      ComPtr& operator=(const ComPtr&) = delete;

      T** put() { this->reset(); return &this->p_; }
      T* operator->() const { return this->p_; }
      explicit operator bool() const { return this->p_ != nullptr; }

    private:
      void reset() { if (this->p_) { this->p_->Release(); this->p_ = nullptr; } }

      T* p_ = nullptr;
    };

    class String
    {
    public:
      explicit String(const wchar_t* s) : s_(SysAllocString(s)) {}
      ~String() { SysFreeString(this->s_); }

      String(const String&) = delete;
      String& operator=(const String&) = delete;

      operator BSTR() const { return this->s_; }

    private:
      BSTR s_;
    };

    // Return the address of the interface that leads to the internet. A PC
    // often has a few more (VPNs, virtual machines), so we can't just take
    // the first one. Connecting a UDP socket sends nothing, it only makes
    // Windows look up the route.
    //
    std::optional<std::wstring> LocalAddress()
    {
      const auto s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
      if (s == INVALID_SOCKET) return {};

      sockaddr_in remote{};
      remote.sin_family = AF_INET;
      remote.sin_port = htons(53);
      remote.sin_addr.s_addr = htonl(0x08080808);

      sockaddr_in local{};
      int size = sizeof(local);

      const auto ok = connect(s, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote)) == 0 &&
                      getsockname(s, reinterpret_cast<sockaddr*>(&local), &size) == 0;
      closesocket(s);

      if (!ok || !local.sin_addr.s_addr) return {};

      const auto ip = ntohl(local.sin_addr.s_addr);
      return std::format(L"{}.{}.{}.{}", ip >> 24, (ip >> 16) & 0xFF, (ip >> 8) & 0xFF, ip & 0xFF);
    }

    void Forward(const std::uint16_t port)
    {
      ComPtr<IUPnPNAT> nat;
      if (FAILED(CoCreateInstance(__uuidof(UPnPNAT), nullptr, CLSCTX_ALL, __uuidof(IUPnPNAT), reinterpret_cast<void**>(nat.put()))) || !nat) return;

      ComPtr<IStaticPortMappingCollection> mappings;
      for (auto i = 0; i < DiscoveryAttempts; ++i)
      {
        if (SUCCEEDED(nat->get_StaticPortMappingCollection(mappings.put())) && mappings) break;
        if (WaitForSingleObject(StopEvent, DiscoveryInterval) == WAIT_OBJECT_0) return;
      }

      if (!mappings)
      {
        Logger::Print("UPnP: No router that can forward ports was found\n");
        return;
      }

      const auto address = LocalAddress();
      if (!address) return;

      const String protocol(L"UDP");
      const String client(address->data());
      const String description(L"IW4x");

      std::uint16_t external = 0;
      for (auto i = 0; i < PortAttempts && port + i <= 0xFFFF; ++i)
      {
        ComPtr<IStaticPortMapping> mapping;
        if (SUCCEEDED(mappings->Add(port + i, protocol, port, client, VARIANT_TRUE, description, mapping.put())) && mapping)
        {
          external = static_cast<std::uint16_t>(port + i);
          break;
        }

        if (WaitForSingleObject(StopEvent, 0) == WAIT_OBJECT_0) return;
      }

      if (!external)
      {
        Logger::Print("UPnP: The router refused to forward port {}\n", port);
        return;
      }

      Logger::Print("UPnP: The router forwards port {} to us\n", external);
      ExternalPort = external;

      WaitForSingleObject(StopEvent, INFINITE);

      ExternalPort = 0;
      mappings->Remove(external, protocol);
    }

    DWORD WINAPI Run(void* port)
    {
      Utils::Thread::SetName("UPnP");

      if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)))
      {
        Forward(static_cast<std::uint16_t>(reinterpret_cast<std::uintptr_t>(port)));
        CoUninitialize();
      }

      return 0;
    }

    // Give the thread a moment to remove the forward. A router that doesn't
    // answer shouldn't keep the game from exiting, though, so after that we
    // leave the thread to its fate.
    //
    void Shutdown()
    {
      if (!Worker) return;

      SetEvent(StopEvent);
      WaitForSingleObject(Worker, 3'000);
    }
  }

  void PortMapping::Request()
  {
    if (Worker || !NETUPnP.get<bool>()) return;

    StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!StopEvent) return;

    const auto port = static_cast<std::uintptr_t>(Network::GetPort());
    Worker = CreateThread(nullptr, 0, Run, reinterpret_cast<void*>(port), 0, nullptr);
  }

  std::uint16_t PortMapping::GetExternalPort()
  {
    return ExternalPort;
  }

  PortMapping::PortMapping()
  {
    if (Dedicated::IsEnabled()) return;

    Events::OnDvarInit([]
    {
      NETUPnP = Dvar::Register<bool>("net_upnp", true, Game::DVAR_ARCHIVE, "Forward the game's port on the router through UPnP when hosting a private match");
    });

    Scheduler::OnGameShutdown(Shutdown);
  }
}
