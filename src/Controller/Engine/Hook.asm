option casemap:none

EXTERN Controller_ShouldUse:PROC
EXTERN Controller_ReadDeltaMovement:PROC
EXTERN Controller_LocalizedKeyNames:PROC

.data

Controller_PlayerUseEntityReturn    DQ 14018BE46h
Controller_ReadDeltaMovement1Return DQ 140203B1Dh
Controller_ReadDeltaMovement2Return DQ 140203C21h

.code

Controller_PlayerUseEntityStub PROC FRAME
  cmp         edx, [rax+10h]
  jl          skip

  push        qword ptr [Controller_PlayerUseEntityReturn]
  push        r8
 .pushreg     r8
  push        r9
 .pushreg     r9
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, rbx
  call        Controller_ShouldUse

  add         rsp, 28h
  pop         r9
  pop         r8
  lea         rsp, [rsp+8]

  test        al, al
  jz          skip

  mov         rax, 14018BE46h
  jmp         rax

skip:
  mov         rax, 14018BE5Fh
  jmp         rax
Controller_PlayerUseEntityStub ENDP

Controller_WriteDeltaMovementStub PROC
  mov         [rsp+50h], r15
  mov         ebx, 2

  movzx       r15d, word ptr [rsi+1Ah]
  movzx       r12d, word ptr [rbp+1Ah]

  mov         rax, 1402045E1h
  jmp         rax
Controller_WriteDeltaMovementStub ENDP

Controller_ReadDeltaMovementStub1 PROC FRAME
  push        qword ptr [Controller_ReadDeltaMovement1Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, rsi
  mov         edx, ebp
  mov         r8,  r14
  mov         r9,  rdi
  call        Controller_ReadDeltaMovement

  add         rsp, 30h

  mov         rax, 140203B1Dh
  jmp         rax
Controller_ReadDeltaMovementStub1 ENDP

Controller_ReadDeltaMovementStub2 PROC FRAME
  push        qword ptr [Controller_ReadDeltaMovement2Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, rsi
  mov         edx, ebp
  mov         r8,  r14
  mov         r9,  rdi
  call        Controller_ReadDeltaMovement

  add         rsp, 30h

  mov         rax, 140203C21h
  jmp         rax
Controller_ReadDeltaMovementStub2 ENDP

Controller_LocalizedKeyNamesStub PROC FRAME
  pushfq
 .allocstack  8
  push        rcx
 .pushreg     rcx
  push        rdx
 .pushreg     rdx
  push        r8
 .pushreg     r8
  push        r9
 .pushreg     r9
  push        r10
 .pushreg     r10
  push        r11
 .pushreg     r11
  sub         rsp, 20h
 .allocstack  20h
 .endprolog

  call        Controller_LocalizedKeyNames

  add         rsp, 20h
  pop         r11
  pop         r10
  pop         r9
  pop         r8
  pop         rdx
  pop         rcx
  popfq
  ret
Controller_LocalizedKeyNamesStub ENDP

END
