#pragma once

// Unsorted function definitions
namespace Game
{
  typedef void(__cdecl* __security_init_cookie_t)(void);
  extern __security_init_cookie_t __security_init_cookie;

  typedef int(* __tmainCRTStartup_t)(void);
  extern __tmainCRTStartup_t __tmainCRTStartup;

  typedef void(*AngleVectors_t)(float* angles, float* forward, float* right, float* up);
  extern AngleVectors_t AngleVectors;

  typedef void(*Cbuf_AddServerText_f_t)();
  extern Cbuf_AddServerText_f_t Cbuf_AddServerText_f;

  typedef void(*Cbuf_AddText_t)(int localClientNum, const char* text);
  extern Cbuf_AddText_t Cbuf_AddText;

  typedef void(*Cbuf_InsertText_t)(int localClientNum, const char* text);
  extern Cbuf_InsertText_t Cbuf_InsertText;

  typedef void(*Cbuf_Execute_t)(int localClientNum, int controllerIndex);
  extern Cbuf_Execute_t Cbuf_Execute;

  typedef const char* (*CopyStringInternal_t)(const char* str);
  extern CopyStringInternal_t CopyStringInternal;

  typedef void(*CG_ExecuteNewServerCommands_t)(int localClientNum, int latestSequence);
  extern CG_ExecuteNewServerCommands_t CG_ExecuteNewServerCommands;

  typedef void(*CG_LocationalTrace_t)(trace_t *results, const float *start, const float *end, int passEntityNum, int contentMask);
  extern  CG_LocationalTrace_t CG_LocationalTrace;

  typedef void(*CG_WorldTrace_t)(trace_t *results, const float *start, const float *end, Bounds *bounds, int brushmask);
  extern  CG_WorldTrace_t CG_WorldTrace;

  typedef int(*CG_GetClientNum_t)();
  extern CG_GetClientNum_t CG_GetClientNum;

  typedef void(*CG_PlayBoltedEffect_t)(int localClientNum, FxEffectDef* fxDef, int dobjHandle, unsigned int boneName);
  extern CG_PlayBoltedEffect_t CG_PlayBoltedEffect;

  typedef const DObj*(*CG_GetBoneIndex_t)(int localClientNum, unsigned int boneName, char* boneIndex);
  extern CG_GetBoneIndex_t CG_GetBoneIndex;

  typedef int(*DObjGetBoneIndex_t)(const DObj* obj, unsigned int name, unsigned char* index);
  extern DObjGetBoneIndex_t DObjGetBoneIndex;

  typedef DObj* (__cdecl* Com_GetClientDObj_t)(int handle, int localClientNum);
  extern Com_GetClientDObj_t Com_GetClientDObj;

  typedef int(__cdecl* CG_WeaponDObjHandle_t)(int hand);
  extern CG_WeaponDObjHandle_t CG_WeaponDObjHandle;

  typedef char* (__cdecl* CG_StopBoltedEffect_t)(int localClientNum, int effectHandle, int dobjHandle, int tagName);
  extern CG_StopBoltedEffect_t CG_StopBoltedEffect;

  typedef int(*FX_ImpactMarkCallback_t)(void* context, int pointCount, void* points, int triCount, void* tris, const float* origin, const float* texCoordAxis);
  extern FX_ImpactMarkCallback_t FX_ImpactMarkCallback;

  typedef void(*CG_ScoresDown_f_t)();
  extern CG_ScoresDown_f_t CG_ScoresDown_f;

  typedef void(*CG_CompassDrawEnemies_t)(int localClientNum, CompassType compassType, const rectDef_s* parentRect, const rectDef_s* rect, float* color);
  extern CG_CompassDrawEnemies_t CG_CompassDrawEnemies;

  typedef void(*CG_CompassDrawVehicles_t)(int localClientNum, CompassType compassType, const rectDef_s* parentRect, const rectDef_s* rect, float* color);
  extern CG_CompassDrawVehicles_t CG_CompassDrawVehicles;

  typedef const char*(*CG_GetTeamName_t)(team_t team);
  extern CG_GetTeamName_t CG_GetTeamName;

  typedef void(*CG_SetupWeaponConfigString_t)(int localClientNum, unsigned int weapIndex);
  extern CG_SetupWeaponConfigString_t CG_SetupWeaponConfigString;

  typedef void(*CL_DrawTextWithCursor_t)(ScreenPlacement* scrPlace, const char* text, int maxChars, Font_s* font, float x, float y, int horzAlign, int vertAlign, float xScale, float yScale, const float* color, int style, int cursorPos, char cursorChar);
  extern CL_DrawTextWithCursor_t CL_DrawTextWithCursor;

  typedef int(*CL_GetSnapshot_t)(int localClientNum, int snapshotNumber, Game::snapshot_s* snapshot);
  extern CL_GetSnapshot_t CL_GetSnapshot;

  typedef void(*Cmd_AddCommand_t)(const char* cmdName, void(*function)(), cmd_function_s* allocedCmd);
  extern Cmd_AddCommand_t Cmd_AddCommand;

  typedef void(*Cmd_AddServerCommand_t)(const char* name, void(*callback)(), cmd_function_s* data);
  extern Cmd_AddServerCommand_t Cmd_AddServerCommand;

  typedef void(*Cmd_ExecuteSingleCommand_t)(int localClientNum, int controllerIndex, const char* cmd);
  extern Cmd_ExecuteSingleCommand_t Cmd_ExecuteSingleCommand;

  typedef bool(*Encode_Init_t)(const char* );
  extern Encode_Init_t Encode_Init;

  typedef void(*Field_Clear_t)(void* field);
  extern Field_Clear_t Field_Clear;

  typedef void(*Free_String_t)(const char* string);
  extern Free_String_t Free_String;

  typedef int(*Reader_t)(char const*, fileHandle_t*);

  typedef bool(*Image_LoadFromFileWithReader_t)(GfxImage* image, Reader_t reader);
  extern Image_LoadFromFileWithReader_t Image_LoadFromFileWithReader;

  typedef void(*Image_Release_t)(GfxImage* image);
  extern Image_Release_t Image_Release;

  typedef char*(*Info_ValueForKey_t)(const char* s, const char* key);
  extern Info_ValueForKey_t Info_ValueForKey;

