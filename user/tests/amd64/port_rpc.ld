/* Static test executable; the Phase 6.6 loader consumes its PT_LOAD headers. */
ENTRY(_start)
PHDRS { text PT_LOAD FLAGS(5); data PT_LOAD FLAGS(6); }
SECTIONS {
    . = 0x40000000;
    .text : { KEEP(*(.text.start)) *(.text .text.*) *(.rodata .rodata.*) } :text
    ASSERT(SIZEOF(.text) <= 0x8000, "RPC text exceeds test aperture")
    . = 0x40008000;
    .data : {
        QUAD(0); /* Native trap bridge, hardware image remains zero. */
        rpc_device_master = .;
        QUAD(0); /* Loader-granted device master capability. */
        *(.data .data.*)
    } :data
    .bss (NOLOAD) : { *(.bss .bss.*) *(COMMON) } :data
    ASSERT(. <= 0x40009000, "RPC data exceeds test page")
    /DISCARD/ : { *(.eh_frame*) *(.note*) *(.comment*) }
}
