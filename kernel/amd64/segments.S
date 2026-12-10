#include <machine/cpu.h>

.text
.globl amd64_load_gdt
.type amd64_load_gdt,@function
amd64_load_gdt:
    lgdt (%rdi)
    /* Reload the cached CS descriptor with a far return. */
    pushq $AMD64_KERNEL_CS
    leaq .Lreload_cs(%rip), %rax
    pushq %rax
    lretq
.Lreload_cs:
    movw $AMD64_KERNEL_DS, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    movw $AMD64_TSS_SEL, %ax
    ltr %ax
    ret
.size amd64_load_gdt, .-amd64_load_gdt
.section .note.GNU-stack,"",@progbits