  typedef int(*Info_Validate_t)(const char* s);
  extern Info_Validate_t Info_Validate;

  typedef void(*Key_SetCatcher_t)(int localClientNum, int catcher);
  extern Key_SetCatcher_t Key_SetCatcher;

  typedef void(*Key_RemoveCatcher_t)(int localClientNum, int andMask);
  extern Key_RemoveCatcher_t Key_RemoveCatcher;

  typedef bool(*Key_IsCatcherActive_t)(int localClientNum, int mask);
  extern Key_IsCatcherActive_t Key_IsCatcherActive;

  // Note that x64 binds a key to the index of its command in the table of
  // the commands a key can be bound to, with 0 for none (see
  // Components::Bindings).
  //
  typedef void(*Key_SetBinding_t)(int localClientNum, int keynum, int binding);
  extern Key_SetBinding_t Key_SetBinding;

  typedef int(*Key_StringToKeynum_t)(const char* str);
  extern Key_StringToKeynum_t Key_StringToKeynum;

  typedef const char*(*Key_KeynumToString_t)(int keynum, int translate);
  extern Key_KeynumToString_t Key_KeynumToString;

  // Return the binding of the command, or 0 if no key can be bound to it.
  //
  typedef int(*Key_GetBindingForCmd_t)(const char* cmd);
  extern Key_GetBindingForCmd_t Key_GetBindingForCmd;

  // Return the command of the binding, or nullptr if there is none.
  //
  const char* Key_GetCmdForBinding(int binding);

  typedef bool(*CG_ScoreboardKeyEvent_t)(int localClientNum, int key);
  extern CG_ScoreboardKeyEvent_t CG_ScoreboardKeyEvent;

  // Note that x64 inlines these into CG_ScoreboardKeyEvent(), so we scroll
  // with the keys that scroll the scoreboard there.
  //
  void CG_ScrollScoreboardUp(int localClientNum);
  void CG_ScrollScoreboardDown(int localClientNum);

  typedef void(*LargeLocalInit_t)();
  extern LargeLocalInit_t LargeLocalInit;

  typedef bool(*Load_Stream_t)(bool atStreamStart, const void* ptr, unsigned int size);
  extern Load_Stream_t Load_Stream;

  typedef void(*Load_XString_t)(bool atStreamStart);
  extern Load_XString_t Load_XString;

  typedef void(*Load_XModelPtr_t)(bool atStreamStart);
  extern Load_XModelPtr_t Load_XModelPtr;

  typedef void(*Load_XStringArray_t)(bool atStreamStart, int count);
  extern Load_XStringArray_t Load_XStringArray;

  typedef void(*Load_XStringCustom_t)(const char** str);
  extern Load_XStringCustom_t Load_XStringCustom;

  typedef void(*Load_FxEffectDefHandle_t)(bool atStreamStart);
  extern Load_FxEffectDefHandle_t Load_FxEffectDefHandle;

  typedef void(*Load_GfxImagePtr_t)(bool atStreamStart);
  extern Load_GfxImagePtr_t Load_GfxImagePtr;

  typedef void(*Load_GfxTextureLoad_t)(bool atStreamStart);
  extern Load_GfxTextureLoad_t Load_GfxTextureLoad;

  typedef int(*Load_Texture_t)(GfxImageLoadDef** loadDef, GfxImage* image);
  extern Load_Texture_t Load_Texture;

  typedef void(*Load_SndAliasCustom_t)(snd_alias_list_t** var);
  extern Load_SndAliasCustom_t Load_SndAliasCustom;

  typedef void(*Load_MaterialHandle_t)(bool atStreamStart);
  extern Load_MaterialHandle_t Load_MaterialHandle;

  typedef void(*Load_PhysCollmapPtr_t)(bool atStreamStart);
  extern Load_PhysCollmapPtr_t Load_PhysCollmapPtr;

  typedef void(*Load_PhysPresetPtr_t)(bool atStreamStart);
  extern Load_PhysPresetPtr_t Load_PhysPresetPtr;

  typedef void(*Load_TracerDefPtr_t)(bool atStreamStart);
  extern Load_TracerDefPtr_t Load_TracerDefPtr;

  typedef void(*Menus_CloseAll_t)(UiContext* dc);
  extern Menus_CloseAll_t Menus_CloseAll;

  typedef void(*Menus_CloseRequest_t)(UiContext* dc, menuDef_t* menu);
  extern Menus_CloseRequest_t Menus_CloseRequest;

  typedef int(*Menus_OpenByName_t)(UiContext* dc, const char* p);
  extern Menus_OpenByName_t Menus_OpenByName;

  typedef menuDef_t*(*Menus_FindByName_t)(UiContext* dc, const char* name);
  extern Menus_FindByName_t Menus_FindByName;

  typedef bool(*Menu_IsVisible_t)(UiContext* dc, menuDef_t* menu);
  extern Menu_IsVisible_t Menu_IsVisible;

  typedef bool(*Menus_MenuIsInStack_t)(UiContext* dc, menuDef_t* menu);
  extern Menus_MenuIsInStack_t Menus_MenuIsInStack;

  typedef void(*Menu_HandleKey_t)(UiContext* ctx, menuDef_t* menu, Game::keyNum_t key, int down);
  extern Menu_HandleKey_t Menu_HandleKey;

  typedef menuDef_t*(*Menu_GetFocused_t)(UiContext* ctx);
  extern Menu_GetFocused_t Menu_GetFocused;

  typedef void(*Menu_Setup_t)(UiContext* dc);
  extern Menu_Setup_t Menu_Setup;

  typedef bool(*UI_KeyEvent_t)(int clientNum, int key, int down);
  extern UI_KeyEvent_t UI_KeyEvent;

  typedef const char*(*UI_SafeTranslateString_t)(const char* reference);
  extern UI_SafeTranslateString_t UI_SafeTranslateString;

  typedef void(*UI_ReplaceConversions_t)(const char* sourceString, ConversionArguments* arguments, char* outputString, size_t outputStringSize);
  extern UI_ReplaceConversions_t UI_ReplaceConversions;

