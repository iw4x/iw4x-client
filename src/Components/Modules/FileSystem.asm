option casemap:none

EXTERN FileSystem_RegisterFolders:PROC
EXTERN FileSystem_VidRestarted:BYTE

.data

FileSystem_StartupReturn DQ 140277073h

.code

FileSystem_StartupStub PROC FRAME
  push        qword ptr [FileSystem_StartupReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  call        FileSystem_RegisterFolders
  add         rsp, 30h

  mov         rax, 146642A08h
  mov         rax, [rax]

  mov         rcx, 140277073h
  jmp         rcx
FileSystem_StartupStub ENDP

FileSystem_VidRestartedStub PROC
  cmp         byte ptr [FileSystem_VidRestarted], 0
  jnz         done

  mov         r11, 140C5AE68h
  cmp         dword ptr [r11], 0

done:
  ret
FileSystem_VidRestartedStub ENDP

END
