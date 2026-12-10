#include <machine/context.h>

.text
.globl amd64_context_switch
.type amd64_context_switch,@function
amd64_context_switch:
    movq %rbx, AMD64_CTX_RBX(%rdi)
    movq %rbp, AMD64_CTX_RBP(%rdi)
    movq %r12, AMD64_CTX_R12(%rdi)
    movq %r13, AMD64_CTX_R13(%rdi)
    movq %r14, AMD64_CTX_R14(%rdi)
    movq %r15, AMD64_CTX_R15(%rdi)
    leaq 8(%rsp), %rax
    movq %rax, AMD64_CTX_RSP(%rdi)
    movq (%rsp), %rax
    movq %rax, AMD64_CTX_RIP(%rdi)

    movq AMD64_CTX_RBX(%rsi), %rbx
    movq AMD64_CTX_RBP(%rsi), %rbp
    movq AMD64_CTX_R12(%rsi), %r12
    movq AMD64_CTX_R13(%rsi), %r13
    movq AMD64_CTX_R14(%rsi), %r14
    movq AMD64_CTX_R15(%rsi), %r15
    movq AMD64_CTX_RSP(%rsi), %rsp
    jmp *AMD64_CTX_RIP(%rsi)
.size amd64_context_switch, .-amd64_context_switch

.globl amd64_context_start
.type amd64_context_start,@function
amd64_context_start:
    /* Initial RSP is aligned for a call, not for a C function entry. */
    movq %r13, %rdi
    call *%r12
    call *%r14
    ud2                 /* finish must transfer control, never return */
.size amd64_context_start, .-amd64_context_start

.globl amd64_context_restart
.type amd64_context_restart,@function
amd64_context_restart:
    /* No caller frame survives: start at a fresh SysV-aligned stack top. */
    movq %rdi, %rsp
    andq $-16, %rsp
    xorq %rbp, %rbp
    movq %rdx, %r12
    call *%rsi
    call *%r12
    ud2
.size amd64_context_restart, .-amd64_context_restart
.section .note.GNU-stack,"",@progbits
