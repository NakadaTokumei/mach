/* Linux process model entry; not part of the Multiboot image. */
.text
.globl _start
.type _start,@function
_start:
    andq $-16, %rsp
    call amd64_vm_native_main
    ud2
.size _start, .-_start
.section .note.GNU-stack,"",@progbits
