/*
    Copyright (C) 2026, The AROS Development Team. All rights reserved.

    Switch from the EFI x64 ABI to the native AROS kernel ABI in long mode.
*/
.text
.globl handoff
handoff:
    cli
    cld
    movq %rcx, %r11
    movq %rdx, %rdi
    subq $16, %rsp
    movw $23, (%rsp)
    movq %r9, 2(%rsp)
    lgdt (%rsp)
    movq %cr4, %rax
    andq $-129, %rax
    movq %rax, %cr4
    movq %r8, %cr3
    orq $0x680, %rax
    movq %rax, %cr4
    pushq $8
    leaq 1f(%rip), %rax
    pushq %rax
    lretq
1:
    movw $16, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw %ax, %fs
    movw %ax, %gs
    /* Match kick(): early kernel setup writes through read-only mappings. */
    movq %cr0, %rax
    btrq $16, %rax
    movq %rax, %cr0
    movq 24(%r9), %rsp
    movl $0x41524f53, %esi
    call *%r11
    cli
2:
    hlt
    jmp 2b

/* Freestanding runtime for the shared ELF loader. Use the x64 EFI
 * calling convention and preserve the nonvolatile index registers. */
.globl memcpy
memcpy:
    movq %rdi, %r9
    movq %rsi, %r10
    movq %rcx, %rax
    movq %rcx, %rdi
    movq %rdx, %rsi
    movq %r8, %rcx
    cld
    rep movsb
    movq %r10, %rsi
    movq %r9, %rdi
    ret

.globl strlen
strlen:
    xorl %eax, %eax
1:
    cmpb $0, (%rcx,%rax)
    je 2f
    incq %rax
    jmp 1b
2:
    ret
