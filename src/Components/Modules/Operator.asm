option casemap:none

EXTERN Operator_SV_GetChallenge:PROC
EXTERN Operator_ArchiveTempBans:PROC
EXTERN Operator_RestoreTempBans:PROC

.data

Operator_SV_GetChallengeReturn DQ 140236C15h
Operator_ArchiveTempBansReturn DQ 1401A2928h
Operator_RestoreTempBansReturn DQ 1401A1B3Eh

.code

Operator_SV_GetChallengeStub PROC FRAME
  push        qword ptr [Operator_SV_GetChallengeReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, r13
  mov         rdx, rdi
  call        Operator_SV_GetChallenge
  add         rsp, 30h
  test        al,  al
  jnz         banned

  mov         rax, 1464EA2BCh
  mov         r11, 140236C15h
  jmp         r11

banned:
  mov         r11, 140236C67h
  jmp         r11
Operator_SV_GetChallengeStub ENDP

Operator_ArchiveTempBansStub PROC FRAME
  push        qword ptr [Operator_ArchiveTempBansReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, rbx
  call        Operator_ArchiveTempBans
  add         rsp, 30h

  mov         r8,  1464FA870h
  mov         r11, 1401A2928h
  jmp         r11
Operator_ArchiveTempBansStub ENDP

Operator_RestoreTempBansStub PROC FRAME
  push        qword ptr [Operator_RestoreTempBansReturn]
  push        rax
 .pushreg     rax
  sub         rsp, 20h
 .allocstack  20h
 .endprolog

  mov         rcx, rdi
  call        Operator_RestoreTempBans
  add         rsp, 20h
  pop         rax
  lea         rsp, [rsp+8]

  mov         r8,  1464FA870h
  mov         r11, 1401A1B3Eh
  jmp         r11
Operator_RestoreTempBansStub ENDP

END
