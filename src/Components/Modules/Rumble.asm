EXTERN Rumble_PlayNoteMappedRumbleAliases:PROC
EXTERN Rumble_MeleeRumble_Hook:PROC

.data

Rumble_PlayNoteMappedSoundAliases_Return DQ 1400C7BD0h
Rumble_MeleeRumble_Return                DQ 1401894C6h

.code

Rumble_PlayNoteMappedSoundAliases_Stub PROC FRAME
  push        qword ptr [Rumble_PlayNoteMappedSoundAliases_Return]
  push        rax
 .pushreg     rax
  push        rcx
 .pushreg     rcx
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         r8,  rdi
  mov         rdx, rcx
  mov         ecx, ebp
  call        Rumble_PlayNoteMappedRumbleAliases

  add         rsp, 28h
  pop         rcx
  pop         rax
  lea         rsp, [rsp+8]

  mov         rax, [rdi+30h]
  cmp         word ptr [rax], 0

  mov         rdx, 1400C7BD0h
  jmp         rdx
Rumble_PlayNoteMappedSoundAliases_Stub ENDP

Rumble_MeleeRumble_Stub PROC FRAME
  push        qword ptr [Rumble_MeleeRumble_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rdx, r15
  mov         rcx, rbx
  call        Rumble_MeleeRumble_Hook

  add         rsp, 30h

  cmp         qword ptr [rbx+158h], 0

  mov         rax, 1401894C6h
  jmp         rax
Rumble_MeleeRumble_Stub ENDP

END
