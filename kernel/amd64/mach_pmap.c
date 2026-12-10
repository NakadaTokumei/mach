/* CMU Mach VM-facing pmap adapter for the initial uniprocessor amd64 port.
 * The hardware engine owns page tables; VM owns data pages. Metadata is
 * bounded boot storage until the kernel zone allocator is available. */
#include <machine/mach_pmap.h>
#include <machine/physmem.h>

#define MAP_LIMIT 128U
#define PV_LIMIT 65536U
#define PHYS_PAGES (AMD64_DIRECT_SIZE / AMD64_PAGE_SIZE)
#define ATTR_MASK (AMD64_PMAP_ACCESSED | AMD64_PMAP_DIRTY)

struct pv_entry;
struct mach_map {
    struct amd64_pmap hw; /* pmap_t points to this first member */
    struct pv_entry *mappings;
    unsigned int references;
    unsigned int wired;
};

/* Two lists: a virtual map's mappings and every alias of a physical page.
 * Back-links allow deletion without walking either list. */
struct pv_entry {
    struct mach_map *map;
    uintptr_t va, pa;
    struct pv_entry *map_next, **map_prev;
    struct pv_entry *phys_next, **phys_prev;
    int wired;
};

static struct mach_map maps[MAP_LIMIT];
static struct pv_entry entries[PV_LIMIT];
static struct pv_entry *physical[PHYS_PAGES];
static unsigned char attributes[PHYS_PAGES];
static struct pv_entry *free_entries;
static unsigned int next_entry;
static pmap_t active_map;
static int initialized;
static void (*switch_root)(const struct amd64_pmap *);
static void (*flush_page)(uintptr_t);
pmap_t kernel_pmap;

/* pmap_enter has no error return in MK83A. Do not silently lose mappings
 * if an invariant or the bounded bring-up pool is exhausted. */
static _Noreturn void pmap_failure(void)
{
    __builtin_trap();
}

static struct mach_map *state(pmap_t map)
{
    return (struct mach_map *)map;
}

static int tracked_pa(uintptr_t pa)
{
    return amd64_physmem_is_vm_owned(pa);
}

static int valid_va(pmap_t map, uintptr_t va)
{
    if (va & (AMD64_PAGE_SIZE - 1))
        return 0;
    if (map == kernel_pmap)
        return va >= AMD64_DIRECT_BASE + AMD64_DIRECT_SIZE && va < AMD64_KERNEL_SLOT_END;
    return va >= AMD64_DIRECT_SIZE && va < UINT64_C(0x0000800000000000);
}

static unsigned int hardware_prot(pmap_t map, vm_prot_t prot)
{
    if (!prot || (prot & ~VM_PROT_ALL))
        pmap_failure();
    /* x86 cannot express write-only or execute-only mappings. */
    return (unsigned int)prot | AMD64_PMAP_READ |
        (map == kernel_pmap ? 0 : AMD64_PMAP_USER);
}

static void invalidate(pmap_t map, uintptr_t va)
{
    if (active_map && (map == active_map || map == kernel_pmap))
        flush_page(va);
}

static struct pv_entry *lookup(struct mach_map *map, uintptr_t va)
{
    uintptr_t pa;
    if (!amd64_pmap_extract(&map->hw, va, &pa, 0))
        return 0;
    if (tracked_pa(pa)) {
        for (struct pv_entry *pv = physical[pa / AMD64_PAGE_SIZE]; pv; pv = pv->phys_next)
            if (pv->map == map && pv->va == va)
                return pv;
    } else {
        for (struct pv_entry *pv = map->mappings; pv; pv = pv->map_next)
            if (pv->va == va)
                return pv;
    }
    return 0;
}

static struct pv_entry *allocate_entry(void)
{
    struct pv_entry *pv;
    if (free_entries) {
        pv = free_entries;
        free_entries = pv->map_next;
    } else if (next_entry < PV_LIMIT) {
        pv = &entries[next_entry++];
    } else {
        pmap_failure();
    }
    *pv = (struct pv_entry){0};
    return pv;
}