  typedef const char*(*UI_GetMapDisplayName_t)(const char* pszMap);
  extern UI_GetMapDisplayName_t UI_GetMapDisplayName;

  typedef void(*UI_LoadArenas_t)();
  extern UI_LoadArenas_t UI_LoadArenas;

  typedef void(*UI_LoadArenasFromFile_t)();
  extern UI_LoadArenasFromFile_t UI_LoadArenasFromFile;

  typedef const char* (*UI_GetGameTypeDisplayName_t)(const char* pszGameType);
  extern UI_GetGameTypeDisplayName_t UI_GetGameTypeDisplayName;

  typedef int(*ParseConfigStringToStruct_t)(void* pStruct, const Game::cspField_t* pFieldList, const int iNumFields, const char* pszBuffer, const int iMaxFieldTypes, int(__cdecl* parseSpecialFieldType)(char*, const char*, const int), void(__cdecl* parseStrcpy)(char*, char*));
  extern ParseConfigStringToStruct_t ParseConfigStringToStruct;

  typedef void(*MSG_Init_t)(msg_t* buf, unsigned char* data, int length);
  extern MSG_Init_t MSG_Init;

  typedef void(*MSG_ReadData_t)(msg_t* msg, void* data, int len);
  extern MSG_ReadData_t MSG_ReadData;

  typedef int(*MSG_ReadLong_t)(msg_t* msg);
  extern MSG_ReadLong_t MSG_ReadLong;

  typedef int(*MSG_ReadBit_t)(msg_t* msg);
  extern MSG_ReadBit_t MSG_ReadBit;

  typedef int(*MSG_ReadBits_t)(msg_t* msg, int bits);
  extern MSG_ReadBits_t MSG_ReadBits;

  typedef int(*MSG_ReadShort_t)(msg_t* msg);
  extern MSG_ReadShort_t MSG_ReadShort;

  typedef __int64(*MSG_ReadInt64_t)(msg_t* msg);
  extern MSG_ReadInt64_t MSG_ReadInt64;

  typedef char*(*MSG_ReadBigString_t)(msg_t* msg);
  extern MSG_ReadBigString_t MSG_ReadBigString;

  typedef char*(*MSG_ReadStringLine_t)(msg_t *msg, char *string, unsigned int maxChars);
  extern MSG_ReadStringLine_t MSG_ReadStringLine;

  typedef void(*MSG_WriteByte_t)(msg_t* msg, int c);
  extern MSG_WriteByte_t MSG_WriteByte;

  typedef void(*MSG_WriteData_t)(msg_t *buf, const void *data, int length);
  extern MSG_WriteData_t MSG_WriteData;

  typedef void(*MSG_WriteLong_t)(msg_t *msg, int c);
  extern MSG_WriteLong_t MSG_WriteLong;

  typedef void(*MSG_WriteShort_t)(msg_t* msg, int s);
  extern MSG_WriteShort_t MSG_WriteShort;

  typedef void(*MSG_WriteString_t)(msg_t* msg, const char *str);
  extern MSG_WriteString_t MSG_WriteString;

  typedef void(*MSG_Discard_t)(msg_t* msg);
  extern MSG_Discard_t MSG_Discard;

  typedef int(*MSG_ReadByte_t)(msg_t* msg);
  extern MSG_ReadByte_t MSG_ReadByte;

  typedef bool(*MSG_ReadDeltaUsercmdKey_t)(msg_t* msg, int key, const usercmd_s* from, usercmd_s* to);
  extern MSG_ReadDeltaUsercmdKey_t MSG_ReadDeltaUsercmdKey;

  typedef int(*MSG_ReadBitsCompress_t)(const unsigned char* from, int fromSize, unsigned char* to, int toSize);
  extern MSG_ReadBitsCompress_t MSG_ReadBitsCompress;

  typedef int(*MSG_WriteBitsCompress_t)(bool trainHuffman, const unsigned char* from, unsigned char* to, int size);
  extern MSG_WriteBitsCompress_t MSG_WriteBitsCompress;

  typedef void(*Huff_offsetReceive_t)(nodetype* node, int* ch, const unsigned char* fin, int* offset);
  extern Huff_offsetReceive_t Huff_offsetReceive;

  typedef void(*NetadrToSockadr_t)(netadr_t *a, sockaddr *s);
  extern NetadrToSockadr_t NetadrToSockadr;

  typedef bool(*NET_CompareAdr_t)(netadr_t a, netadr_t b);
  extern NET_CompareAdr_t NET_CompareAdr;

  typedef int(*NET_CompareBaseAdr_t)(netadr_t a, netadr_t b);
  extern NET_CompareBaseAdr_t NET_CompareBaseAdr;

  typedef void(*NET_DeferPacketToClient_t)(netadr_t*, msg_t*);
  extern NET_DeferPacketToClient_t NET_DeferPacketToClient;

  typedef void(*NET_Init_t)();
  extern NET_Init_t NET_Init;

  typedef bool(*NET_IsLocalAddress_t)(netadr_t adr);
  extern NET_IsLocalAddress_t NET_IsLocalAddress;

  typedef int(*NET_StringToAdr_t)(const char* s, netadr_t* a);
  extern NET_StringToAdr_t NET_StringToAdr;

  typedef void(*NET_OutOfBandPrint_t)(netsrc_t sock, netadr_t adr, const char* data);
  extern NET_OutOfBandPrint_t NET_OutOfBandPrint;

  typedef void(*NET_OutOfBandData_t)(netsrc_t sock, netadr_t adr, const char* format, int len);
  extern NET_OutOfBandData_t NET_OutOfBandData;

  typedef int(*NET_OutOfBandVoiceData_t)(netsrc_t sock, netadr_t adr, unsigned char* format, int len, bool voiceData);
  extern NET_OutOfBandVoiceData_t NET_OutOfBandVoiceData;

  typedef int(*Live_GetMapIndex_t)(const char* mapname);
  extern Live_GetMapIndex_t Live_GetMapIndex;

  typedef int(*Live_GetPrestige_t)(int controllerIndex);
  extern Live_GetPrestige_t Live_GetPrestige;

  typedef int(*Live_GetXp_t)(int controllerIndex);
  extern Live_GetXp_t Live_GetXp;

