.section .text.boot, "ax"
.global _start
_start:
    mrs x0, mpidr_el1
    and x0, x0, #3
    cbnz x0, park
    mrs x0, CurrentEL
    lsr x0, x0, #2
    cmp x0, #1
    b.eq in_el1
    cmp x0, #2
    b.eq in_el2
    ldr x0, =0x30c50830
    msr sctlr_el2, x0
    mov x0, #0x5b1
    msr scr_el3, x0
    mov x0, #0x3c9
    msr spsr_el3, x0
    adr x0, in_el2
    msr elr_el3, x0
    eret
in_el2:
    mov x0, #(1 << 31)
    msr hcr_el2, x0
    mrs x0, cnthctl_el2
    orr x0, x0, #3
    msr cnthctl_el2, x0
    msr cntvoff_el2, xzr
    mov x0, #0x33ff
    msr cptr_el2, x0
    ldr x0, =0x30d00800
    msr sctlr_el1, x0
    mov x0, #0x3c5
    msr spsr_el2, x0
    adr x0, in_el1
    msr elr_el2, x0
    eret
in_el1:
    msr daifset, #0xf
    ldr x0, =_start
    mov sp, x0
    ldr x0, =vectors
    msr vbar_el1, x0
    isb
    ldr x0, =__bss_start
    ldr x1, =__bss_end
clear:
    cmp x0, x1
    b.hs run
    str xzr, [x0], #8
    b clear
run:
    bl kmain
park:
    wfe
    b park

.balign 2048
vectors:
.rept 4
    .balign 128
    b park
.endr
    .balign 128
    b fault
.rept 11
    .balign 128
    b park
.endr

fault:
    stp x0, x1, [sp, #-16]!
    ldr x0, =abort_count
    ldr w1, [x0]
    add w1, w1, #1
    str w1, [x0]
    cmp w1, #16
    b.hi park
    mrs x0, elr_el1
    add x0, x0, #4
    msr elr_el1, x0
    ldp x0, x1, [sp], #16
    eret

.section .data
.balign 4
.global abort_count
abort_count:
    .word 0
