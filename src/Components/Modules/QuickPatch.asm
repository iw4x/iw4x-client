EXTERN QuickPatch_SetAspectRatio:PROC
EXTERN QuickPatch_SetAutoAspectRatio:PROC
EXTERN QuickPatch_CL_KeyEvent_OnEscape:PROC

.data

QuickPatch_SetAspectRatio_Return            DQ 140031F42h
QuickPatch_CL_KeyEvent_ConsoleEscape_Return DQ 1400EEADDh

.code

QuickPatch_SetAspectRatio_Stub PROC FRAME
  cmp         edx, 1
  je          wide

  cmp         edx, 2
  je          custom

  mov         rax, 140031E96h
  jmp         rax

wide:
  mov         rax, 140031F1Ch
  jmp         rax

custom:
  push        qword ptr [QuickPatch_SetAspectRatio_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  call        QuickPatch_SetAspectRatio
  add         rsp, 30h

  mov         dl, 1

  mov         rax, 140031F42h
  jmp         rax
QuickPatch_SetAspectRatio_Stub ENDP

; eax is "auto"'s n = round(16 * height / width). Below 9 goes to
; QuickPatch::SetAutoAspectRatio, whose result the game expects in dl;
; 9, 10 and 11 and up go on to stock's 16:9, 16:10 and 4:3.
QuickPatch_SetAutoAspectRatio_Stub PROC FRAME
  cmp         eax, 9
  jl          wider

  cmp         eax, 10
  je          wide_16_10
  jg          standard

  mov         rax, 140031F1Ch
  jmp         rax

wide_16_10:
  mov         rax, 140031F06h
  jmp         rax

standard:
  mov         rax, 140031F30h
  jmp         rax

wider:
  push        qword ptr [QuickPatch_SetAspectRatio_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  call        QuickPatch_SetAutoAspectRatio
  add         rsp, 30h

  mov         dl, al

  mov         rax, 140031F42h
  jmp         rax
QuickPatch_SetAutoAspectRatio_Stub ENDP

QuickPatch_CL_KeyEvent_ConsoleEscape_Stub PROC FRAME
  test        dl, 1
  jz          no_console

  push        qword ptr [QuickPatch_CL_KeyEvent_ConsoleEscape_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  call        QuickPatch_CL_KeyEvent_OnEscape
  add         rsp, 30h

  mov         rax, 1400EEADDh
  jmp         rax

no_console:
  test        dl, 10h
  jnz         ui

  mov         rax, 1400EE962h
  jmp         rax

ui:
  mov         rax, 1400EE9C4h
  jmp         rax
QuickPatch_CL_KeyEvent_ConsoleEscape_Stub ENDP

QuickPatch_VehicleFx_PlayerIndexCheck_Stub PROC
  cmp         eax, 18
  jb          valid

  test        r9d, r9d
  ret

valid:
  imul        rdx, rax, 548h
  cmp         r9d, [rdx+r13+109B4Ch]
  ret
QuickPatch_VehicleFx_PlayerIndexCheck_Stub ENDP

QuickPatch_VehicleCl_SetPlayerIndex_UpdateEntity_Stub PROC
  mov         eax, [rdx+158h]
  cmp         eax, 18
  jb          valid
  xor         eax, eax

valid:
  mov         [rbx+r12+6742308h], eax
  ret
QuickPatch_VehicleCl_SetPlayerIndex_UpdateEntity_Stub ENDP

QuickPatch_VehicleCl_SetPlayerIndex_ResetEntity_Stub PROC
  mov         eax, [rbp+158h]
  cmp         eax, 18
  jb          valid
  xor         eax, eax

valid:
  mov         [rsi+38h], eax
  ret
QuickPatch_VehicleCl_SetPlayerIndex_ResetEntity_Stub ENDP

END
