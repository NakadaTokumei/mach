#ifndef MACH_AMD64_USER_ELF_H
#define MACH_AMD64_USER_ELF_H
#include <mach/mach_types.h>
#include <stddef.h>

/* Static ELF64/AMD64, page-aligned non-overlapping PT_LOAD segments.
 * Caller owns a fresh task and destroys it on any failure. */
kern_return_t amd64_elf_validate(const void *, size_t, vm_offset_t, vm_offset_t, vm_offset_t *);
kern_return_t amd64_elf_load(task_t, const void *, size_t, vm_offset_t, vm_offset_t, vm_offset_t *);
/* CRT entry uses top - MACH_STARTUP_STACK_SIZE and accepts static PT_TLS. */
kern_return_t amd64_elf_load_startup(task_t, const void *, size_t, vm_offset_t, vm_offset_t, vm_offset_t *);
#endif
