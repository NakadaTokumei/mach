/* Only the Linux model embeds the complete ELF fixture. Hardware receives
 * the independent ELF from the Multiboot loader. */
#ifdef AMD64_VM_NATIVE_TEST
.section .rodata.user_rpc,"a"
.globl amd64_rpc_elf, amd64_rpc_elf_end
amd64_rpc_elf:
.incbin AMD64_RPC_ELF
amd64_rpc_elf_end:

/* Native model only. Execute the same C client on its private user stack,
 * then cross back to the real kernel stack for each synthetic trap. The
 * test is synchronous, with IRQ injection disabled and one active client. */
.bss
.align 8
.Lkernel_sp:
.quad 0
.text
.globl amd64_rpc_model_enter
.type amd64_rpc_model_enter,@function
amd64_rpc_model_enter:
    pushq %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    movq %rsp, .Lkernel_sp(%rip)
    movq %rsi, %rsp
    call *%rdi
    movq .Lkernel_sp(%rip), %rsp
    popq %r15
    popq %r14
    popq %r13
    popq %r12
    popq %rbx
    popq %rbp
    ret
.globl amd64_rpc_model_trap
.type amd64_rpc_model_trap,@function
amd64_rpc_model_trap:
    movq %rsp, %r11
    movq .Lkernel_sp(%rip), %rsp
    pushq %r11
    call amd64_mach_trap_call
    popq %rsp
    ret
#endif
.section .note.GNU-stack,"",@progbits
