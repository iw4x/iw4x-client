option casemap:none

EXTERN WeaponCompat_SuppressesMissileFire:PROC
EXTERN WeaponCompat_SkipsStick:PROC
EXTERN WeaponCompat_CrosshairOffset:PROC

.code

WeaponCompat_GrenadeFireStub PROC
  test        rdi, rdi
  jz          skip

  cmp         dword ptr [rsi+56Ch], 0
  je          notify

  sub         rsp, 20h
  mov         ecx, r12d
  call        WeaponCompat_SuppressesMissileFire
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
WeaponCompat_GrenadeFireStub ENDP

WeaponCompat_RocketFireStub PROC
  sub         rsp, 20h
  mov         ecx, r12d
  call        WeaponCompat_SuppressesMissileFire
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
WeaponCompat_RocketFireStub ENDP

WeaponCompat_StickinessStub PROC
  sub         rsp, 20h
  mov         rcx, r15
  mov         edx, eax
  call        WeaponCompat_SkipsStick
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
WeaponCompat_StickinessStub ENDP

WeaponCompat_CrosshairOffsetStub PROC
  mov         rdx, rbx
  jmp         WeaponCompat_CrosshairOffset
WeaponCompat_CrosshairOffsetStub ENDP

END
