option casemap:none

EXTERN IW3_Sound_SetStreamRate:PROC
EXTERN IW3_Sound_SetLoadedRatio:PROC

.code

IW3_Sound_StreamStartStub PROC
  sub         rsp, 20h
  mov         ecx, r13d
  mov         edx, eax
  call        IW3_Sound_SetStreamRate
  add         rsp, 20h

  push        rax
  mov         rax, 1402C2B82h
  xchg        rax, [rsp]
  ret
IW3_Sound_StreamStartStub ENDP

IW3_Sound_LoadedStartStub PROC
  sub         rsp, 20h
  mov         rcx, rbx
  movaps      xmm1, xmm8
  mov         r8, r13
  mov         r9d, ebp
  call        IW3_Sound_SetLoadedRatio
  add         rsp, 20h

  push        rax
  mov         rax, 1402C39A4h
  xchg        rax, [rsp]
  ret
IW3_Sound_LoadedStartStub ENDP

END
