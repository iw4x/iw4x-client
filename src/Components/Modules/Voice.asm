EXTERN Voice_UI_Mute_player:PROC

.data

Voice_UI_Mute_Player_Return DQ 140270555h

.code

Voice_UI_Mute_Player_Stub PROC FRAME
  push        qword ptr [Voice_UI_Mute_Player_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         edx, edi
  mov         ecx, eax
  call        Voice_UI_Mute_player
  add         rsp, 30h

  mov         rax, 140270555h
  jmp         rax
Voice_UI_Mute_Player_Stub ENDP

END