  typedef const char*(*Live_GetLocalClientName_t)(int controllerIndex);
  extern Live_GetLocalClientName_t Live_GetLocalClientName;

  typedef bool(*Live_IsSystemUiActive_t)();
  extern Live_IsSystemUiActive_t Live_IsSystemUiActive;

  typedef int(*LiveStorage_GetStat_t)(int controllerIndex, int index);
  extern LiveStorage_GetStat_t LiveStorage_GetStat;

  typedef void(*LiveStorage_SetStat_t)(int controllerIndex, int index, int value);
  extern LiveStorage_SetStat_t LiveStorage_SetStat;

  typedef bool(*LiveStorage_DoWeHaveStats_t)(int controllerIndex);
  extern LiveStorage_DoWeHaveStats_t LiveStorage_DoWeHaveStats;

  typedef void(*LiveStorage_ReadStats_t)(int controllerIndex);
  extern LiveStorage_ReadStats_t LiveStorage_ReadStats;

  typedef char*(*Scr_AddSourceBuffer_t)(const char* filename, const char* extFilename, const char* codePos, bool archive);
  extern Scr_AddSourceBuffer_t Scr_AddSourceBuffer;

  typedef int(*Party_GetMaxPlayers_t)(PartyData* party);
  extern Party_GetMaxPlayers_t Party_GetMaxPlayers;

  typedef int(*PartyHost_CountMembers_t)(PartyData* party);
  extern PartyHost_CountMembers_t PartyHost_CountMembers;

  typedef netadr_t *(*PartyHost_GetMemberAddressBySlot_t)(int unk, void *party, const int slot);
  extern PartyHost_GetMemberAddressBySlot_t PartyHost_GetMemberAddressBySlot;

  typedef const char *(*PartyHost_GetMemberName_t)(PartyData* party, const int clientNum);
  extern PartyHost_GetMemberName_t PartyHost_GetMemberName;

  typedef int(*Party_InParty_t)(PartyData* party);
  extern Party_InParty_t Party_InParty;

  typedef void(*Party_StopParty_t)(PartyData* party);
  extern Party_StopParty_t Party_StopParty;

  typedef void(*LiveStorage_EndGame_t)(int controllerIndex);
  extern LiveStorage_EndGame_t LiveStorage_EndGame;

  typedef void(*Playlist_ParsePlaylists_t)(const char* data);
  extern Playlist_ParsePlaylists_t Playlist_ParsePlaylists;

  typedef void(*PMoveSingle_t)(pmove_s* pm);
  extern PMoveSingle_t PMoveSingle;

  typedef void(*PM_CheckLadderMove_t)(pmove_s* pm, pml_t* pml);
  extern PM_CheckLadderMove_t PM_CheckLadderMove;

  typedef void (*PM_Weapon_t)(Game::pmove_s* pm, Game::pml_t* pml);
  extern PM_Weapon_t PM_Weapon;

  typedef void(*PlayerCmd_SwitchToWeapon_t)(scr_entref_t entref);
  extern PlayerCmd_SwitchToWeapon_t PlayerCmd_SwitchToWeapon;

  typedef Font_s*(*R_RegisterFont_t)(const char* asset, int safe);
  extern R_RegisterFont_t R_RegisterFont;

  typedef void(*R_AddCmdDrawText_t)(const char *text, int maxChars, Font_s *font, float x, float y, float xScale, float yScale, float rotation, const float *color, int style);
  extern R_AddCmdDrawText_t R_AddCmdDrawText;

  typedef void(*R_AddCmdDrawConsoleText_t)(const char* text, int textSize, int offset, int length, Font_s* font, float x, float y, float xScale, float yScale, const float* color, int style);
  extern R_AddCmdDrawConsoleText_t R_AddCmdDrawConsoleText;

  typedef void(*R_AddCmdDrawStretchPic_t)(float x, float y, float w, float h, float xScale, float yScale, float xay, float yay, const float *color, Game::Material* material);
  extern R_AddCmdDrawStretchPic_t R_AddCmdDrawStretchPic;

  typedef void*(*R_AllocStaticIndexBuffer_t)(IDirect3DIndexBuffer9** store, int length);
  extern R_AllocStaticIndexBuffer_t R_AllocStaticIndexBuffer;

  typedef bool(*R_Cinematic_StartPlayback_Now_t)();
  extern R_Cinematic_StartPlayback_Now_t R_Cinematic_StartPlayback_Now;

  typedef bool(*R_Cinematic_BinkClose_t)();
  extern R_Cinematic_BinkClose_t R_Cinematic_BinkClose;

  typedef void(*R_LoadGraphicsAssets_t)();
  extern R_LoadGraphicsAssets_t R_LoadGraphicsAssets;

  typedef int(*R_TextWidth_t)(const char* text, int maxlength, Font_s* font);
  extern R_TextWidth_t R_TextWidth;

  typedef int(*R_TextHeight_t)(Font_s* font);
  extern R_TextHeight_t R_TextHeight;

  typedef GfxWorld*(*R_SortWorldSurfaces_t)();
  extern R_SortWorldSurfaces_t R_SortWorldSurfaces;

  typedef char*(*SEH_StringEd_GetString_t)(const char* string);
  extern SEH_StringEd_GetString_t SEH_StringEd_GetString;

  typedef unsigned int(*SEH_ReadCharFromString_t)(const char** text, int* isTrailingPunctuation);
  extern SEH_ReadCharFromString_t SEH_ReadCharFromString;

  typedef int(*SEH_GetCurrentLanguage_t)();
  extern SEH_GetCurrentLanguage_t SEH_GetCurrentLanguage;

  typedef const char*(*SEH_GetLanguageName_t)(int iLanguage);
  extern SEH_GetLanguageName_t SEH_GetLanguageName;

  typedef void(*SND_Init_t)(int a1, int a2, int a3);
  extern SND_Init_t SND_Init;

  typedef void(*SockadrToNetadr_t)(sockaddr *s, netadr_t *a);
  extern SockadrToNetadr_t SockadrToNetadr;

  typedef void(*Steam_JoinLobby_t)(SteamID, char);
  extern Steam_JoinLobby_t Steam_JoinLobby;

  typedef void(*TeleportPlayer_t)(gentity_s* entity, float* pos, float* orientation);
  extern TeleportPlayer_t TeleportPlayer;