static void link_entry(struct pv_entry *pv, struct mach_map *map,
    uintptr_t va, uintptr_t pa, int wired)
{
    pv->map = map;
    pv->va = va;
    pv->pa = pa;
    pv->wired = wired;
    pv->map_next = map->mappings;
    pv->map_prev = &map->mappings;
    if (pv->map_next)
        pv->map_next->map_prev = &pv->map_next;
    map->mappings = pv;
    if (tracked_pa(pa)) {
        struct pv_entry **head = &physical[pa / AMD64_PAGE_SIZE];
        pv->phys_next = *head;
        pv->phys_prev = head;
        if (*head)
            (*head)->phys_prev = &pv->phys_next;
        *head = pv;
    }
    map->wired += wired;
}

static void unlink_entry(struct pv_entry *pv)
{
    *pv->map_prev = pv->map_next;
    if (pv->map_next)
        pv->map_next->map_prev = pv->map_prev;
    if (pv->phys_prev) {
        *pv->phys_prev = pv->phys_next;
        if (pv->phys_next)
            pv->phys_next->phys_prev = pv->phys_prev;
    }
    pv->map->wired -= pv->wired;
    pv->map_next = free_entries;
    free_entries = pv;
}

static void save_attributes(struct pv_entry *pv)
{
    if (tracked_pa(pv->pa))
        attributes[pv->pa / AMD64_PAGE_SIZE] |=
            amd64_pmap_leaf_attributes(&pv->map->hw, pv->va, 0);
}

static void remove_entry(struct pv_entry *pv)
{
    pmap_t map = &pv->map->hw;
    save_attributes(pv);
    if (!amd64_pmap_remove(map, pv->va))
        pmap_failure();
    invalidate(map, pv->va);
    unlink_entry(pv);
}

int amd64_mach_pmap_bootstrap(const struct amd64_page_ops *ops, size_t table_pages,
    void (*activate)(const struct amd64_pmap *), void (*invalidate_page)(uintptr_t))
{
    if (kernel_pmap || !ops || !activate || !invalidate_page || table_pages < 5 ||
        !amd64_physmem_reserve_tables(table_pages))
        return 0;
    if (!amd64_pmap_create(&maps[0].hw, ops, 1))
        return 0; /* physical split is one-way; boot must stop on failure */
    maps[0].references = 1;
    kernel_pmap = &maps[0].hw;
    switch_root = activate;
    flush_page = invalidate_page;
    active_map = kernel_pmap;
    switch_root(kernel_pmap);
    return 1;
}

/* Reuse original VM bootstrap code: it consumes physical frames through
 * pmap_next_page, mapping stolen pages before handing the rest to vm_page. */
unsigned int pmap_free_pages(void)
{
    return initialized ? 0 : (unsigned int)amd64_physmem_vm_count();
}

boolean_t pmap_next_page(vm_offset_t *pa)
{
    if (!pa || initialized || !kernel_pmap)
        return 0;
    *pa = amd64_physmem_take_vm_page();
    return *pa != 0;
}

void pmap_virtual_space(vm_offset_t *start, vm_offset_t *end)
{
    *start = AMD64_DIRECT_BASE + AMD64_DIRECT_SIZE;
    *end = AMD64_KERNEL_SLOT_END;
}

void pmap_init(void)
{
    if (!kernel_pmap)
        pmap_failure();
    amd64_physmem_finish_vm();
    initialized = 1;
}

pmap_t pmap_kernel(void)
{
    return kernel_pmap;
}

pmap_t pmap_create(vm_size_t size)
{
    if (size)
        return PMAP_NULL; /* Mach software-only maps have no hardware pmap. */
    if (!kernel_pmap)
        pmap_failure();
    for (unsigned int i = 1; i < MAP_LIMIT; ++i) {
        if (maps[i].references)
            continue;
        if (!amd64_pmap_create_shared(&maps[i].hw, kernel_pmap))
            pmap_failure();
        maps[i].references = 1;
        return &maps[i].hw;
    }
    pmap_failure(); /* MI vm_map expects a real map for size == 0. */
}

void pmap_reference(pmap_t map)
{
    if (map && map != kernel_pmap)
        ++state(map)->references;
}

void pmap_destroy(pmap_t map)
{
    if (!map || map == kernel_pmap)
        return;
    struct mach_map *m = state(map);
    if (!m->references)
        pmap_failure();
    if (--m->references)
        return;
    if (map == active_map)
        pmap_failure();
    while (m->mappings)
        remove_entry(m->mappings);
    amd64_pmap_destroy(map);
}

