option casemap:none

EXTERN Dedicated_Com_ClampMsec:PROC

.data

Dedicated_Com_ClampMsec_Return DQ 1401F4082h

.code

Dedicated_Com_ClampMsec_Stub PROC FRAME
  push        qword ptr [Dedicated_Com_ClampMsec_Return]
  push        rax
 .pushreg     rax
  push        rcx
 .pushreg     rcx
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  call        Dedicated_Com_ClampMsec

  add         rsp, 28h
  pop         rcx
  pop         rax
  lea         rsp, [rsp+8]

  mov         rdx, 141BD7958h
  mov         [rdx], eax

  mov         rdx, 1401F4082h
  jmp         rdx
Dedicated_Com_ClampMsec_Stub ENDP

END
