/* SysV integer-only harness: x87 and XMM15 are deliberately live across
 * calls into the test's integer-only libmach, not a general C ABI promise. */
.text
.globl abi_worker_start
.type abi_worker_start,@function
abi_worker_start:
    call abi_worker_main
    ud2
.size abi_worker_start, .-abi_worker_start

.globl abi_initial_state
.type abi_initial_state,@function
abi_initial_state:
    xorl %eax, %eax
    cmpq %rdi, %fs:0
    jne .Linitial_done
    movq %xmm15, %rdx
    cmpq %rsi, %rdx
    jne .Linitial_done
    subq $16, %rsp
    fnstcw (%rsp)
    stmxcsr 4(%rsp)
    cmpw $0x037f, (%rsp)
    jne .Linitial_pop
    cmpl $0x1f80, 4(%rsp)
    sete %al
.Linitial_pop:
    addq $16, %rsp
.Linitial_done:
    ret
.size abi_initial_state, .-abi_initial_state

.globl abi_seed_state
.type abi_seed_state,@function
abi_seed_state:
    subq $16, %rsp
    movq %rdi, (%rsp)
    movw %si, 8(%rsp)
    movl %edx, 12(%rsp)
    fldcw 8(%rsp)
    ldmxcsr 12(%rsp)
    fildq (%rsp)
    movq %rdi, %xmm15
    addq $16, %rsp
    ret
.size abi_seed_state, .-abi_seed_state

.globl abi_check_state
.type abi_check_state,@function
abi_check_state:
    xorl %eax, %eax
    cmpq %rdi, %fs:0
    jne .Lcheck_done
    subq $16, %rsp
    fnstcw 8(%rsp)
    stmxcsr 12(%rsp)
    cmpw %si, 8(%rsp)
    jne .Lcheck_pop
    cmpl %edx, 12(%rsp)
    jne .Lcheck_pop
    /* Exercise real x87 and SSE2 arithmetic after resuming. */
    fld1
    faddp
    fistpq (%rsp)
    leaq 1(%rdi), %rcx
    cmpq %rcx, (%rsp)
    jne .Lcheck_pop
    paddq %xmm15, %xmm15
    movq %xmm15, %rcx
    addq %rdi, %rdi
    cmpq %rdi, %rcx
    sete %al
.Lcheck_pop:
    addq $16, %rsp
.Lcheck_done:
    ret
.size abi_check_state, .-abi_check_state
.section .note.GNU-stack,"",@progbits
