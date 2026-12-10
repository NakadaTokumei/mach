/* Check each SysV callee-saved register across an actual stack switch. */
.text
.globl amd64_test_switch
.type amd64_test_switch,@function
amd64_test_switch:
    pushq %rbx
    pushq %rbp
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq $8, %rsp
    movq $11, %rbx
    movq $22, %rbp
    movq $33, %r12
    movq $44, %r13
    movq $55, %r14
    movq $66, %r15
    call amd64_context_switch
    xorl %eax, %eax
    cmpq $11, %rbx
    jne .Ldone
    cmpq $22, %rbp
    jne .Ldone
    cmpq $33, %r12
    jne .Ldone
    cmpq $44, %r13
    jne .Ldone
    cmpq $55, %r14
    jne .Ldone
    cmpq $66, %r15
    jne .Ldone
    movl $1, %eax
.Ldone:
    addq $8, %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbp
    popq %rbx
    ret
.size amd64_test_switch, .-amd64_test_switch
.section .note.GNU-stack,"",@progbits
