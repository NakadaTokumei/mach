.section .text.start,"ax"
.globl _start
.type _start,@function
_start:
#ifdef AMD64_RPC_NATIVE
    subq $8, %rsp
    call port_rpc_main
    addq $8, %rsp
    ret
#else
    call port_rpc_main
    int $0x81 /* bring-up test completion only, not a public syscall */
    ud2
#endif
.section .note.GNU-stack,"",@progbits
