/* Static AMD64 Mach entry. RDI is the optional startup receive port. */
.section .text.start,"ax",@progbits
.globl _start
.type _start,@function
_start:
    xor %ebp, %ebp
    cld
    mov %rdi, %rsi
    mov %rsp, %rdi
    and $-16, %rsp
    call mach_crt_start
    ud2
.size _start, .-_start
.section .note.GNU-stack,"",@progbits
