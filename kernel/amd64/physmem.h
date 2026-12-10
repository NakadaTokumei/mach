#ifndef MACH_AMD64_PHYSMEM_H
#define MACH_AMD64_PHYSMEM_H

#include <machine/pmap.h>

/* Bootstrap/table-pool allocator. Limit allocations to the identity mapped GiB.
 * Firmware-reserved ranges win over overlapping available ranges. */
int amd64_physmem_init(unsigned int multiboot_info, uintptr_t image_end);
size_t amd64_physmem_free_count(void);
const void *amd64_physmem_boot_module(size_t *size);
int amd64_physmem_bootstrap_mode(void);
uintptr_t amd64_physmem_alloc(void);
int amd64_physmem_free(uintptr_t pa);
/* One-way ownership split: only the reserved pool remains allocatable by
 * amd64_physmem_alloc/free. VM pages can never return to that pool. */
int amd64_physmem_reserve_tables(size_t count);
size_t amd64_physmem_vm_count(void);
uintptr_t amd64_physmem_take_vm_page(void);
int amd64_physmem_is_vm_owned(uintptr_t pa);
int amd64_physmem_is_table_pool(uintptr_t pa);
void amd64_physmem_finish_vm(void);
extern const struct amd64_page_ops amd64_physmem_ops;

/* Parse the Multiboot memory map independently of privileged CPU state.
 * The caller must supply a readable buffer and reserve all live boot data. */
int amd64_physmem_init_map(const void *buffer, size_t length, uintptr_t floor);
#endif
