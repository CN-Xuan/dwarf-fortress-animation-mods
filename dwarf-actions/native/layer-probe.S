.intel_syntax noprefix
.text
# Save every integer register/flags and volatile SSE registers at the verified
# aligned function-body sites. The C observers never edit the saved context.
.macro observer name, callback, trampoline
.globl \name
\name:
    pushfq
    push rax
    push rcx
    push rdx
    push rbx
    push rbp
    push rsi
    push rdi
    push r8
    push r9
    push r10
    push r11
    push r12
    push r13
    push r14
    push r15
    sub rsp, 128
    movdqu [rsp+32], xmm0
    movdqu [rsp+48], xmm1
    movdqu [rsp+64], xmm2
    movdqu [rsp+80], xmm3
    movdqu [rsp+96], xmm4
    movdqu [rsp+112], xmm5
    lea rcx, [rsp+128]
    call \callback
    movdqu xmm0, [rsp+32]
    movdqu xmm1, [rsp+48]
    movdqu xmm2, [rsp+64]
    movdqu xmm3, [rsp+80]
    movdqu xmm4, [rsp+96]
    movdqu xmm5, [rsp+112]
    add rsp, 128
    pop r15
    pop r14
    pop r13
    pop r12
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    pop rdx
    pop rcx
    pop rax
    popfq
    jmp [rip+\trampoline]
.endm
observer dwarf_actions_layer_begin_stub, dwarf_actions_layer_begin, dwarf_actions_original_begin
observer dwarf_actions_layer_pixel_stub, dwarf_actions_layer_pixel, dwarf_actions_original_pixel
observer dwarf_actions_layer_end_stub, dwarf_actions_layer_end, dwarf_actions_original_end
