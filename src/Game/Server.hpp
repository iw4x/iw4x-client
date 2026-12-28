#pragma once

namespace Game
{
  typedef gentity_s*(*SV_AddTestClient_t)();
  extern SV_AddTestClient_t SV_AddTestClient;

  typedef int(*SV_IsTestClient_t)(int clientNum);
  extern SV_IsTestClient_t SV_IsTestClient;

  typedef int(*SV_GameClientNum_Score_t)(int clientID);
  extern SV_GameClientNum_Score_t SV_GameClientNum_Score;

  typedef int(*SV_SetBrushModel_t)(gentity_s* ent);
  extern SV_SetBrushModel_t SV_SetBrushModel;

  typedef void(*SV_UnlinkEntity_t)(gentity_s* ent);
  extern SV_UnlinkEntity_t SV_UnlinkEntity;

  typedef void(*SV_LinkEntity_t)(gentity_s* ent);
  extern SV_LinkEntity_t SV_LinkEntity;

  typedef void(*SV_GameSendServerCommand_t)(int clientNum, svscmd_type type, const char* text);
  extern SV_GameSendServerCommand_t SV_GameSendServerCommand;

  typedef void(*SV_SendServerCommand_t)(client_s* cl, svscmd_type type, const char* fmt, ...);
  extern SV_SendServerCommand_t SV_SendServerCommand;

  typedef void(*SV_Cmd_TokenizeString_t)(const char* string);
  extern SV_Cmd_TokenizeString_t SV_Cmd_TokenizeString;

  typedef void(*SV_Cmd_EndTokenizedString_t)();
  extern SV_Cmd_EndTokenizedString_t SV_Cmd_EndTokenizedString;

  typedef void(*SV_Cmd_ArgvBuffer_t)(int arg, char* buf, int size);
  extern SV_Cmd_ArgvBuffer_t SV_Cmd_ArgvBuffer;

  typedef void(*SV_SetConfigstring_t)(int index, const char* string);
  extern SV_SetConfigstring_t SV_SetConfigstring;

  typedef unsigned int(*SV_GetConfigstringConst_t)(int index);
  extern SV_GetConfigstringConst_t SV_GetConfigstringConst;

  typedef void(*SV_DirectConnect_t)(netadr_t adr);
  extern SV_DirectConnect_t SV_DirectConnect;

  typedef bool(*SV_Loaded_t)();
  extern SV_Loaded_t SV_Loaded;

  typedef void(*SV_ClientThink_t)(client_s* cl, usercmd_s* cmd);
  extern SV_ClientThink_t SV_ClientThink;

  typedef void(*SV_DropClient_t)(client_s* drop, const char* reason, bool tellThem);
  extern SV_DropClient_t SV_DropClient;

  typedef client_s*(*SV_FindClientByAddress_t)(netadr_t from, int qport, int remoteClientIndex);
  extern SV_FindClientByAddress_t SV_FindClientByAddress;

  typedef void(*SV_WaitServer_t)();
  extern SV_WaitServer_t SV_WaitServer;

  // Note that x64 doesn't read devmap, which x86 sets sv_cheats from, and
  // takes migrate instead, which x86 reads from sv_migrate.
  //
  typedef void(*SV_SpawnServer_t)(const char* server, int mapIsPreloaded, int savegame, int devmap, int migrate);
  extern SV_SpawnServer_t SV_SpawnServer;

  typedef char*(*SV_GetClientPersistentDataBuffer_t)(int clientNum);
  extern SV_GetClientPersistentDataBuffer_t SV_GetClientPersistentDataBuffer;

  typedef char*(*SV_GetClientPersistentDataModifiedFlags_t)(int clientNum);
  extern SV_GetClientPersistentDataModifiedFlags_t SV_GetClientPersistentDataModifiedFlags;

  constexpr auto MAX_STATPACKETS = 7;

  extern int* svs_time;
  extern int* sv_timeResidual;
  extern int* sv_serverId_value;
  extern int* svs_clientCount;
  extern int* sv_migrate;
  extern client_s* svs_clients;

  extern unsigned short* sv_sconfigstrings;
  extern unsigned short* sv_emptyConfigString;

  extern volatile long* sv_thread_owns_game;

  extern int SV_GetServerThreadOwnsGame();
  extern void SV_GameDropClient(int clientNum, const char* reason);
  extern void SV_DropAllBots();

  // Return the active client whose slot number is the first argument of the
  // current server command, or print why there is none and return nullptr.
  //
  // Note that x64 compiles this function out along with the commands that
  // used it.
  //
  extern client_s* SV_GetPlayerByNum();

  // Return the active client whose name, with or without its colors, is the
  // first argument of the current server command, or print why there is
  // none and return nullptr.
  //
  // Note that x64 compiles this function out along with the commands that
  // used it.
  //
  extern client_s* SV_GetPlayerByName();
  extern int SV_GetClientStat(int clientNum, int index);
  extern void SV_SetClientStat(int clientNum, int index, int value);

  // Return true if the map's zone exists. The map can also be given as its
  // BSP path (maps/mp/<map>.d3dbsp), and with a mod loaded, the zone can also
  // be a user map's.
  //
  // Note that x64 has this function without the user maps, and we replace it
  // with this one (see Maps).
  //
  extern bool SV_MapExists(const char* map);

  // Load the map that is the first argument of the current server command
  // and spawn the server on it, the way the map command does. The second
  // argument says whether the map is already loaded, and the third whether
  // the host is migrating.
  //
  // Note that x64 compiles out this function along with the map and devmap
  // commands, presumably since its maps were only ever started through the
  // playlists.
  //
  extern void SV_Map_f();

  // Stop the lobby and the private party if we are in them. This also clears
  // party_host and leaves g_gametype as it was.
  //
  extern void SV_StopParties();

  // Load the map like SV_Map_f() but the way devmap does it, which leaves
  // the party and the online game first and enables cheats on the new
  // server.
  //
  extern void SV_DevMap_f();

  // Whether cheats are enabled on the server that SV_Map_f() or
  // SV_DevMap_f() is spawning, or empty if neither is.
  //
  // Note that x86 SV_SpawnServer() sets sv_cheats from its devmap argument,
  // which x64 compiles out. So the Maps component sets it from this value
  // at the same point instead.
  //
  extern std::optional<bool> sv_spawnCheats;
}
