option casemap:none

EXTERN CardTitles_GetPlayerCardClientInfo:PROC

.data

CardTitles_GetPlayerCardClientInfoReturn DQ 140250136h

.code

CardTitles_GetPlayerCardClientInfoStub PROC FRAME
  push        qword ptr [CardTitles_GetPlayerCardClientInfoReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         ecx, [rbx+4]
  mov         rdx, rbx
  call        CardTitles_GetPlayerCardClientInfo
  add         rsp, 30h

  mov         [rdi+8], eax

  mov         rax, 140250136h
  jmp         rax
CardTitles_GetPlayerCardClientInfoStub ENDP

END
