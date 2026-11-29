option casemap:none

EXTERN PlayerCommands_Notify:PROC

.data

PlayerCommands_Notify_Return DQ 1401E73DAh

.code

PlayerCommands_Notify_Stub PROC FRAME
  push        qword ptr [PlayerCommands_Notify_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         ecx, r14d
  call        PlayerCommands_Notify
  add         rsp, 30h

  mov         rdi, 1403C9110h

  mov         r11, 1401E73DAh
  jmp         r11
PlayerCommands_Notify_Stub ENDP

END
