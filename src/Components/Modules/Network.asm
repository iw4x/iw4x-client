option casemap:none

EXTERN Network_CL_HandleCommand:PROC

.data

Network_CL_HandleCommandReturn DQ 1400F9E13h

.code

Network_CL_HandleCommandStub PROC FRAME
  push        qword ptr [Network_CL_HandleCommandReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, rdi
  mov         rdx, rsi
  mov         r8,  r12
  call        Network_CL_HandleCommand
  add         rsp, 30h

  test        al, al
  jz          unhandled

  mov         rax, 1400F96F3h
  jmp         rax

unhandled:
  mov         rdx, 140377D00h
  mov         rax, 1400F9E13h
  jmp         rax
Network_CL_HandleCommandStub ENDP

END
