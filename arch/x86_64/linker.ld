ENTRY(_start)

SECTIONS
{
    . = 1M;
    .text : { KEEP(*(.multiboot)) *(.text*) }
    .rodata : ALIGN(4K) { *(.rodata*) }
    .data : ALIGN(4K) { *(.data*) }
    .bss : ALIGN(4K) { __bss_start = .; *(.bss*) *(COMMON) __bss_end = .; }
    /DISCARD/ : { *(.note*) *(.eh_frame) *(.comment) }
}
