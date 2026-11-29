option casemap:none

EXTERN HudElemStrings_Text:PROC

.data

HudElemStrings_Text_Return DQ 1400B1B4Ch

.code

HudElemStrings_Text_Stub PROC FRAME
  push        qword ptr [HudElemStrings_Text_Return]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, r14
  mov         rdx, r15
  call        HudElemStrings_Text
  add         rsp, 30h

  test        al, al
  jnz         done

  mov         eax, [r14]
  dec         eax
  cmp         eax, 9
  ja          done

  mov         r11, 1400B1B4Ch
  jmp         r11

done:
  mov         r11, 1400B1DAAh
  jmp         r11
HudElemStrings_Text_Stub ENDP

END
