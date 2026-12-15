/* The fifth ELF is data inside the supervisor, not a fifth boot image. */
.section .rodata.loader_probe,"a",@progbits
.globl loader_probe_start, loader_probe_end
loader_probe_start:
.incbin LOADER_PROBE_ELF
loader_probe_end:
.section .note.GNU-stack,"",@progbits