  typedef void(*UI_AddMenuList_t)(UiContext* dc, MenuList* menuList, int close);
  extern UI_AddMenuList_t UI_AddMenuList;

  typedef uiMenuCommand_t(*UI_GetActiveMenu_t)(int localClientNum);
  extern UI_GetActiveMenu_t UI_GetActiveMenu;

  typedef MenuList*(*UI_LoadMenus_t)(const char* menuFile, int imageTrack);
  extern UI_LoadMenus_t UI_LoadMenus;

  typedef void(*UI_UpdateArenas_t)();
  extern UI_UpdateArenas_t UI_UpdateArenas;

  typedef void(*UI_SortArenas_t)();
  extern UI_SortArenas_t UI_SortArenas;

  typedef void(*UI_DrawHandlePic_t)(ScreenPlacement* scrPlace, float x, float y, float w, float h, int horzAlign, int vertAlign, const float* color, Material* material);
  extern UI_DrawHandlePic_t UI_DrawHandlePic;

  typedef ScreenPlacement*(*ScrPlace_GetActivePlacement_t)(int localClientNum);
  extern ScrPlace_GetActivePlacement_t ScrPlace_GetActivePlacement;

  typedef int(*UI_TextWidth_t)(const char* text, int maxChars, Font_s* font, float scale);
  extern UI_TextWidth_t UI_TextWidth;

  typedef Material*(*Material_RegisterHandle_t)(const char* name, int imageTrack);
  extern Material_RegisterHandle_t Material_RegisterHandle;

  typedef int(*Live_NecessaryBandwidth_t)(int clientCount);
  extern Live_NecessaryBandwidth_t Live_NecessaryBandwidth;

  typedef int(*UI_TextHeight_t)(Font_s* font, float scale);
  extern UI_TextHeight_t UI_TextHeight;

  typedef void(*UI_DrawText_t)(const ScreenPlacement* scrPlace, const char* text, int maxChars, Font_s* font, float x, float y, int horzAlign, int vertAlign, float scale, const float* color, int style);
  extern UI_DrawText_t UI_DrawText;

  typedef void(*R_AddCmdSetScissorValues_t)(int x, int y, int w, int h);
  extern R_AddCmdSetScissorValues_t R_AddCmdSetScissorValues;

  typedef void(*UI_ClearScissor_t)();
  extern UI_ClearScissor_t UI_ClearScissor;

  typedef Font_s*(*UI_GetFontHandle_t)(ScreenPlacement* scrPlace, int fontEnum, float scale);
  extern UI_GetFontHandle_t UI_GetFontHandle;

  typedef void(*UI_PaintMenus_t)(int localClientNum);
  extern UI_PaintMenus_t UI_PaintMenus;

  typedef void(*ScrPlace_ApplyRect_t)(const ScreenPlacement* scrPlace, float* x, float* y, float* w, float* h, int horzAlign, int vertAlign);
  extern ScrPlace_ApplyRect_t ScrPlace_ApplyRect;

  typedef float(*ScrPlace_ApplyX_t)(const ScreenPlacement* scrPlace, float x, int horzAlign);
  extern ScrPlace_ApplyX_t ScrPlace_ApplyX;

  typedef float(*ScrPlace_ApplyY_t)(const ScreenPlacement* scrPlace, float y, int vertAlign);
  extern ScrPlace_ApplyY_t ScrPlace_ApplyY;

  typedef const char*(*Win_GetLanguage_t)();
  extern Win_GetLanguage_t Win_GetLanguage;

  typedef void(*Vec3UnpackUnitVec_t)(PackedUnitVec, vec3_t*);
  extern Vec3UnpackUnitVec_t Vec3UnpackUnitVec;

  typedef float(*vectoryaw_t)(vec2_t* vec);
  extern vectoryaw_t vectoryaw;

  typedef float(*AngleNormalize360_t)(float val);
  extern AngleNormalize360_t AngleNormalize360;

  typedef void(*unzClose_t)(void* handle);
  extern unzClose_t unzClose;

  typedef void(*RB_DrawCursor_t)(Material* material, char cursor, float x, float y, float sinAngle, float cosAngle, Font_s* font, float xScale, float yScale, unsigned int color);
  extern RB_DrawCursor_t RB_DrawCursor;

  typedef float(*R_NormalizedTextScale_t)(Font_s* font, float scale);
  extern R_NormalizedTextScale_t R_NormalizedTextScale;

  typedef void(*Material_Process2DTextureCoordsForAtlasing_t)(const Material* material, float* s0, float* s1, float* t0, float* t1);
  extern Material_Process2DTextureCoordsForAtlasing_t Material_Process2DTextureCoordsForAtlasing;

  typedef void(*Byte4PackRgba_t)(const float* from, char* to);
  extern Byte4PackRgba_t Byte4PackRgba;

  typedef int(*RandWithSeed_t)(int* seed);
  extern RandWithSeed_t RandWithSeed;

  typedef void(*Field_Draw_t)(int localClientNum, field_t* edit, int x, int y, int horzAlign, int vertAlign);
  extern Field_Draw_t Field_Draw;

  typedef void(*Field_AdjustScroll_t)(ScreenPlacement* scrPlace, field_t* edit);
  extern Field_AdjustScroll_t Field_AdjustScroll;

  typedef ScreenPlacement*(*ScrPlace_GetViewPlacement_t)(int localClientNum);
  extern ScrPlace_GetViewPlacement_t ScrPlace_GetViewPlacement;

  typedef void(*vectoangles_t)(const float* vec, float* angles);
  extern vectoangles_t vectoangles;

  typedef float(*DiffTrackAngle_t)(float tgt, float cur, float rate, float deltaTime);
  extern DiffTrackAngle_t DiffTrackAngle;

  typedef int(*CG_DObjGetWorldTagPos_t)(const centity_s* cent, const DObj* obj, unsigned int tagName, float* pos);
  extern CG_DObjGetWorldTagPos_t CG_DObjGetWorldTagPos;

  // Return true if the local player is using a turret whose weapon has an
  // overlay.
  //
  typedef bool(*CG_UsingTurretOverlay_t)(int localClientNum);
  extern CG_UsingTurretOverlay_t CG_UsingTurretOverlay;

