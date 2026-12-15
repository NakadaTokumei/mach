#ifndef MACH_LOADER_H
#define MACH_LOADER_H

#include <mach/mach_types.h>
#include <stddef.h>

/* Static AMD64 ELF launcher. No filesystem, interpreter or process table. */
#define MACH_ELF_STACK_TOP 0x70000000UL
#define MACH_ELF_STACK_SIZE (64UL * 1024)
#define MACH_ELF_MAX_ARGS 32
#define MACH_ELF_MAX_IMAGE (64UL * 1024 * 1024)

struct mach_elf_task {
  mach_port_t task;
  mach_port_t thread;
};

/* Launch an immutable image using NULL-terminated argv/envp vectors.
 * The new task does not inherit the caller's address space. Bootstrap is
 * explicitly selected (NULL clears it); use a public or otherwise appropriate
 * capability, not an admin port. Exception/registered ports retain original
 * task_create inheritance semantics.
 *
 * Ownership: out must not contain existing owned handles. On success the
 * caller owns both send rights. On failure, any handles left in out require
 * cleanup; successful rollback leaves it empty.
 *
 * This API does not wait for process exit or return an exit status. */
kern_return_t mach_elf_launch(const void *image, size_t size,
                              const char *const argv[],
                              const char *const envp[], mach_port_t bootstrap,
                              struct mach_elf_task *out);

/* Stop a live task and release its rights. Retry termination if it fails;
 * if stopping succeeded but a right could not be dropped, use release. */
kern_return_t mach_elf_terminate(struct mach_elf_task *child);

/* Drop the owned names (including dead names) without stopping a task. */
kern_return_t mach_elf_release(struct mach_elf_task *child);

#endif
