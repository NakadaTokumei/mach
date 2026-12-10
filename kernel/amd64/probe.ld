OUTPUT_FORMAT(elf64-x86-64)
ENTRY(amd64_start)
PHDRS {
    text PT_LOAD FLAGS(5);
    rodata PT_LOAD FLAGS(4);
    data PT_LOAD FLAGS(6);
}
SECTIONS {
    . = 0x100000;
    __image_start = .;
    .multiboot : { KEEP(*(.multiboot)) } :text
    .text ALIGN(16) : { *(.text.boot) *(.text .text.*) } :text
    .rodata ALIGN(4096) : { *(.rodata .rodata.*) } :rodata
    .data ALIGN(4096) : { *(.data .data.*) BYTE(0) } :data
    __load_end = .;
    .bss ALIGN(4096) (NOLOAD) : { *(.bss.boot) *(.bss .bss.*) *(COMMON) } :data
    __bss_end = .;
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment) }
    ASSERT(__bss_end <= 0x40000000, "bootstrap exceeds identity map")
}
