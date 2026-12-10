.section .text.start,"ax"
.globl _start
.type _start,@function
_start:
    call bootstrap_main
    ud2 /* the service must never return */
.section .note.GNU-stack,"",@progbits
