#pragma once

extern "C"
{
  void Dedicated_Com_ClampMsec_Stub();

  void Dedicated_Com_ClampMsec(int msec);
}

namespace Components
{
  class Dedicated : public Component
  {
  public:
    Dedicated();

    static SteamID PlayerGuids[18][2];
    static Dvar::Var SVLanOnly;
    static Dvar::Var SVMOTD;
    static Dvar::Var COMLogFilter;

    static const Game::dvar_t* com_dedicated;

    static bool IsEnabled();
    static bool IsRunning();

    // Return true if the command, which starts a map, has to wait until we
    // have set up the session, in which case we run it then (see
    // PostInitialization()).
    //
    static bool DeferMapCommand(const Command::Params* params);

    static void Heartbeat();

  private:
    friend void (::Dedicated_Com_ClampMsec)(int msec);

    static void InitDedicatedServer();

    static void PostInitialization();
    static void PostInitialization_Hk();

    static bool RunningStartupCommands;
    static std::vector<std::string> DeferredMapCommands;

    static void Com_ClampMsec(int msec);

    static void TransmitGuids();

    static void TimeWrapStub(Game::errorParm_t code, const char* message);
  };
}
