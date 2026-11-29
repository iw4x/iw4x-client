EXTERN Threading_SVFrameWaitFunc:PROC
EXTERN Threading_ComFrameWait:PROC

.data

Threading_SVFrameWaitReturn DQ 14023AA9Bh
Threading_ComFrameWaitReturn DQ 1401F4082h

.code

Threading_SVFrameWaitStub PROC FRAME
  push        qword ptr [Threading_SVFrameWaitReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  call        Threading_SVFrameWaitFunc
  add         rsp, 30h

  mov         rax, 141BD7948h
  mov         rax, [rax]

  mov         rcx, 14023AA9Bh
  jmp         rcx
Threading_SVFrameWaitStub ENDP

Threading_ComFrameWaitStub PROC FRAME
  push        qword ptr [Threading_ComFrameWaitReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         ecx, ebx
  call        Threading_ComFrameWait
  add         rsp, 30h

  mov         ecx, eax

  mov         rax, 1401F4082h
  jmp         rax
Threading_ComFrameWaitStub ENDP

END
