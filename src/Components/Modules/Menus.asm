option casemap:none

EXTERN Menus_CompareName:PROC

.code

; These commands pass the menu's name in rcx and the name to find in rdx. The
; context is in rsi, except for closeForAllPlayers, where it is in rbp.
;
Menus_CompareNameStub PROC
  mov         r8, rsi
  jmp         Menus_CompareName
Menus_CompareNameStub ENDP

Menus_CompareNameForAllPlayersStub PROC
  mov         r8, rbp
  jmp         Menus_CompareName
Menus_CompareNameForAllPlayersStub ENDP

END
