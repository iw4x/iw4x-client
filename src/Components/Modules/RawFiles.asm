EXTERN RawFiles_GetMenuBuffer:PROC

.data

RawFiles_GetMenuBufferReturn DQ 14026D645h

.code

RawFiles_GetMenuBufferStub PROC FRAME
  push        qword ptr [RawFiles_GetMenuBufferReturn]
  sub         rsp, 28h
 .allocstack  28h
 .endprolog

  mov         rcx, rax
  call        RawFiles_GetMenuBuffer
  add         rsp, 30h

  mov         rbx, rax
  mov         [rsp+68h], rax

  test        rax, rax
  jz          missing

  mov         rcx, 14026D645h
  jmp         rcx

missing:
  mov         rcx, 14026D5F1h
  jmp         rcx
RawFiles_GetMenuBufferStub ENDP

END
