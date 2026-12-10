#ifndef MACH_AMD64_MACH_PMAP_H
#define MACH_AMD64_MACH_PMAP_H

#include <machine/pmap.h>
#include <mach/machine/vm_types.h>
#include <mach/boolean.h>
#include <mach/vm_prot.h>
#include <mach/vm_statistics.h>
#include <mach/vm_attributes.h>
#include <mach/kern_return.h>

/* UP bring-up. Call with interrupts disabled; no PCID/global translations.
 * NXE and CR0.WP must already be enabled for hardware use.
 * The physical allocator must be initialized and have no outstanding pages.
 * Hooks permit testing the same adapter without privileged instructions. */
int amd64_mach_pmap_bootstrap(const struct amd64_page_ops *ops, size_t table_pages,
    void (*activate)(const struct amd64_pmap *), void (*invalidate)(uintptr_t));
int amd64_mach_pmap_shutdown(void); /* probe only: caller first switches CR3 */

struct thread;
extern pmap_t kernel_pmap;
pmap_t pmap_kernel(void);
pmap_t pmap_create(vm_size_t size);
void pmap_reference(pmap_t map);
void pmap_destroy(pmap_t map);
void pmap_enter(pmap_t map, vm_offset_t va, vm_offset_t pa, vm_prot_t prot, boolean_t wired);
void pmap_remove(pmap_t map, vm_offset_t start, vm_offset_t end);
void pmap_protect(pmap_t map, vm_offset_t start, vm_offset_t end, vm_prot_t prot);
void pmap_page_protect(vm_offset_t pa, vm_prot_t prot);
void pmap_change_wiring(pmap_t map, vm_offset_t va, boolean_t wired);
vm_offset_t pmap_extract(pmap_t map, vm_offset_t va);
boolean_t pmap_access(pmap_t map, vm_offset_t va);
void pmap_clear_reference(vm_offset_t pa);
void pmap_clear_modify(vm_offset_t pa);
boolean_t pmap_is_referenced(vm_offset_t pa);
boolean_t pmap_is_modified(vm_offset_t pa);
int pmap_resident_count(pmap_t map);
void pmap_statistics(pmap_t map, pmap_statistics_t stats);
void pmap_activate(pmap_t map, struct thread *thread, int cpu);
pmap_t amd64_mach_pmap_current(void);
void pmap_deactivate(pmap_t map, struct thread *thread, int cpu);
#define PMAP_ACTIVATE(map, th, cpu) pmap_activate((map), (th), (cpu))
#define PMAP_DEACTIVATE(map, th, cpu) pmap_deactivate((map), (th), (cpu))
#define PMAP_CONTEXT(map, th) ((void)0)

unsigned int pmap_free_pages(void);
boolean_t pmap_next_page(vm_offset_t *pa);
void pmap_virtual_space(vm_offset_t *start, vm_offset_t *end);
void pmap_init(void);
/* Implemented by the original vm_resident.c (MACHINE_PAGES is not set). */
vm_offset_t pmap_steal_memory(vm_size_t size);
void pmap_startup(vm_offset_t *start, vm_offset_t *end);
void pmap_zero_page(vm_offset_t pa);
void pmap_copy_page(vm_offset_t src, vm_offset_t dst);
void pmap_pageable(pmap_t map, vm_offset_t start, vm_offset_t end, boolean_t pageable);
void pmap_collect(pmap_t map);
void pmap_copy(pmap_t dst, pmap_t src, vm_offset_t dst_addr, vm_size_t len, vm_offset_t src_addr);
vm_offset_t pmap_phys_address(int frame);
int pmap_phys_to_frame(vm_offset_t pa);
kern_return_t pmap_attribute(pmap_t map, vm_offset_t addr, vm_size_t size,
    vm_machine_attribute_t attr, vm_machine_attribute_val_t *value);
#endif