  typedef gentity_s*(*Weapon_RocketLauncher_Fire_t)(gentity_s* ent, unsigned int weaponIndex, float spread, weaponParms* wp, const float* gunVel, lockonFireParms* lockParms, bool magicBullet);
  extern Weapon_RocketLauncher_Fire_t Weapon_RocketLauncher_Fire;

  typedef int(*Bullet_Fire_t)(gentity_s* attacker, float spread, weaponParms* wp, gentity_s* weaponEnt, PlayerHandIndex hand, int gameTime);
  extern Bullet_Fire_t Bullet_Fire;

  typedef void(*IN_MouseEvent_t)(int flags);
  extern IN_MouseEvent_t IN_MouseEvent;

  typedef void(*IN_Frame_t)();
  extern IN_Frame_t IN_Frame;

  typedef BOOL(*IN_RecenterMouse_t)();
  extern IN_RecenterMouse_t IN_RecenterMouse;

  typedef void(*IN_Init_t)();
  extern IN_Init_t IN_Init;

  typedef void(*IN_Shutdown_t)();
  extern IN_Shutdown_t IN_Shutdown;

  typedef void(*Touch_Item_t)(gentity_s* ent, gentity_s* other, int touched);
  extern Touch_Item_t Touch_Item;

  typedef void(*Add_Ammo_t)(gentity_s* ent, unsigned int weaponIndex, unsigned char weaponModel, int count, int fillClip);
  extern Add_Ammo_t Add_Ammo;

  typedef void(*ClientUserinfoChanged_t)(int clientNum);
  extern ClientUserinfoChanged_t ClientUserinfoChanged;

  typedef void(*player_die_t)(gentity_s* self, const gentity_s* inflictor, gentity_s* attacker, int damage, int meansOfDeath, int iWeapon, const float* vDir, const hitLocation_t hitLoc, int psTimeOffset);
  extern player_die_t player_die;

  typedef float(*Vec3Normalize_t)(float* v);
  extern Vec3Normalize_t Vec3Normalize;

  typedef float(*Vec2Normalize_t)(float* v);
  extern Vec2Normalize_t Vec2Normalize;

  typedef float(*Vec3NormalizeTo_t)(const float* v, float* out);
  extern Vec3NormalizeTo_t Vec3NormalizeTo;

  typedef void(*I_strncpyz_t)(char* dest, const char* src, int destsize);
  extern I_strncpyz_t I_strncpyz;

  typedef int(*I_stricmp_t)(const char* s0, const char* s1);
  extern I_stricmp_t I_stricmp;

  typedef char*(*I_strlwr_t)(char* s);
  extern I_strlwr_t I_strlwr;

  typedef char*(*I_CleanStr_t)(char* string);
  extern I_CleanStr_t I_CleanStr;

  typedef bool(*I_isdigit_t)(int c);
  extern I_isdigit_t I_isdigit;

  typedef void(*XNAddrToString_t)(const XNADDR* xnaddr, char* str);
  extern XNAddrToString_t XNAddrToString;

  typedef int(*Voice_IncomingVoiceData_t)(const SessionData* session, int clientNum, unsigned char* data, int size);
  extern Voice_IncomingVoiceData_t Voice_IncomingVoiceData;

  typedef bool(*Voice_IsClientTalking_t)(int clientNum);
  extern Voice_IsClientTalking_t Voice_IsClientTalking;

  typedef void(*LargeLocalConstruct_t)(void* largeLocal, int size);
  extern LargeLocalConstruct_t LargeLocalConstruct;

  typedef void(*LargeLocalReset_t)();
  extern LargeLocalReset_t LargeLocalReset;

  typedef StructuredDataDef*(*StructuredDataDef_GetAsset_t)(const char* filename, unsigned int maxSize);
  extern StructuredDataDef_GetAsset_t StructuredDataDef_GetAsset;

  typedef void(*StringTable_GetAsset_FastFile_t)(const char* filename, const StringTable** tablePtr);
  extern StringTable_GetAsset_FastFile_t StringTable_GetAsset_FastFile;

  typedef const char*(*StringTable_Lookup_t)(const StringTable* table, const int comparisonColumn, const char* value, const int valueColumn);
  extern StringTable_Lookup_t StringTable_Lookup;

  typedef int(*StringTable_HashString_t)(const char* string);
  extern StringTable_HashString_t StringTable_HashString;

  typedef int(*StringTable_LookupRowNumForValue_t)(const StringTable* table, int comparisonColumn, const char* value);
  extern StringTable_LookupRowNumForValue_t StringTable_LookupRowNumForValue;

  typedef const char*(*StringTable_GetColumnValueForRow_t)(const StringTable*, int row, int column);
  extern StringTable_GetColumnValueForRow_t StringTable_GetColumnValueForRow;

  // The game's longjmp() never returns. GCC can carry this through the
  // function pointer type, which it needs to see that our noreturn stub
  // (Exception::LongJmp_Internal_Stub()) doesn't return either.
  //
#ifdef __GNUC__
  typedef void(*longjmp_internal_t)(jmp_buf env, int status) __attribute__((noreturn));
#else
  typedef void(*longjmp_internal_t)(jmp_buf env, int status);
#endif
  extern longjmp_internal_t longjmp_internal;

  constexpr std::size_t STATIC_MAX_LOCAL_CLIENTS = 1;
  constexpr std::size_t MAX_LOCAL_CLIENTS = 1;
  constexpr std::size_t MAX_CLIENTS = 18;

  constexpr auto MAX_CMD_BUFFER = 0x10000;
  constexpr auto MAX_CMD_LINE = 0x1000;
  constexpr auto CMD_MAX_NESTING = 8;
  extern CmdArgs* cmd_args;
  extern CmdArgs* sv_cmd_args;

  extern cmd_function_s** cmd_functions;

  extern float* cgameFOVSensitivityScale;

  extern UiContext* uiContext;
  extern UiContext* cgDC;

  extern int* arenaCount;
  extern mapArena_t* arenas;

  extern int* gameTypeCount;
  extern gameTypeName_t* gameTypes;

