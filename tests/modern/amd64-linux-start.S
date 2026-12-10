/* Linux x86-64 test runner only; not linked into the boot probe. */
.text
.globl _start
.type _start,@function
_start:
    andq $-16, %rsp
    call amd64_primitives_test
    testl %eax, %eax
    jz .Lexit
    call amd64_machine_test
    testl %eax, %eax
    jz .Lexit
    call amd64_pmap_model_test
.Lexit:
    xorl $1, %eax
    movl %eax, %edi
    movl $60, %eax
    syscall
    ud2
.size _start, .-_start
.section .note.GNU-stack,"",@progbits
