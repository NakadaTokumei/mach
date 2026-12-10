/* Position-independent test image copied into a private user RX page.
 * No kernel symbols, relocations or external calls. */
#include <machine/user.h>
.section .rodata.user_probe,"a",@progbits
.globl amd64_user_probe_start, amd64_user_probe_end
.globl amd64_user_probe_gp, amd64_user_probe_after_gp
.globl amd64_user_probe_pf, amd64_user_probe_after_pf
amd64_user_probe_start:
    cmpq $AMD64_USER_PROBE_COOKIE, %r12
    jne .Lbad
    pushq %r12
    popq %r13
    movq $1, %rax
    int $AMD64_USER_PROBE_VECTOR
    cmpq $AMD64_USER_PROBE_REPLY, %rax
    jne .Lbad
    cmpq $AMD64_USER_PROBE_COOKIE, %r13
    jne .Lbad
amd64_user_probe_gp:
    cli                         /* CPL3 + IOPL=0: must raise #GP */
amd64_user_probe_after_gp:
    movq $0x100000, %rdx
amd64_user_probe_pf:
    movq (%rdx), %rdx           /* supervisor-only identity mapping */
amd64_user_probe_after_pf:
    cmpq $AMD64_USER_PROBE_COOKIE, %r12
    jne .Lbad
    /* Demand read must zero-fill. COW read sees the inherited value;
     * the following write must allocate a private physical page. */
    movq $AMD64_USER_ZERO_VA, %rdx
    cmpq $0, (%rdx)
    jne .Lbad
    movq $AMD64_USER_ZERO_RESULT, (%rdx)
    movq $AMD64_USER_COW_VA, %rdx
    cmpq $AMD64_USER_COW_INITIAL, (%rdx)
    jne .Lbad
    movq $AMD64_USER_COW_RESULT, (%rdx)
    /* Original negative Mach trap numbers. R12 is argument seven. */
    movq $-28, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jz .Lbad
    movq $-27, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jz .Lbad
    movq $-29, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jz .Lbad
    movq $-26, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jz .Lbad
    movq %rax, %r14             /* receive right */
    movq $-130, %rax
    int $AMD64_MACH_TRAP_VECTOR
    cmpq $4, %rax
    jne .Lbad
    /* Simple message at RSP-64 (40-byte LP64 header). */
    leaq -64(%rsp), %rdi
    movl $20, 0(%rdi)          /* MACH_MSG_TYPE_MAKE_SEND */
    movl $40, 4(%rdi)
    movq %r14, 8(%rdi)
    movq $0, 16(%rdi)
    movq $0, 24(%rdi)
    movq $6300, 32(%rdi)
    movq $1, %rsi              /* MACH_SEND_MSG */
    movq $40, %rdx
    xorq %r10, %r10
    xorq %r8, %r8
    xorq %r9, %r9
    xorq %r12, %r12
    movq $-25, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jne .Lbad
    movq $AMD64_USER_COPY_VA, %rdi /* nonresident receive buffer */
    movq $2, %rsi              /* MACH_RCV_MSG */
    movq $40, %r10
    movq %r14, %r8
    movq $-25, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jne .Lbad
    cmpq $6300, 32(%rdi)
    jne .Lbad
    cmpq %r14, 16(%rdi)
    jne .Lbad
    /* Invalid user pointer must not cause a kernel fault. */
    movq $0x100000, %rdi
    movq $1, %rsi
    movq $-25, %rax
    int $AMD64_MACH_TRAP_VECTOR
    cmpq $0x10000002, %rax
    jne .Lbad
    /* Null mach_msg exercises the real thread_syscall_return continuation. */
    xorq %rsi, %rsi
    movq $-25, %rax
    int $AMD64_MACH_TRAP_VECTOR
    testq %rax, %rax
    jne .Lbad
    /* Block on an empty queue, then resume through original receive continuation. */
    leaq -64(%rsp), %rdi
    movq $0x102, %rsi          /* MACH_RCV_MSG | MACH_RCV_TIMEOUT */
    movq $40, %r10
    movq %r14, %r8
    movq $30, %r9
    movq $-25, %rax
    int $AMD64_MACH_TRAP_VECTOR
    cmpq $0x10004003, %rax
    jne .Lbad
    movq $AMD64_USER_PROBE_COOKIE, %r12
    movq $3, %rax
    int $AMD64_USER_PROBE_VECTOR
.Lwait_ast:
    cmpq $1, -0xf00(%rsp)
    jne .Lwait_ast             /* no syscall/yield; only PIT can schedule */
    movq $2, %rax
    int $AMD64_USER_PROBE_VECTOR
    /* Unmapped guard below stack: the general handler must stop us. */
    movq $0x40002000, %rdx
    movq (%rdx), %rdx
.Lbad:
    ud2                         /* test must terminate in the kernel */
amd64_user_probe_end:
.section .note.GNU-stack,"",@progbits
