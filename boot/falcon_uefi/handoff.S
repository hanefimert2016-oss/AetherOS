#include "../falcon_boot_abi.h"
.intel_syntax noprefix
.text
.p2align 4
.globl falcon_jump_to_kernel
.globl falcon_handoff_end
/* Win64: RCX kernel entry, RDX bootinfo, R8 CR3, R9 low stack.
 * Entire position-independent transition, including GDT, is mapped at
 * its actual full-width physical address. No absolute relocations. */
falcon_jump_to_kernel:
    cli
    mov r10, rcx
    mov r11, rdx
    mov rsp, r9
    and rsp, -16
    cld
    /* Drop firmware global translations before replacing its page tables. */
    mov rax, cr4
    and rax, -129
    mov cr4, rax
    mov cr3, r8
    /* The GDT descriptor is assembled on our low stack using a 64-bit
     * RIP-relative address, even when the EFI image is above 4 GiB. */
    lea rax, [rip + .Lgdt]
    sub rsp, 16
    mov word ptr [rsp], 23
    mov qword ptr [rsp + 2], rax
    lgdt [rsp]
    add rsp, 16
    lea rax, [rip + .Lgo]
    push 0x08
    push rax
    retfq
.Lgo:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov fs, ax
    mov gs, ax
    mov ss, ax
    xor rbp, rbp
    mov edi, FALCON_BOOT_MAGIC
    mov rsi, r11
    call r10
.Lhalt:
    cli
    hlt
    jmp .Lhalt
.p2align 3
.Lgdt:
    .quad 0
    .quad 0x00af9a000000ffff
    .quad 0x00cf92000000ffff
falcon_handoff_end:
