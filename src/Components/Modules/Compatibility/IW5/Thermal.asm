EXTERN Thermal_SelectMaterial:PROC

.data

Thermal_SelectMaterial_Return DQ 1400205C1h

.code

Thermal_SelectMaterial_Stub PROC FRAME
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
  sub         rsp, 80h
 .allocstack  80h
 .endprolog

  test        r15b, r15b
  jz          Thermal_SelectMaterial_Ordinary

  movdqu      xmmword ptr [rsp+20h], xmm0
  movdqu      xmmword ptr [rsp+30h], xmm1
  movdqu      xmmword ptr [rsp+40h], xmm2
  movdqu      xmmword ptr [rsp+50h], xmm3
  movdqu      xmmword ptr [rsp+60h], xmm4
  movdqu      xmmword ptr [rsp+70h], xmm5

  mov         rcx, r10
  mov         edx, esi
  call        Thermal_SelectMaterial

  movdqu      xmm0, xmmword ptr [rsp+20h]
  movdqu      xmm1, xmmword ptr [rsp+30h]
  movdqu      xmm2, xmmword ptr [rsp+40h]
  movdqu      xmm3, xmmword ptr [rsp+50h]
  movdqu      xmm4, xmmword ptr [rsp+60h]
  movdqu      xmm5, xmmword ptr [rsp+70h]

  mov         qword ptr [rsp+88h], rax

Thermal_SelectMaterial_Ordinary:
  add         rsp, 80h
  pop         r11
  pop         r10
  pop         r9
  pop         r8
  pop         rdx
  pop         rcx

  mov         rcx, r10
  jmp         qword ptr [Thermal_SelectMaterial_Return]
Thermal_SelectMaterial_Stub ENDP

END
