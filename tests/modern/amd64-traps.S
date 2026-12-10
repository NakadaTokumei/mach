/* Real CPU exceptions, executed by the ring-0 boot probe only. */
.text
.globl amd64_test_traps
.type amd64_test_traps,@function
amd64_test_traps:
    movl $0x12345678, %eax
    int3
.globl amd64_test_bp_resume
amd64_test_bp_resume:
.globl amd64_test_ud_fault
amd64_test_ud_fault:
    ud2
.globl amd64_test_ud_resume
amd64_test_ud_resume:
    /* Outside the permanent GDT limit: #GP(selector), not a software INT. */
    movw $0x100, %ax
.globl amd64_test_gp_fault
amd64_test_gp_fault:
    movw %ax, %ds
.globl amd64_test_gp_resume
amd64_test_gp_resume:
    ret
.size amd64_test_traps, .-amd64_test_traps
.section .note.GNU-stack,"",@progbits
