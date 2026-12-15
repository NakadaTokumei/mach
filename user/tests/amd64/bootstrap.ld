/* Static test executable; the Phase 6.6 loader consumes its PT_LOAD headers. */
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x40000000;
    .text : { KEEP(*(.text.start)) *(.text .text.*) *(.rodata .rodata.*) } :text
    ASSERT(SIZEOF(.text) <= 0x10000, "Bootstrap text exceeds test aperture")
    . = 0x40010000;
    .data : { QUAD(0); *(.data .data.*) } :data
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :data
    ASSERT(. <= 0x40011000, "Bootstrap data exceeds test page")
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
