option casemap:none

EXTERN HudElemStrings_Text:PROC

.code

HudElemStrings_Text_Stub PROC
  sub     rsp, 20h
  mov     rcx, r14
  mov     rdx, r15
  call    HudElemStrings_Text
  add     rsp, 20h

  test    al, al
  jnz     done

  mov     eax, [r14]
  dec     eax
  cmp     eax, 9
  ja      done

  mov     r11, 1400B1B4Ch
  jmp     r11

done:
  mov     r11, 1400B1DAAh
  jmp     r11
HudElemStrings_Text_Stub ENDP

END
