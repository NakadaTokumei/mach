#ifndef MACH_AMD64_STARTUP_H
#define MACH_AMD64_STARTUP_H

/* Static ELF entry: argc, argv[], NULL, envp[], NULL, auxiliary pairs.
 * The preloaded service ABI additionally passes a local port name in RDI.
 * These are Mach-private auxiliary tags, not Linux process semantics. */
#define MACH_STARTUP_STACK_SIZE 128
#define MACH_AT_NULL 0
#define MACH_AT_PAGESZ 6
#define MACH_AT_TLS_IMAGE 0x6000
#define MACH_AT_TLS_FILESZ 0x6001
#define MACH_AT_TLS_MEMSZ 0x6002
#define MACH_AT_TLS_ALIGN 0x6003
#define MACH_TLS_MAX_SIZE (1024 * 1024)
#define MACH_TLS_MAX_ALIGN 4096

#endif