void pmap_enter(pmap_t map, vm_offset_t va, vm_offset_t pa, vm_prot_t prot, boolean_t wired)
{
    if (!map)
        return;
    if (!valid_va(map, va) || (pa & (AMD64_PAGE_SIZE - 1)) ||
        amd64_physmem_is_table_pool(pa))
        pmap_failure();
    struct mach_map *m = state(map);
    struct pv_entry *old = lookup(m, va);
    if (old && old->pa != pa)
        save_attributes(old);
    if (!amd64_pmap_enter(map, va, pa, hardware_prot(map, prot)))
        pmap_failure();
    invalidate(map, va);
    if (old && old->pa == pa) {
        m->wired = m->wired - old->wired + !!wired;
        old->wired = !!wired;
        return;
    }
    if (old)
        unlink_entry(old);
    link_entry(allocate_entry(), m, va, pa, !!wired);
}

void pmap_remove(pmap_t map, vm_offset_t start, vm_offset_t end)
{
    if (!map || start >= end)
        return;
    struct pv_entry *pv = state(map)->mappings;
    while (pv) {
        struct pv_entry *next = pv->map_next;
        if (pv->va >= start && pv->va < end)
            remove_entry(pv);
        pv = next;
    }
}

static void restrict_entry(struct pv_entry *pv, vm_prot_t prot)
{
    pmap_t map = &pv->map->hw;
    unsigned int old;
    if (!(prot & VM_PROT_READ)) {
        remove_entry(pv);
        return;
    }
    if (!amd64_pmap_extract(map, pv->va, 0, &old))
        pmap_failure();
    unsigned int allowed = old & hardware_prot(map, prot);
    /* Restrictions never grant a permission that was absent. */
    if (!amd64_pmap_protect(map, pv->va, allowed))
        pmap_failure();
    invalidate(map, pv->va);
}

void pmap_protect(pmap_t map, vm_offset_t start, vm_offset_t end, vm_prot_t prot)
{
    if (!map || start >= end)
        return;
    struct pv_entry *pv = state(map)->mappings;
    while (pv) {
        struct pv_entry *next = pv->map_next;
        if (pv->va >= start && pv->va < end)
            restrict_entry(pv, prot);
        pv = next;
    }
}

void pmap_page_protect(vm_offset_t pa, vm_prot_t prot)
{
    if (!tracked_pa(pa) || prot == VM_PROT_ALL)
        return;
    struct pv_entry *pv = physical[pa / AMD64_PAGE_SIZE];
    while (pv) {
        struct pv_entry *next = pv->phys_next;
        if (!(prot & VM_PROT_READ) && pv->wired)
            pmap_failure(); /* VM must unwire before page-wide removal. */
        restrict_entry(pv, prot);
        pv = next;
    }
}

void pmap_change_wiring(pmap_t map, vm_offset_t va, boolean_t wired)
{
    if (!map)
        return;
    struct pv_entry *pv = lookup(state(map), va);
    if (!pv)
        pmap_failure();
    pv->map->wired = pv->map->wired - pv->wired + !!wired;
    pv->wired = !!wired;
}

vm_offset_t pmap_extract(pmap_t map, vm_offset_t va)
{
    uintptr_t pa = 0;
    if (map)
        amd64_pmap_extract(map, va, &pa, 0);
    return pa;
}

boolean_t pmap_access(pmap_t map, vm_offset_t va)
{
    return map && amd64_pmap_extract(map, va, 0, 0);
}

static unsigned int page_attributes(uintptr_t pa, unsigned int clear)
{
    if (!tracked_pa(pa))
        return 0;
    unsigned char *saved = &attributes[pa / AMD64_PAGE_SIZE];
    unsigned int result = *saved;
    for (struct pv_entry *pv = physical[pa / AMD64_PAGE_SIZE]; pv; pv = pv->phys_next) {
        result |= amd64_pmap_leaf_attributes(&pv->map->hw, pv->va, clear);
        if (clear)
            invalidate(&pv->map->hw, pv->va);
    }
    *saved = result & ~clear & ATTR_MASK;
    return result;
}

void pmap_clear_reference(vm_offset_t pa)
{
    (void)page_attributes(pa, AMD64_PMAP_ACCESSED);
}

