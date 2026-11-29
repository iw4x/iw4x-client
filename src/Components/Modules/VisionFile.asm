EXTERN VisionFile_LoadVisionSettingsFromBuffer:PROC

.data

VisionFile_LoadVisionSettingsFromBuffer_Return DQ 1400BFEEBh

.code

VisionFile_LoadVisionSettingsFromBuffer_Stub PROC FRAME
  push        qword ptr [VisionFile_LoadVisionSettingsFromBuffer_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         r8,  r15
  lea         rdx, [rbp-9]
  mov         rcx, rbx
  call        VisionFile_LoadVisionSettingsFromBuffer
  add         rsp, 30h

  mov         rax, 1400BFEEBh
  jmp         rax
VisionFile_LoadVisionSettingsFromBuffer_Stub ENDP

END