  extern bool* g_lobbyCreateInProgress;
  extern PartyData* g_lobbyData;
  extern PartyData* g_partyData;

  extern SessionData* g_serverSession;

  extern int* numIP;
  extern netIP_t* localIP;

  extern netadr_t* connectedHost;
  extern SOCKET* ip_socket;

  extern SafeArea* safeArea;

  extern SpawnVar* spawnVars;
  extern MapEnts** marMapEntsPtr;
  extern clipMap_t* cm;

  extern IDirect3D9** d3d9;
  extern IDirect3DDevice9** dx_ptr;

  extern mapname_t* mapnames;

  extern char*** varXString;
  extern TracerDef*** varTracerDefPtr;
  extern XModel*** varXModelPtr;
  extern XModel** varXModel;
  extern const char** varConstChar;
  extern Material*** varMaterialHandle;
  extern FxEffectDef*** varFxEffectDefHandle;
  extern PhysCollmap*** varPhysCollmapPtr;
  extern PhysPreset*** varPhysPresetPtr;
  extern snd_alias_list_t*** varsnd_alias_list_name;
  extern MaterialVertexShader** varMaterialVertexShader;

  extern visField_t* visionDefFields;

  // Parse the token into the field of settings that visionDefFields
  // describes at fieldNum. Return true if the token holds a value of the
  // field's type.
  //
  // Note that x64 inlines this into LoadVisionFile(), so we reimplement it
  // from the x86 game.
  //
  bool ApplyTokenToField(unsigned int fieldNum, const char* token, visionSetVars_t* settings);

  extern infoParm_t* infoParams;

  extern GfxScene* scene;

  extern int* g_console_field_width;
  extern float* g_console_char_height;

  extern sharedUiInfo_t* sharedUiInfo;
  extern ScreenPlacement* scrPlaceFull;
  extern ScreenPlacement* scrPlaceFullUnsafe;
  extern ScreenPlacement* scrPlaceView;

  extern cg_s* cgArray;
  extern cgs_t* cgsArray;

  extern PlayerKeyState* playerKeys;
  extern kbutton_t* playersKb;
  extern AimAssistGlobals* aaGlobArray;
  extern infoParm_t* infoParms;

  constexpr auto KEY_NAME_COUNT = 95;
  constexpr auto LOCALIZED_KEY_NAME_COUNT = 95;
  extern keyname_t* keyNames;
  extern keyname_t* localizedKeyNames;

  constexpr auto KEY_BINDING_COMMAND_COUNT = 78;
  extern const char** keyBindingCommands;
  extern int keyBindingCommandCount;

  constexpr auto AIM_ASSIST_GRAPH_COUNT = 4u;
  extern GraphFloat* aaInputGraph;

  extern const char* MY_CMDS;

  constexpr auto MAX_MODELS = 512;
  extern XModel** cached_models;

  extern float (*CorrectSolidDeltas)[26][3];

  extern level_locals_t* level;

  extern float (*penetrationDepthTable)[PENETRATE_TYPE_COUNT][SURF_TYPE_COUNT];

  extern char** com_consoleLines;
  extern int* com_numConsoleLines;

  extern WinMouseVars_t* s_wmv;

  extern int* window_center_x;
  extern int* window_center_y;

  extern DeferredQueue* deferredQueue;

  extern int* g_waitingForKey;

  extern Game::cgMedia_t* cgMedia;

  // The team balance of the party, formatted as "(axis:allies)".
  //
  extern char* partyTeamCounts;

  // The number of free DObj handles out of DOBJ_HANDLE_COUNT.
  //
  constexpr int DOBJ_HANDLE_COUNT = 0x800;
  extern int* dobjFreeCount;

  extern unsigned long* g_dwTlsIndex;

  extern bgs_t* level_bgs;

  constexpr std::size_t PLAYER_CARD_UI_STRING_COUNT = 18;
  extern unsigned int* playerCardUIStringIndex;
  extern char (*playerCardUIStringBuf)[PLAYER_CARD_UI_STRING_COUNT][38];

  extern uiInfo_s* uiInfoArray;

  extern GamerSettingState* gamerSettings;

  extern unsigned char** g_largeLocalBuf;
  extern int* g_largeLocalPos;
  extern int* g_largeLocalRightPos;

  extern char** ui_arenaInfos;
  extern int* ui_numArenas;
  extern int* ui_arenaBufPos;

  extern bool* s_havePlaylists;

  extern huffman_t* msgHuff;

  extern FxMarksSystem* fx_marksSystemPool;

  constexpr auto MAX_MSGLEN = 0x20000;

  ScreenPlacement* ScrPlace_GetFullPlacement();
  ScreenPlacement* ScrPlace_GetUnsafeFullPlacement();

  void UI_FilterStringForButtonAnimation(char* str, unsigned int strMaxSize);

  typedef void(*Menu_SetNextCursorItem_t)(UiContext* ctx, menuDef_t* currentMenu, int unk);
  extern Menu_SetNextCursorItem_t Menu_SetNextCursorItem;
  typedef void(*Menu_SetPrevCursorItem_t)(UiContext* ctx, menuDef_t* currentMenu, int unk);
  extern Menu_SetPrevCursorItem_t Menu_SetPrevCursorItem;
  const char* TableLookup(StringTable* stringtable, int row, int column);
  const char* UI_LocalizeGameType(const char* gameType);

  void ShowMessageBox(const std::string& message, const std::string& title);

  unsigned int R_HashString(const char* string);
  unsigned int R_HashString(const char* string, size_t maxLen);
  typedef void(*R_SetSunFromDvars_t)(sunflare_t* sun);
  extern R_SetSunFromDvars_t R_SetSunFromDvars;

  typedef int(*Com_LoadDvarsFromBuffer_t)(const char* const* dvarNames, unsigned int numDvars, const char* buffer, const char* debugFilename);
  extern Com_LoadDvarsFromBuffer_t Com_LoadDvarsFromBuffer;

  // The names of the sun dvars, in the order the sun files list them.
  //
  extern const char* const* r_sunDvarNames;
  constexpr unsigned int R_SUN_DVAR_COUNT = 21;