void pmap_clear_modify(vm_offset_t pa)
{
    (void)page_attributes(pa, AMD64_PMAP_DIRTY);
}

boolean_t pmap_is_referenced(vm_offset_t pa)
{
    return !!(page_attributes(pa, 0) & AMD64_PMAP_ACCESSED);
}

boolean_t pmap_is_modified(vm_offset_t pa)
{
    return !!(page_attributes(pa, 0) & AMD64_PMAP_DIRTY);
}

int pmap_resident_count(pmap_t map)
{
    return map ? (int)map->resident_count : 0;
}

void pmap_statistics(pmap_t map, pmap_statistics_t stats)
{
    stats->resident_count = pmap_resident_count(map);
    stats->wired_count = map ? state(map)->wired : 0;
}

void pmap_activate(pmap_t map, struct thread *thread, int cpu)
{
    (void)thread;
    if (cpu || !kernel_pmap)
        pmap_failure();
    pmap_t next = map ? map : kernel_pmap;
    if (next == active_map)
        return; /* Threads in the same address space need no CR3 reload. */
    active_map = next;
    switch_root(next);
}

pmap_t amd64_mach_pmap_current(void)
{
    return active_map;
}

void pmap_deactivate(pmap_t map, struct thread *thread, int cpu)
{
    if (cpu)
        pmap_failure();
    if (map == active_map && map != kernel_pmap)
        pmap_activate(kernel_pmap, thread, cpu);
}

void pmap_zero_page(vm_offset_t pa)
{
    if (!tracked_pa(pa))
        pmap_failure();
    uint64_t *page = kernel_pmap->pages.access(kernel_pmap->pages.arg, pa);
    for (unsigned int i = 0; i < AMD64_PAGE_SIZE / sizeof(*page); ++i)
        page[i] = 0;
}

void pmap_copy_page(vm_offset_t src, vm_offset_t dst)
{
    if (!tracked_pa(src) || !tracked_pa(dst))
        pmap_failure();
    uint64_t *from = kernel_pmap->pages.access(kernel_pmap->pages.arg, src);
    uint64_t *to = kernel_pmap->pages.access(kernel_pmap->pages.arg, dst);
    for (unsigned int i = 0; i < AMD64_PAGE_SIZE / sizeof(*to); ++i)
        to[i] = from[i];
}

/* MK83A intel pmap treats these as hints. The VM fault path installs the
 * destination mappings; wiring is accounted by pmap_enter/change_wiring. */
void pmap_pageable(pmap_t map, vm_offset_t start, vm_offset_t end, boolean_t pageable)
{
    (void)map;
    (void)start;
    (void)end;
    (void)pageable;
}

void pmap_collect(pmap_t map)
{
    (void)map; /* empty tables reclaimed eagerly */
}

void pmap_copy(pmap_t dst, pmap_t src, vm_offset_t dst_addr, vm_size_t len, vm_offset_t src_addr)
{
    (void)dst;
    (void)src;
    (void)dst_addr;
    (void)len;
    (void)src_addr;
}

vm_offset_t pmap_phys_address(int frame)
{
    return (vm_offset_t)frame * AMD64_PAGE_SIZE;
}

int pmap_phys_to_frame(vm_offset_t pa)
{
    return (int)(pa / AMD64_PAGE_SIZE);
}

kern_return_t pmap_attribute(pmap_t map, vm_offset_t addr, vm_size_t size,
    vm_machine_attribute_t attr, vm_machine_attribute_val_t *value)
{
    (void)map;
    (void)addr;
    (void)size;
    (void)attr;
    (void)value;
    return KERN_INVALID_ARGUMENT;
}

int amd64_mach_pmap_shutdown(void)
{
    if (!kernel_pmap)
        return 0;
    for (unsigned int i = 1; i < MAP_LIMIT; ++i)
        if (maps[i].references)
            return 0;
    active_map = 0; /* caller already restored independent bootstrap CR3 */
    while (maps[0].mappings)
        remove_entry(maps[0].mappings);
    amd64_pmap_destroy(kernel_pmap);
    maps[0].references = 0;
    kernel_pmap = 0;
    initialized = 0;
    for (size_t i = 0; i < PHYS_PAGES; ++i)
        attributes[i] = 0;
    return 1;
}
