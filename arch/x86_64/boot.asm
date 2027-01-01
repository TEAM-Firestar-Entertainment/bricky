global _start
extern kmain
extern __bss_start
extern __bss_end

section .multiboot
align 8
header_start:
    dd 0xe85250d6
    dd 0
    dd header_end - header_start
    dd 0x100000000 - (0xe85250d6 + (header_end - header_start))
    dw 5, 0
    dd 20
    dd 1024
    dd 768
    dd 32
    align 8
    dw 0, 0
    dd 8
header_end:

section .text
bits 32
_start:
    cli
    cld
    mov esp, stack_top
    mov ebp, eax
    mov esi, ebx

    mov edi, __bss_start
    mov ecx, __bss_end
    sub ecx, edi
    xor eax, eax
    rep stosb

    pushfd
    pop eax
    mov ecx, eax
    xor eax, 1 << 21
    push eax
    popfd
    pushfd
    pop eax
    xor eax, ecx
    jz hang
    mov eax, 0x80000000
    cpuid
    cmp eax, 0x80000001
    jb hang
    mov eax, 0x80000001
    cpuid
    test edx, 1 << 29
    jz hang

    mov eax, pdpt
    or eax, 3
    mov [pml4], eax
    mov eax, pd
    or eax, 3
    mov ecx, 0
.pdpt:
    mov [pdpt + ecx * 8], eax
    add eax, 4096
    inc ecx
    cmp ecx, 4
    jne .pdpt
    mov ecx, 0
.pd:
    mov eax, ecx
    shl eax, 21
    or eax, 0x83
    mov [pd + ecx * 8], eax
    inc ecx
    cmp ecx, 2048
    jne .pd

    mov eax, pml4
    mov cr3, eax
    mov eax, cr4
    or eax, 1 << 5
    mov cr4, eax
    mov ecx, 0xc0000080
    rdmsr
    or eax, 1 << 8
    wrmsr
    mov eax, cr0
    or eax, 1 << 31
    mov cr0, eax
    lgdt [gdt_pointer]
    jmp 0x08:long_mode

hang:
    hlt
    jmp hang

bits 64
long_mode:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    mov fs, ax
    mov gs, ax
    mov rsp, stack_top
    mov edi, ebp
    mov esi, esi
    call kmain
.halt:
    hlt
    jmp .halt

section .rodata
align 8
gdt:
    dq 0
    dq 0x00af9a000000ffff
    dq 0x00cf92000000ffff
gdt_pointer:
    dw gdt_pointer - gdt - 1
    dd gdt

section .bss
align 4096
pml4: resb 4096
pdpt: resb 4096
pd: resb 4096 * 4
stack_bottom: resb 32768
stack_top:
