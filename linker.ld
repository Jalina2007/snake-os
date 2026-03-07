ENTRY(_start)

PHDRS
{
    text PT_LOAD FLAGS(5);
    data PT_LOAD FLAGS(6);
}

SECTIONS
{
    . = 0x10000;

    .text ALIGN(16) : {
        *(.text*)
        *(.rodata*)
    } :text

    .data ALIGN(16) : {
        *(.data*)
    } :data

    __bss_start = .;

    .bss ALIGN(16) : {
        *(.bss*)
        *(COMMON)
    } :data

    __bss_end = .;
}
