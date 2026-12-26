option casemap:none

EXTERN AssetHandler_ShouldOverrideAsset:PROC

.data

AssetHandler_OverrideAssetReturn DQ 14012E988h

.code

AssetHandler_OverrideAssetStub PROC FRAME
  push        qword ptr [AssetHandler_OverrideAssetReturn]
  push        rcx
 .pushreg     rcx
  push        r8
 .pushreg     r8
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         ecx, ebp
  mov         rdx, rbx
  call        AssetHandler_ShouldOverrideAsset

  add         rsp, 28h
  pop         r8
  pop         rcx
  lea         rsp, [rsp+8]

  test        al, al
  jnz         overrideAsset

  mov         rax, 14012E988h
  jmp         rax

overrideAsset:
  mov         rax, 14012E964h
  jmp         rax
AssetHandler_OverrideAssetStub ENDP

END
