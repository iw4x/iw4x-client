option casemap:none

EXTERN Bindings_KeyUp:PROC

.data

Bindings_KeyUpReturn DQ 1400EEA32h

.code

Bindings_KeyUpStub PROC FRAME
  cmp         eax, 41h
  jge         ours

  mov         r11, 1400EEA1Ah
  jmp         r11

ours:
  push        qword ptr [Bindings_KeyUpReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         r8d, ebx
  mov         edx, eax
  mov         ecx, edi
  call        Bindings_KeyUp
  add         rsp, 30h

  mov         rax, 1406CCB70h
  mov         rdx, qword ptr [rax]

  mov         r11, 1400EEA32h
  jmp         r11
Bindings_KeyUpStub ENDP

END
