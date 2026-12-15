/* Independent static service; guard page follows the data aperture. */
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x43000000;
    .text : { KEEP(*(.text.start)) *(.text .text.*) *(.rodata .rodata.*) } :text
    ASSERT(SIZEOF(.text) <= 0x10000, "exception_server text exceeds test aperture")
    . = 0x43010000;
    .data : { QUAD(0); *(.data .data.*) } :data
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :data
    ASSERT(. <= 0x43011000, "exception_server data exceeds test page")
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
