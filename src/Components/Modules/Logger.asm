option casemap:none

EXTERN Logger_RedirectOSPath:PROC

.data

Logger_BuildOSPath_Return DQ 140273B20h

.code

Logger_BuildOSPath_Stub PROC FRAME
  push        qword ptr [Logger_BuildOSPath_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, r13
  mov         rdx, r12
  call        Logger_RedirectOSPath
  add         rsp, 30h

  mov         rcx, rbx
  mov         rdx, r12
  mov         r8,  r13
  mov         r9,  r14
  mov         rsi, 0FFFFFFFFFFFFFFFFh

  mov         rax, 140273B20h
  jmp         rax
Logger_BuildOSPath_Stub ENDP

END
