option casemap:none

EXTERN Bots_BotAiAction:PROC

.data

Bots_SV_BotUserMoveReturn DQ 14023BC46h

.code

Bots_SV_BotUserMoveStub PROC FRAME
  push        qword ptr [Bots_SV_BotUserMoveReturn]
  push        rcx
 .pushreg     rcx
  sub         rsp, 20h
 .allocstack  20h
 .endprolog

  lea         rcx, [rsi-212B8h]
  call        Bots_BotAiAction

  add         rsp, 20h
  pop         rcx
  lea         rsp, [rsp+8]

  test        al, al
  jnz         handled

  xor         eax,  eax
  xorps       xmm0, xmm0

  mov         rdx, 14023BC46h
  jmp         rdx

handled:
  mov         rax, 14023BE5Dh
  jmp         rax
Bots_SV_BotUserMoveStub ENDP

END
