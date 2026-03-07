.intel_syntax noprefix
.section .text
.code32
.global idt_load
.global irq0_stub
.global irq1_stub
.extern irq0_handler
.extern irq1_handler

idt_load:
    mov eax, [esp + 4]
    lidt [eax]
    ret

irq0_stub:
    pushad
    cld
    call irq0_handler
    popad
    iretd

irq1_stub:
    pushad
    cld
    call irq1_handler
    popad
    iretd

.section .note.GNU-stack,"",@progbits
