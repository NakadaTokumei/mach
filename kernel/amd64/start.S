/* Multiboot v1 flat image; firmware/loader supplies 32-bit protected mode.
 * This is an early architecture probe, not the Mach startup sequence. */
.set MB_MAGIC, 0x1badb002
.set MB_FLAGS, 0x00010003
.section .multiboot,"a",@progbits
.align 4
mb_header:
.long MB_MAGIC, MB_FLAGS, -(MB_MAGIC + MB_FLAGS)
.long mb_header, __image_start, __load_end, __bss_end, amd64_start

.section .text.boot,"ax",@progbits
.code32
.globl amd64_start
.type amd64_start,@function
amd64_start:
    cli
    cld
    cmpl $0x2badb002, %eax
    jne boot_stop
    movl %ebx, boot_info_ptr
    movl $boot_stack_top, %esp
    /* Multiboot zeroes BSS; explicitly clear the bootstrap page tables. */
    xorl %eax, %eax
    movl $pml4, %edi
    movl $(3*4096/4), %ecx
    rep stosl
    movl $pdpt, %eax
    orl $3, %eax
    movl %eax, pml4
    movl $pd, %eax
    orl $3, %eax
    movl %eax, pdpt
    /* Identity-map the first GiB using 512 2 MiB pages. */
    movl $pd, %edi
    movl $0x83, %eax
    movl $512, %ecx
1:  movl %eax, (%edi)
    addl $0x200000, %eax
    addl $8, %edi
    loop 1b
    lgdt gdt_ptr
    movl %cr4, %eax
    orl $0x20, %eax
    movl %eax, %cr4
    movl $pml4, %eax
    movl %eax, %cr3
    movl $0xc0000080, %ecx
    rdmsr
    orl $0x100, %eax
    wrmsr
    movl %cr0, %eax
    orl $0x80000000, %eax
    movl %eax, %cr0
    ljmp $0x08, $long_entry
boot_stop:
    hlt
    jmp boot_stop

.code64
long_entry:
    movw $0x10, %ax
    movw %ax, %ds
    movw %ax, %es
    movw %ax, %ss
    xorw %ax, %ax
    movw %ax, %fs
    movw %ax, %gs
    leaq boot_stack_top(%rip), %rsp
    xorq %rbp, %rbp
    movl boot_info_ptr(%rip), %edi
#ifdef AMD64_VM_BOOT
    call amd64_vm_boot_main
#else
    call amd64_probe_main
#endif
2:  cli
    hlt
    jmp 2b
.size amd64_start, .-amd64_start

.section .rodata.boot,"a",@progbits
.align 8
gdt:
    .quad 0
    .quad 0x00af9a000000ffff
    .quad 0x00cf92000000ffff
gdt_end:
gdt_ptr:
    .word gdt_end - gdt - 1
    .long gdt

.section .bss.boot,"aw",@nobits
.align 4096
pml4: .skip 4096
pdpt: .skip 4096
pd:   .skip 4096
.align 16
boot_info_ptr: .skip 4
.align 16
boot_stack: .skip 16384
.globl boot_stack_top
boot_stack_top:
.section .note.GNU-stack,"",@progbits
