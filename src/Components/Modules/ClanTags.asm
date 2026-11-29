option casemap:none

EXTERN ClanTags_ClientUserinfoChanged:PROC
EXTERN ClanTags_GetClanTagWithName:PROC

.data

ClanTags_DrawPlayerNameOnScoreboardReturn DQ 1400E3DC1h

.code

ClanTags_ClientUserinfoChanged_Stub PROC FRAME
  push        rcx
 .pushreg     rcx
  push        rdx
 .pushreg     rdx
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         edx, ebx
  call        ClanTags_ClientUserinfoChanged

  add         rsp, 28h
  pop         rdx
  pop         rcx

  mov         rax, 14028AF50h
  jmp         rax
ClanTags_ClientUserinfoChanged_Stub ENDP

ClanTags_ClientConnectUserinfo_Stub PROC FRAME
  push        rcx
 .pushreg     rcx
  push        rdx
 .pushreg     rdx
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         edx, r12d
  call        ClanTags_ClientUserinfoChanged

  add         rsp, 28h
  pop         rdx
  pop         rcx

  mov         rax, 14028AF50h
  jmp         rax
ClanTags_ClientConnectUserinfo_Stub ENDP

ClanTags_DrawPlayerNameOnScoreboard PROC FRAME
  push        qword ptr [ClanTags_DrawPlayerNameOnScoreboardReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         ecx, [r15]
  lea         rdx, [rbx+0Ch]
  call        ClanTags_GetClanTagWithName

  add         rsp, 30h

  mov         rdx, rax
  mov         rax, 1400E3DC1h
  jmp         rax
ClanTags_DrawPlayerNameOnScoreboard ENDP

END
