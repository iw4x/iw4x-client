EXTERN Saturation_CaptureVision:PROC

.data

Saturation_CaptureVision_Return DQ 1400BF08Dh
Saturation_FilmOne DQ 1403E2A74h

.code

; The client game has just picked the vision to apply (rdx) and is about to
; copy its film settings into the scene. We let the component capture the
; hero saturation and then replay the two instructions the jump replaced.
;
Saturation_CaptureVision_Stub PROC FRAME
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

  movdqu      xmmword ptr [rsp+20h], xmm0
  movdqu      xmmword ptr [rsp+30h], xmm1
  movdqu      xmmword ptr [rsp+40h], xmm2
  movdqu      xmmword ptr [rsp+50h], xmm3
  movdqu      xmmword ptr [rsp+60h], xmm4
  movdqu      xmmword ptr [rsp+70h], xmm5

  mov         rcx, rdx
  call        Saturation_CaptureVision

  movdqu      xmm0, xmmword ptr [rsp+20h]
  movdqu      xmm1, xmmword ptr [rsp+30h]
  movdqu      xmm2, xmmword ptr [rsp+40h]
  movdqu      xmm3, xmmword ptr [rsp+50h]
  movdqu      xmm4, xmmword ptr [rsp+60h]
  movdqu      xmm5, xmmword ptr [rsp+70h]

  add         rsp, 80h
  pop         r11
  pop         r10
  pop         r9
  pop         r8
  pop         rdx
  pop         rcx

  mov         rax, qword ptr [Saturation_FilmOne]
  movss       xmm6, dword ptr [rax]
  movzx       eax, byte ptr [rdx+24h]
  jmp         qword ptr [Saturation_CaptureVision_Return]
Saturation_CaptureVision_Stub ENDP

END
