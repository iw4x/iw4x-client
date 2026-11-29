EXTERN UIFeeder_Current:DWORD

EXTERN UIFeeder_CheckFeeder:PROC
EXTERN UIFeeder_CheckSelection:PROC

.data

UIFeeder_MouseEnterReturn     DQ 14025E6B8h
UIFeeder_CheckSelectionReturn DQ 14025F61Ch

.code

UIFeeder_MouseEnterStub PROC FRAME
  mov         eax, [rdi+180h]
  mov         dword ptr [UIFeeder_Current], eax

  push        qword ptr [UIFeeder_MouseEnterReturn]
  push        rax
 .pushreg     rax
  sub         rsp, 20h
 .allocstack  20h
 .endprolog

  call        UIFeeder_CheckFeeder
  add         rsp, 20h
  mov         ecx, eax
  pop         rax
  lea         rsp, [rsp+8]

  test        cl, cl
  jnz         continue

  mov         [rdi+rsi*4+184h], ebp

continue:
  mov         rcx, 14025E6B8h
  jmp         rcx
UIFeeder_MouseEnterStub ENDP

UIFeeder_PlaySoundStub PROC FRAME
  mov         eax, [rdi+180h]
  mov         dword ptr [UIFeeder_Current], eax

  push        rcx
 .pushreg     rcx
  push        rdx
 .pushreg     rdx
  push        r8
 .pushreg     r8
  sub         rsp, 20h
 .allocstack  20h
 .endprolog

  call        UIFeeder_CheckFeeder
  add         rsp, 20h
  pop         r8
  pop         rdx
  pop         rcx

  test        al, al
  jnz         skip

  mov         rax, 140245250h
  jmp         rax

skip:
  ret
UIFeeder_PlaySoundStub ENDP

UIFeeder_CheckSelectionStub PROC FRAME
  cvttss2si   eax, dword ptr [rsi+180h]

  push        qword ptr [UIFeeder_CheckSelectionReturn]
  push        rax
 .pushreg     rax
  sub         rsp, 20h
 .allocstack  20h
 .endprolog

  mov         ecx, eax
  call        UIFeeder_CheckSelection
  add         rsp, 20h
  mov         ecx, eax
  pop         rax
  lea         rsp, [rsp+8]

  test        ecx, ecx
  jz          unselected

  mov         rcx, 14025F61Ch
  jmp         rcx

unselected:
  mov         rcx, 14025F651h
  jmp         rcx
UIFeeder_CheckSelectionStub ENDP

END
