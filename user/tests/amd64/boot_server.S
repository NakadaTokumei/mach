.section .text.start,"ax"
.globl _start
.type _start,@function
_start:
    call boot_server_main
    ud2
.section .note.GNU-stack,"",@progbits
