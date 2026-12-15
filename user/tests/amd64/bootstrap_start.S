.section .text.start,"ax"
.globl _start
.type _start,@function
_start:
    /* Extra task capabilities are passed in callee-saved registers. */
    pushq %r13
    pushq %r12
    call bootstrap_main
    ud2 /* the service must never return */
.section .note.GNU-stack,"",@progbits
