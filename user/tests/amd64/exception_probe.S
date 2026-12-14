/* A separate child task executes these real CPL3 exceptions. The exception
 * server rewrites RIP for UD and PF; INT3 resumes at the following UD2. */
.text
.globl exception_probe_start, exception_probe_high, exception_probe_load
.globl exception_probe_break, exception_probe_end
.type exception_probe_start,@function
exception_probe_start:
    ud2
exception_probe_high:
    movabsq $0x123456789000, %rax
exception_probe_load:
    movq (%rax), %rax
exception_probe_break:
    int3
exception_probe_end:
    ud2
    jmp exception_probe_end
.size exception_probe_start, .-exception_probe_start
.section .note.GNU-stack,"",@progbits
