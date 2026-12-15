/* A separate server image: no shared bootstrap text or data. */
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x41000000;
    .text : { KEEP(*(.text.start)) *(.text .text.*) *(.rodata .rodata.*) } :text
    ASSERT(. <= 0x41003000, "boot server text exceeds aperture")
    . = 0x41003000;
    .data : { QUAD(0); *(.data .data.*) } :data
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :data
    ASSERT(. <= 0x41004000, "boot server data exceeds aperture")
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