  // Set the sun dvars from the map's sun file (sun/<mapname>.sun) and then
  // the sun from them. Print a warning if there is no such file.
  //
  // Note that x64 inlines this function into the r_loadSun command and
  // compiles out the warning there.
  //
  void R_LoadSunThroughDvars(const char* mapname, sunflare_t* sun);

  // Press or release the button for the key number and time that are the
  // first and second arguments of the current command, the way the key code
  // runs a command bound to a key.
  //
  // Note that on x64 the key code passes the key number and time of its own
  // buttons to these functions directly, so they don't read them from the
  // command. Here we read them and pass them on, which is what lets
  // Components::Bindings run such a command the x86 way.
  //
  void IN_KeyDown(kbutton_t* button);
  void IN_KeyUp(kbutton_t* button);

  void Load_IndexBuffer(void* data, IDirect3DIndexBuffer9** storeHere, int count);

  typedef void(*Image_Setup_t)(GfxImage* image, unsigned int width, unsigned int height, unsigned int depth, unsigned int flags, _D3DFORMAT format);
  extern Image_Setup_t Image_Setup;

  void Vec2UnpackTexCoords(const PackedTexCoords in, vec2_t* out);
  void MatrixVecMultiply(const float(&mulMat)[3][3], const vec3_t& mulVec, vec3_t& solution);
  void QuatRot(vec3_t* vec, const vec4_t* quat);
  void QuatMultiply(const vec4_t* q1, const vec4_t* q2, vec4_t* res);

  // Draw a debug line or string in the world as the first local client
  // sees it. R_AddDebugBounds() draws the edges of the bounds instead,
  // rotated by quat if there is one.
  //
  // Note that on x86 these add to the debug lines and strings that the
  // renderer draws along with the scene, which x64 compiles out. So we draw
  // them ourselves with the 2D commands of the frame, projected through the
  // client's refdef. This means they draw over the scene rather than in it,
  // which is a bit of a cheat but good enough for debugging. It also means
  // they may only be called where the frame's 2D commands are added, such
  // as the renderer pipeline of Components::Scheduler.
  //
  void R_AddDebugLine(const float* color, const float* start, const float* end);
  void R_AddDebugString(const float* color, const float* pos, float scale, const char* text);
  void R_AddDebugBounds(const float* color, const Bounds* b);
  void R_AddDebugBounds(const float* color, const Bounds* b, const float(*quat)[4]);

  void SortWorldSurfaces(GfxWorld* world);

  typedef Glyph*(*R_GetCharacterGlyph_t)(Font_s* font, unsigned int letter);
  extern R_GetCharacterGlyph_t R_GetCharacterGlyph;
  typedef void(*RB_DrawChar_t)(Material* material, float x, float y, float w, float h, float sinAngle, float cosAngle, Glyph* glyph, unsigned int color);
  extern RB_DrawChar_t RB_DrawChar;
  typedef void(*RB_DrawStretchPicRotate_t)(Material* material, float x, float y, float w, float h, float s0, float t0, float s1, float t1, float sinAngle, float cosAngle, unsigned int color);
  extern RB_DrawStretchPicRotate_t RB_DrawStretchPicRotate;

  // Draw count lines, each a pair of vertices, width pixels wide. Note that
  // x64 drops the depth test argument of x86 and always draws with
  // rgp_lineMaterial.
  //
  typedef void(*RB_DrawLines3D_t)(int count, int width, const GfxPointVertex* verts);
  extern RB_DrawLines3D_t RB_DrawLines3D;
  typedef void(*RB_DrawTextInSpace_t)(const char* text, Font_s* font, const float* org, const float* xPixelStep, const float* yPixelStep, unsigned int color);
  extern RB_DrawTextInSpace_t RB_DrawTextInSpace;
  typedef void(*RB_EndTessSurface_t)();
  extern RB_EndTessSurface_t RB_EndTessSurface;
  typedef void(*R_Set3D_t)(GfxCmdBufSourceState* source);
  extern R_Set3D_t R_Set3D;

  extern GfxCmdBufSourceState* gfxCmdBufSourceState;
  extern unsigned int* tessVertexCount;

  // The renderer's line materials ($line and $line_nodepth) and the font of
  // the backend's debug strings. x64 keeps loading all three but only uses
  // $line.
  //
  extern Material** rgp_lineMaterial;
  extern Material** rgp_lineMaterialNoDepth;
  extern Font_s** backEnd_debugFont;

  // The pulse effect of DrawText2D(). The letters type in one after another
  // with a random letter at the end, and later decay away at random times.
  //
  // Note that x64 inlines these into DrawText2D(), so we reimplement them
  // from the x86 game.
  //
  bool SetupPulseFXVars(const char* text, int maxLength, int fxBirthTime, int fxLetterTime, int fxDecayStartTime, int fxDecayDuration, bool* resultDrawRandChar, int* resultRandSeed, int* resultMaxLength, bool* resultDecaying, int* resultDecayTimeElapsed);
  void GetDecayingLetterInfo(unsigned int letter, int* randSeed, int decayTimeElapsed, int fxBirthTime, int fxDecayDuration, unsigned char alpha, bool* resultSkipDrawing, char* resultAlpha, unsigned int* resultLetter, bool* resultDrawExtraFxChar);
  char ModulateByteColors(char colorA, char colorB);

  float GraphGetValueFromFraction(int knotCount, const float(*knots)[2], float fraction);
  float GraphFloat_GetValue(const GraphFloat* graph, const float fraction);

  // Copy the translation of the reference into token, which has room for
  // 1024 characters, and return true. If there is no translation, copy the
  // reference marked as unlocalized instead, or return false without
  // copying anything if errType is LOCMSG_NOERR.
  //
  // Note that x64 inlines this function into SEH_LocalizeTextMessage().
  //
  int SEH_GetLocalizedTokenReference(char* token, const char* reference, const char* messageType, msgLocErrType_t errType);

  void I_strncpyz_s(char* dest, std::size_t destsize, const char* src, std::size_t count);
  void I_strcpy(char* dest, std::size_t destsize, const char* src);

  // Return the address as text in a static buffer. This is our version of
  // the x86 function, which x64 compiles out.
  //
  // Note that we print the port of an IP address unsigned, as x86 does once
  // Components::Network has patched it.
  //
  const char* NET_AdrToString(netadr_t a);
}
