/* SysV AMD64 C ABI -> Mach negative trap ABI. Preserve callee-saved R12. */
.text
.macro zero_trap name, number
.globl \name
.type \name,@function
\name:
    pushq %r12
    movq $-\number, %rax
    jmp .Ltrap
.endm
zero_trap mach_reply_port, 26
zero_trap mach_thread_self, 27
zero_trap mach_task_self, 28
zero_trap mach_host_self, 29
.globl mach_msg_trap
.type mach_msg_trap,@function
mach_msg_trap:
    pushq %r12
    movq 16(%rsp), %r12
    movq %rcx, %r10
    movq $-25, %rax
.Ltrap:
#ifdef AMD64_RPC_NATIVE
    /* Linux model only: pass a trap frame to a bridge on the kernel stack. */
    subq $176, %rsp
    movq %r12, 24(%rsp)
    movq %r10, 40(%rsp)
    movq %r9, 48(%rsp)
    movq %r8, 56(%rsp)
    movq %rdi, 64(%rsp)
    movq %rsi, 72(%rsp)
    movq %rdx, 88(%rsp)
    movq %rax, 112(%rsp)
    movq %rsp, %rdi
    movabsq $0x40004000, %rax
    call *(%rax)
    addq $176, %rsp
#else
    int $0x80
#endif
    popq %r12
    ret
.section .note.GNU-stack,"",@progbits
