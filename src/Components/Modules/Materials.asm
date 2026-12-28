option casemap:none

EXTERN Materials_WriteDeathMessageIcon:PROC
EXTERN Materials_ReportMissingTexture:PROC

.data

Materials_FindTexture_Skip DQ 14006B915h

.code

Materials_FindTextureStub PROC
  mov         eax, [rdi+8]
  movaps      xmm6, xmmword ptr [r14]

  mov         rcx, [r14+8]
  mov         rcx, [rcx+120h]
  movzx       edx, byte ptr [rcx+50h]
  shl         rdx, 4
  mov         r8,  [rcx+60h]
  add         rdx, r8

search:
  cmp         rbx, rdx
  jae         wrap
  cmp         [rbx], eax
  je          found
  add         rbx, 10h
  jmp         search

wrap:
  test        r8, r8
  jz          Materials_MissingTextureStub
  mov         rbx, r8
  xor         r8d, r8d
  jmp         search

found:
  mov         rax, 14006B7E8h
  jmp         rax
Materials_FindTextureStub ENDP

Materials_MissingTextureStub PROC FRAME
  push        qword ptr [Materials_FindTexture_Skip]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rbx, [rcx+60h]
  mov         edx, eax
  call        Materials_ReportMissingTexture
  add         rsp, 30h

  mov         rax, 14006B915h
  jmp         rax
Materials_MissingTextureStub ENDP

Materials_ImageVersionCheck PROC
  movzx       eax, byte ptr [rbp-16h]
  cmp         eax, 8
  je          versionOk
  cmp         eax, 9
  je          versionOk

  mov         rax, 14006A1D6h
  jmp         rax

versionOk:
  mov         rax, 14006A1FEh
  jmp         rax
Materials_ImageVersionCheck ENDP

Materials_DeathMessageStub PROC FRAME
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  lea         rcx, [rsp+70h]
  mov         edx, ebx
  mov         r8,  rax
  call        Materials_WriteDeathMessageIcon

  add         rsp, 28h

  mov         edx, eax
  movzx       ecx, byte ptr [rdi]
  ret
Materials_DeathMessageStub ENDP

END
