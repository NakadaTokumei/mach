/* Faulting instructions have named recovery sites for the ring-0 test. */
.text
.globl amd64_pmap_test_write
.type amd64_pmap_test_write,@function
amd64_pmap_test_write:
.globl amd64_pmap_write_fault
amd64_pmap_write_fault:
    movq $0, (%rdi)
.globl amd64_pmap_write_resume
amd64_pmap_write_resume:
    ret
.size amd64_pmap_test_write, .-amd64_pmap_test_write

.globl amd64_pmap_test_read
.type amd64_pmap_test_read,@function
amd64_pmap_test_read:
.globl amd64_pmap_read_fault
amd64_pmap_read_fault:
    movq (%rdi), %rax
.globl amd64_pmap_read_resume
amd64_pmap_read_resume:
    ret
.size amd64_pmap_test_read, .-amd64_pmap_test_read

.globl amd64_pmap_test_exec
.type amd64_pmap_test_exec,@function
amd64_pmap_test_exec:
    jmp *%rdi
.globl amd64_pmap_exec_resume
amd64_pmap_exec_resume:
    ret
.size amd64_pmap_test_exec, .-amd64_pmap_test_exec
.section .note.GNU-stack,"",@progbits
