.intel_syntax noprefix
.section .text
.code16
.global _start

.set KERNEL_SEGMENT, 0x1000
.set KERNEL_SECTORS, 64
.set CODE_SELECTOR, 0x08
.set DATA_SELECTOR, 0x10

_start:
    cli
    xor ax, ax
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov sp, 0x7C00
    mov [boot_drive], dl

    mov ax, KERNEL_SEGMENT
    mov es, ax
    xor bx, bx
    xor si, si
    mov ch, 0
    mov dh, 0
    mov cl, 2

load_kernel:
    mov ah, 0x02
    mov al, 0x01
    mov dl, [boot_drive]
    int 0x13
    jc disk_error

    add bx, 0x0200
    inc si
    cmp si, KERNEL_SECTORS
    jae enter_protected_mode

    inc cl
    cmp cl, 19
    jb load_kernel

    mov cl, 1
    inc dh
    cmp dh, 2
    jb load_kernel

    mov dh, 0
    inc ch
    jmp load_kernel

disk_error:
    mov si, error_message

print_error:
    lodsb
    test al, al
    jz halt
    mov ah, 0x0E
    mov bx, 0x0007
    int 0x10
    jmp print_error

enter_protected_mode:
    cli
    lgdt [gdt_descriptor]
    mov eax, cr0
    or eax, 1
    mov cr0, eax
    ljmp CODE_SELECTOR, protected_mode_start

.code32
protected_mode_start:
    mov ax, DATA_SELECTOR
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    mov esp, 0x90000
    mov eax, 0x10000
    jmp eax

halt:
    cli

halt_loop:
    hlt
    jmp halt_loop

.align 8
gdt:
    .quad 0x0000000000000000
    .quad 0x00CF9A000000FFFF
    .quad 0x00CF92000000FFFF
gdt_end:

gdt_descriptor:
    .word (gdt_end - gdt) - 1
    .long gdt

boot_drive:
    .byte 0

error_message:
    .asciz "Disk read error."

.org 510
.word 0xAA55
