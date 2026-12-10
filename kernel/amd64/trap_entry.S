#include <machine/trap.h>
#include <machine/cpu.h>

.text
/* Normalize hardware error-code and no-error-code vectors. */
.macro VECTOR number, hardware_error=0
.type amd64_vector_\number,@function
amd64_vector_\number:
    .if !\hardware_error
        pushq $0
    .endif
    pushq $\number
    jmp amd64_trap_common
.size amd64_vector_\number, .-amd64_vector_\number
.endm

/* Architectural error-code exceptions, including optional CPU extensions. */
VECTOR 0
VECTOR 1
VECTOR 2
VECTOR 3
VECTOR 4
VECTOR 5
VECTOR 6
VECTOR 7
VECTOR 8, 1
VECTOR 9
VECTOR 10, 1
VECTOR 11, 1
VECTOR 12, 1
VECTOR 13, 1
VECTOR 14, 1
VECTOR 15
VECTOR 16
VECTOR 17, 1
VECTOR 18
VECTOR 19
VECTOR 20
VECTOR 21, 1
VECTOR 22
VECTOR 23
VECTOR 24
VECTOR 25
VECTOR 26
VECTOR 27
VECTOR 28
VECTOR 29, 1
VECTOR 30, 1
VECTOR 31
/* External interrupt vectors: no hardware error code. */
.altmacro
.set vector_number, 32
.rept 224
    VECTOR %vector_number
    .set vector_number, vector_number + 1
.endr
.noaltmacro

.type amd64_trap_common,@function
amd64_trap_common:
    pushq %rax
    pushq %rbx
    pushq %rcx
    pushq %rdx
    pushq %rbp
    pushq %rsi
    pushq %rdi
    pushq %r8
    pushq %r9
    pushq %r10
    pushq %r11
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15

    /* SysV requires DF clear and 16-byte alignment before a call.
     * R12 is callee-saved; preserve the original frame across alignment. */
    cld
    movq %rsp, %r12
    movq %rsp, %rdi
    andq $-16, %rsp
    call amd64_trap_dispatch
    movq %r12, %rsp

.Lrestore_frame:
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %r11
    popq %r10
    popq %r9
    popq %r8
    popq %rdi
    popq %rsi
    popq %rbp
    popq %rdx
    popq %rcx
    popq %rbx
    popq %rax
    addq $16, %rsp     /* vector and normalized error code */
    iretq
.size amd64_trap_common, .-amd64_trap_common

/* Initial user entry consumes exactly the same frame as trap return.
 * No return to the discarded kernel continuation; TSS.RSP0 supplies the
 * next kernel stack on a privilege transition. */
.globl amd64_user_enter
.type amd64_user_enter,@function
amd64_user_enter:
    cli
    movw $AMD64_USER_DS, %ax
    movw %ax, %ds
    movw %ax, %es
    /* Keep RSP on the kernel stack even if IRETQ itself faults. */
    movq %rdi, %rsi
    subq $(AMD64_TRAP_FRAME_QWORDS * 8), %rsp
    movq %rsp, %rdi
    movl $AMD64_TRAP_FRAME_QWORDS, %ecx
    cld
    rep movsq
    jmp .Lrestore_frame
.size amd64_user_enter, .-amd64_user_enter

.section .rodata,"a",@progbits
.align 8
.globl amd64_vector_table
.type amd64_vector_table,@object
amd64_vector_table:
.macro VECTOR_POINTER number
    .quad amd64_vector_\number
.endm
.altmacro
.set vector_number, 0
.rept 256
    VECTOR_POINTER %vector_number
    .set vector_number, vector_number + 1
.endr
.noaltmacro
.size amd64_vector_table, .-amd64_vector_table
.section .note.GNU-stack,"",@progbits
