ENTRY(_start)

SECTIONS
{
    . = 0x8000;
    .text : { KEEP(*(.text.boot)) *(.text*) }
    .rodata : ALIGN(16) { *(.rodata*) }
    .data : ALIGN(16) { *(.data*) }
    .bss : ALIGN(16) { __bss_start = .; *(.bss*) *(COMMON) . = ALIGN(4); __bss_end = .; }
    /DISCARD/ : { *(.note*) *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
