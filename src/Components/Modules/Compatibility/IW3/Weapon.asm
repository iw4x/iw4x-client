option casemap:none

EXTERN IW3_Weapon_SuppressesMissileFire:PROC
EXTERN IW3_Weapon_SkipsStick:PROC
EXTERN IW3_Weapon_CrosshairOffset:PROC
EXTERN IW3_Weapon_IgnoresTurretUseHeight:PROC

.code

IW3_Weapon_GrenadeFireStub PROC
  test        rdi, rdi
  jz          skip

  cmp         dword ptr [rsi+56Ch], 0
  je          notify

  sub         rsp, 20h
  mov         ecx, r12d
  call        IW3_Weapon_SuppressesMissileFire
  add         rsp, 20h
  test        al, al
  jnz         skip

notify:
  push        rax
  mov         rax, 140170F7Dh
  xchg        rax, [rsp]
  ret

skip:
  push        rax
  mov         rax, 140170FBAh
  xchg        rax, [rsp]
  ret
IW3_Weapon_GrenadeFireStub ENDP

IW3_Weapon_RocketFireStub PROC
  sub         rsp, 20h
  mov         ecx, r12d
  call        IW3_Weapon_SuppressesMissileFire
  add         rsp, 20h
  test        al, al
  jnz         skip

  mov         ecx, r12d
  mov         rax, 14009CA10h
  call        rax

  push        rax
  mov         rax, 14017164Eh
  xchg        rax, [rsp]
  ret

skip:
  push        rax
  mov         rax, 140171673h
  xchg        rax, [rsp]
  ret
IW3_Weapon_RocketFireStub ENDP

IW3_Weapon_StickinessStub PROC
  sub         rsp, 20h
  mov         rcx, r15
  mov         edx, eax
  call        IW3_Weapon_SkipsStick
  add         rsp, 20h
  test        al, al
  jnz         skip

  mov         ecx, [r15+5B0h]

  push        rax
  mov         rax, 14016F7CDh
  xchg        rax, [rsp]
  ret

skip:
  push        rax
  mov         rax, 14016F80Ch
  xchg        rax, [rsp]
  ret
IW3_Weapon_StickinessStub ENDP

IW3_Weapon_TurretUseHeightStub PROC
  sub         rsp, 20h
  mov         rcx, rbx
  call        IW3_Weapon_IgnoresTurretUseHeight
  add         rsp, 20h
  mov         rcx, rbx
  test        al, al
  jnz         usable

  movss       xmm1, dword ptr [rbx+140h]
  mov         rax, 1403E2CE4h
  addss       xmm1, dword ptr [rax]
  movss       xmm0, dword ptr [rdi+140h]
  comiss      xmm0, xmm1
  ja          refuse

usable:
  push        rax
  mov         rax, 14018ECFEh
  xchg        rax, [rsp]
  ret

refuse:
  push        rax
  mov         rax, 14018EE4Bh
  xchg        rax, [rsp]
  ret
IW3_Weapon_TurretUseHeightStub ENDP

IW3_Weapon_CrosshairOffsetStub PROC
  mov         rdx, rbx
  jmp         IW3_Weapon_CrosshairOffset
IW3_Weapon_CrosshairOffsetStub ENDP

END
