#ifndef MACH_AMD64_PMAP_H
#define MACH_AMD64_PMAP_H

#include <stdint.h>
#include <stddef.h>

#define AMD64_PAGE_SIZE 4096UL
#ifdef AMD64_VM_NATIVE_TEST
/* Linux user-space model only: do not use this base in boot images. */
#define AMD64_DIRECT_BASE UINT64_C(0x0000400000000000)
#else
#define AMD64_DIRECT_BASE UINT64_C(0xffff800000000000)
#endif
#define AMD64_DIRECT_SIZE UINT64_C(0x40000000)
#define AMD64_PMAP_READ  1U
#define AMD64_PMAP_WRITE 2U
#define AMD64_PMAP_EXEC  4U
#define AMD64_PMAP_USER  8U

/* The bootstrap allocator and all table pages must be accessible by identity
 * address. The same interface permits an unprivileged test allocator. */
struct amd64_page_ops {
    uintptr_t (*allocate)(void *arg);
    void (*release)(void *arg, uintptr_t pa);
    uint64_t *(*access)(void *arg, uintptr_t pa);
    void *arg;
};

/* Mach VM uses an opaque pmap handle. */
struct amd64_pmap;
typedef struct amd64_pmap *pmap_t;
#define PMAP_NULL ((pmap_t)0)

struct amd64_pmap {
    uintptr_t root;
    struct amd64_page_ops pages;
    size_t resident_count; /* ordinary 4 KiB mappings only */
    int nx;
    int shares_kernel; /* borrowed high PML4 slot; owner outlives this map */
};

/* Single CPU, caller serializes changes. Never destroy an active map.
 * Standalone roots own supervisor-only low and high bootstrap aliases.
 * Shared roots borrow the high alias and its kernel slot. Bootstrap aliases
 * are permanent until owner destruction and cannot be edited here. */
int amd64_pmap_create(struct amd64_pmap *map,
                      const struct amd64_page_ops *pages, int nx);
/* Share the owner's direct-map PML4 slot (512 GiB, supervisor leaves).
 * The owner must outlive every child. Other high slots remain private. */
int amd64_pmap_create_shared(struct amd64_pmap *map,
                             struct amd64_pmap *owner);
#define AMD64_KERNEL_SLOT_END (AMD64_DIRECT_BASE + UINT64_C(0x8000000000))
#define AMD64_PMAP_ACCESSED 0x20U
#define AMD64_PMAP_DIRTY    0x40U
unsigned int amd64_pmap_leaf_attributes(struct amd64_pmap *map, uintptr_t va,
                                        unsigned int clear);
void amd64_pmap_destroy(struct amd64_pmap *map);
int amd64_pmap_enter(struct amd64_pmap *map, uintptr_t va,
                     uintptr_t pa, unsigned int prot);
int amd64_pmap_remove(struct amd64_pmap *map, uintptr_t va);
/* Only restrict existing permissions, never grant new access. */
int amd64_pmap_protect(struct amd64_pmap *map, uintptr_t va,
                       unsigned int prot);
int amd64_pmap_extract(const struct amd64_pmap *map, uintptr_t va,
                       uintptr_t *pa, unsigned int *prot);
/* Called by the hardware adapter after editing an active mapping. */
void amd64_pmap_activate(const struct amd64_pmap *map);
void amd64_pmap_invalidate(uintptr_t va);
int amd64_pmap_enable_protection(void);
#endif
