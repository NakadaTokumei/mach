/* A separate server image: no shared bootstrap text or data. */
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); tls PT_TLS FLAGS(4); }
SECTIONS {
    . = 0x41000000;
    .text : { KEEP(*(.text.start)) *(.text .text.*) *(.rodata .rodata.*) } :text
    ASSERT(. <= 0x41005000, "boot server text exceeds aperture")
    . = 0x41005000;
    .data : { QUAD(0); *(.data .data.*) } :data
    .tdata : { *(.tdata .tdata.*) } :data :tls
    .tbss (NOLOAD) : { *(.tbss .tbss.*) } :data :tls
    . = ADDR(.tbss) + SIZEOF(.tbss);
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :data
    ASSERT(. <= 0x41006000, "boot server data exceeds aperture")
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
