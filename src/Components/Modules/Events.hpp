#pragma once

namespace Components
{
  class Events : public Component
  {
  public:
    using Callback = std::vector<std::function<void()>>;
    using ClientConnectCallback = std::vector<std::function<void(Game::client_s* cl)>>;
    using ClientCallback = std::vector<std::function<void(int clientNum)>>;
    using ClientCmdCallback = std::vector<std::function<void(Game::usercmd_s* cmd)>>;
    using CLDisconnectCallback = std::vector<std::function<void(bool wasConnected)>>;
    using ZoneCallback = std::vector<std::function<void(unsigned int zoneIndex)>>;

    Events();

    // Server side
    static void OnClientDisconnect(const std::function<void(int clientNum)>& callback);

    // Server side
    static void OnClientConnect(const std::function<void(Game::client_s* cl)>& callback);

    // Client side
    static void OnSteamDisconnect(const std::function<void()>& callback);

    // Client side - called at the VERY END of CL_Disconnect
    static void OnCLDisconnected(const std::function<void(bool)>& callback);

    static void OnVMShutdown(const std::function<void()>& callback);

    static void OnClientInit(const std::function<void()>& callback);

    static void AfterUIInit(const std::function<void()>& callback);

    static void OnClientCmdButtons(const std::function<void(Game::usercmd_s*)>& callback);

    static void OnClientKeyMove(const std::function<void(Game::usercmd_s*)>& callback);

    // Client & Server (triggered once)
    static void OnSVInit(const std::function<void()>& callback);

    // Client & Server (triggered once)
    // Required for String Dvars (game will crash if the dvar subsystem wasn't initialised)
    static void OnDvarInit(const std::function<void()>& callback);

    // Client & Server (triggered once)
    static void OnNetworkInit(const std::function<void()>& callback);

    // Client & Server (triggered every FS/Vidrestart)
    static void OnCGameInit(const std::function<void()>& callback);

    // Client & Server (triggered each time the database has linked the zones
    // it finished loading). Note that this runs on whichever thread called
    // DB_PostLoadXZone(), which may be the render thread.
    static void AfterDatabaseLoaded(const std::function<void()>& callback);

    // Client & Server (triggered each time the database is about to unload a
    // zone, while its assets are still in place).
    static void OnZoneUnload(const std::function<void(unsigned int zoneIndex)>& callback);

  private:
    static Utils::Concurrency::Container<ClientCallback> ClientDisconnectTasks_;
    static Utils::Concurrency::Container<ClientConnectCallback> ClientConnectTasks_;
    static Utils::Concurrency::Container<Callback> SteamDisconnectTasks_;
    static Utils::Concurrency::Container<Callback> ShutdownSystemTasks_;
    static Utils::Concurrency::Container<Callback> ClientInitTasks_;
    static Utils::Concurrency::Container<Callback> ServerInitTasks_;
    static Utils::Concurrency::Container<Callback> DvarInitTasks_;
    static Utils::Concurrency::Container<Callback> NetworkInitTasks_;
    static Utils::Concurrency::Container<Callback> CGameInitTasks_;
    static Utils::Concurrency::Container<Callback> UIInitTasks_;
    static Utils::Concurrency::Container<Callback> DatabaseLoadedTasks_;
    static Utils::Concurrency::Container<CLDisconnectCallback> CL_DisconnectedTask_;
    static Utils::Concurrency::Container<ZoneCallback> ZoneUnloadTasks_;

    // For speed this one does not use concurrency container. Be careful
    static ClientCmdCallback ClientCmdButtonsTasks_;
    static ClientCmdCallback ClientKeyMoveTasks_;

    static void (*CL_Disconnect_Original)(int localClientNum);
    static void (*NET_Config_Original)(int enableNetworking);
    static void (*DB_UnloadXZone_Original)(unsigned int zoneIndex, bool createDefault);

    static void ClientDisconnect_Hk(int clientNum);
    static void SV_UserinfoChanged_Hk(Game::client_s* cl);
    static void SteamDisconnect_Hk();
    static void Scr_ShutdownSystem_Hk(unsigned char sys);
    static void CL_InitOnceForAllClients_HK();
    static void CL_Disconnect_Hk(int localClientNum);

    static void CL_CmdButtons_Hk(int localClientNum, Game::usercmd_s* cmd);
    static void CL_KeyMove_Hk(int localClientNum, Game::usercmd_s* cmd);
    static void SV_Init_Hk();
    static void Com_InitDvars_Hk();

    static void NET_Config_Hk(int enableNetworking);
    static void UI_Init_Hk(int localClientNum);
    static void Sys_DatabaseCompleted2_Hk();
    static void DB_UnloadXZone_Hk(unsigned int zoneIndex, bool createDefault);

    static int CL_InitCGame_Hk();
  };
}
