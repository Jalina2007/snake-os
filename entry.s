.intel_syntax noprefix
.section .text
.code32
.global _start
.extern kernel_main
.extern __bss_start
.extern __bss_end

_start:
    lea esp, [stack_top]
    xor eax, eax
    lea edi, [__bss_start]
    lea ecx, [__bss_end]
    sub ecx, edi
    cld
    rep stosb
    call kernel_main

hang:
    cli

hang_loop:
    hlt
    jmp hang_loop

.section .bss
.align 16
stack_bottom:
    .space 16384
stack_top:

.section .note.GNU-stack,"",@progbits
