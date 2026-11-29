option casemap:none

EXTERN UIScript_RunMenuScript:PROC

.data

UIScript_RunMenuScriptReturn DQ 140270565h

.code

UIScript_RunMenuScriptStub PROC FRAME
  push        qword ptr [UIScript_RunMenuScriptReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  lea         rcx, [rbp+30h]
  mov         rdx, rbx
  call        UIScript_RunMenuScript
  add         rsp, 30h

  test        al, al
  jz          continue

  mov         rax, 140270565h
  jmp         rax

continue:
  mov         [rsp+0D60h], rsi
  mov         rax, 1402703EFh
  jmp         rax
UIScript_RunMenuScriptStub ENDP

END
