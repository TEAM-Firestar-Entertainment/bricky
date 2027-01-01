.section .text.boot, "ax"
.arm
.global _start
_start:
#if __ARM_ARCH >= 7
.arch_extension virt
    mrc p15, 0, r0, c0, c0, 5
    ands r0, r0, #3
    bne park
    mrs r0, cpsr
    and r1, r0, #0x1f
    cmp r1, #0x1a
    bne supervisor
    bic r0, r0, #0x1f
    orr r0, r0, #0xd3
    orr r0, r0, #0x100
    msr spsr_cxsf, r0
    adr r0, supervisor
    msr ELR_hyp, r0
    eret
supervisor:
#endif
    cps #0x17
    ldr sp, =abort_stack_top
    cpsid if, #0x13
    ldr sp, =_start
    ldr r0, =vectors
    mcr p15, 0, r0, c12, c0, 0
    ldr r0, =__bss_start
    ldr r1, =__bss_end
    mov r2, #0
clear:
    cmp r0, r1
    strlo r2, [r0], #4
    blo clear
    bl kmain
park:
    wfe
    b park

.align 5
vectors:
    b park
    b park
    b park
    b park
    b data_abort
    b park
    b park
    b park

data_abort:
    push {r0, r1}
    ldr r0, =abort_count
    ldr r1, [r0]
    add r1, r1, #1
    str r1, [r0]
    cmp r1, #16
    pop {r0, r1}
    bhi park
    subs pc, lr, #4

.section .data
.align 2
.global abort_count
abort_count:
    .word 0

.section .bss
.align 3
    .space 256
abort_stack_top:
