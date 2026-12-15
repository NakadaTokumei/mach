.text
.globl cthread_yield
.type cthread_yield,@function
cthread_yield:
    movq $-60, %rax
    int $0x80
    ret
.size cthread_yield, .-cthread_yield
.section .note.GNU-stack,"",@progbits
