#include <machine/pmap.h>

#define PTE_PRESENT UINT64_C(0x001)
#define PTE_WRITE   UINT64_C(0x002)
#define PTE_USER    UINT64_C(0x004)
#define PTE_LARGE   UINT64_C(0x080)
#define PTE_NX      (UINT64_C(1) << 63)
#define PTE_ADDRESS UINT64_C(0x000ffffffffff000)
#define TABLE_SIZE 512U
#define LARGE_SIZE UINT64_C(0x200000)

static const unsigned int shifts[] = {39, 30, 21, 12};

static unsigned int index_at(uintptr_t va, unsigned int level)
{
    return (va >> shifts[level]) & (TABLE_SIZE - 1);
}

static int canonical(uintptr_t va)
{
    return va < UINT64_C(0x0000800000000000) || va >= AMD64_DIRECT_BASE;
}

static int editable(uintptr_t va)
{
    return canonical(va) && !(va & (AMD64_PAGE_SIZE - 1)) &&
        va >= AMD64_DIRECT_SIZE &&
        !(va >= AMD64_DIRECT_BASE && va - AMD64_DIRECT_BASE < AMD64_DIRECT_SIZE);
}

static uint64_t *table(const struct amd64_pmap *map, uintptr_t pa)
{
    return map->pages.access(map->pages.arg, pa);
}

static uintptr_t new_table(struct amd64_pmap *map)
{
    uintptr_t pa = map->pages.allocate(map->pages.arg);
    if (pa) {
        uint64_t *entries = table(map, pa);
        for (unsigned int i = 0; i < TABLE_SIZE; ++i)
            entries[i] = 0;
    }
    return pa;
}

static void free_tree(struct amd64_pmap *map, uintptr_t pa, unsigned int level)
{
    uint64_t *entries = table(map, pa);
    if (level < 3) {
        for (unsigned int i = 0; i < TABLE_SIZE; ++i) {
            uint64_t entry = entries[i];
            if (level == 0 && map->shares_kernel && i == index_at(AMD64_DIRECT_BASE, 0))
                continue;
            if ((entry & PTE_PRESENT) && !(entry & PTE_LARGE))
                free_tree(map, entry & PTE_ADDRESS, level + 1);
        }
    }
    map->pages.release(map->pages.arg, pa);
}

static int empty_table(const uint64_t *entries)
{
    for (unsigned int i = 0; i < TABLE_SIZE; ++i)
        if (entries[i] & PTE_PRESENT)
            return 0;
    return 1;
}

/* Install a separate PDPT and PD for each permanent 1 GiB alias. Parent
 * entries permit user traversal; the large leaves themselves forbid it. */
static int bootstrap_alias(struct amd64_pmap *map, uintptr_t base)
{
    uint64_t *root = table(map, map->root);
    uintptr_t pdpt = new_table(map);
    if (!pdpt)
        return 0;
    root[index_at(base, 0)] = pdpt | PTE_PRESENT | PTE_WRITE | PTE_USER;
    uintptr_t pd = new_table(map);
    if (!pd)
        return 0;
    table(map, pdpt)[index_at(base, 1)] = pd | PTE_PRESENT | PTE_WRITE | PTE_USER;
    uint64_t *entries = table(map, pd);
    for (unsigned int i = 0; i < TABLE_SIZE; ++i)
        entries[i] = i * LARGE_SIZE | PTE_PRESENT | PTE_WRITE | PTE_LARGE;
    return 1;
}

int amd64_pmap_create(struct amd64_pmap *map,
                      const struct amd64_page_ops *pages, int nx)
{
    if (!map || !pages || !pages->allocate || !pages->release || !pages->access)
        return 0;
    *map = (struct amd64_pmap){ .pages = *pages, .nx = !!nx };
    map->root = new_table(map);
    if (!map->root)
        return 0;
    if (!bootstrap_alias(map, 0) || !bootstrap_alias(map, AMD64_DIRECT_BASE)) {
        amd64_pmap_destroy(map);
        return 0;
    }
    return 1;
}

int amd64_pmap_create_shared(struct amd64_pmap *map, struct amd64_pmap *owner)
{
    if (!owner || !owner->root || owner->shares_kernel)
        return 0;
    *map = (struct amd64_pmap){ .pages = owner->pages, .nx = owner->nx };
    map->root = new_table(map);
    if (!map->root)
        return 0;
    if (!bootstrap_alias(map, 0)) {
        amd64_pmap_destroy(map);
        return 0;
    }
    unsigned int slot = index_at(AMD64_DIRECT_BASE, 0);
    table(map, map->root)[slot] = table(owner, owner->root)[slot];
    map->shares_kernel = 1;
    return 1;
}

static int map_editable(const struct amd64_pmap *map, uintptr_t va)
{
    return editable(va) && !(map->shares_kernel && va >= AMD64_DIRECT_BASE &&
                            va < AMD64_KERNEL_SLOT_END);
}

void amd64_pmap_destroy(struct amd64_pmap *map)
{
    if (map->root)
        free_tree(map, map->root, 0);
    map->root = 0;
    map->resident_count = 0;
}

/* Record the parent links so allocation failure and removal can reclaim
 * empty page-table branches without touching existing mappings. */
struct walk_path {
    uintptr_t pa[4];
    uint64_t *link[3];
};

static void prune(struct amd64_pmap *map, struct walk_path *path,
                  unsigned int level)
{
    while (level > 0 && empty_table(table(map, path->pa[level]))) {
        *path->link[level - 1] = 0;
        map->pages.release(map->pages.arg, path->pa[level]);
        --level;
    }
}

static uint64_t *walk(struct amd64_pmap *map, uintptr_t va, int create,
                      struct walk_path *path)
{
    path->pa[0] = map->root;
    for (unsigned int level = 0; level < 3; ++level) {
        uint64_t *entry = &table(map, path->pa[level])[index_at(va, level)];
        path->link[level] = entry;
        if (!(*entry & PTE_PRESENT)) {
            if (!create)
                return 0;
            uintptr_t pa = new_table(map);
            if (!pa) {
                prune(map, path, level);
                return 0;
            }
            *entry = pa | PTE_PRESENT | PTE_WRITE | PTE_USER;
        }
        if (*entry & PTE_LARGE)
            return 0;
        path->pa[level + 1] = *entry & PTE_ADDRESS;
    }
    return &table(map, path->pa[3])[index_at(va, 3)];
}

static int valid_prot(const struct amd64_pmap *map, uintptr_t va, unsigned int prot)
{
    return (prot & AMD64_PMAP_READ) && !(prot & ~15U) &&
        ((prot & AMD64_PMAP_EXEC) || map->nx) &&
        (!(prot & AMD64_PMAP_USER) || va < AMD64_DIRECT_BASE);
}

static uint64_t leaf_flags(const struct amd64_pmap *map, unsigned int prot)
{
    uint64_t flags = PTE_PRESENT;
    if (prot & AMD64_PMAP_WRITE) flags |= PTE_WRITE;
    if (prot & AMD64_PMAP_USER) flags |= PTE_USER;
    if (map->nx && !(prot & AMD64_PMAP_EXEC)) flags |= PTE_NX;
    return flags;
}

static unsigned int decode_prot(uint64_t entry)
{
    unsigned int prot = AMD64_PMAP_READ;
    if (entry & PTE_WRITE) prot |= AMD64_PMAP_WRITE;
    if (entry & PTE_USER) prot |= AMD64_PMAP_USER;
    if (!(entry & PTE_NX)) prot |= AMD64_PMAP_EXEC;
    return prot;
}

int amd64_pmap_enter(struct amd64_pmap *map, uintptr_t va,
                     uintptr_t pa, unsigned int prot)
{
    struct walk_path path;
    if (!map->root || !map_editable(map, va) || (pa & ~PTE_ADDRESS) ||
        !valid_prot(map, va, prot))
        return 0;
    uint64_t *entry = walk(map, va, 1, &path);
    if (!entry)
        return 0;
    if (!(*entry & PTE_PRESENT))
        ++map->resident_count;
    uint64_t history = 0;
    if ((*entry & PTE_PRESENT) && (*entry & PTE_ADDRESS) == pa)
        history = *entry & (AMD64_PMAP_ACCESSED | AMD64_PMAP_DIRTY);
    *entry = pa | leaf_flags(map, prot) | history;
    return 1;
}

int amd64_pmap_remove(struct amd64_pmap *map, uintptr_t va)
{
    struct walk_path path;
    if (!map->root || !map_editable(map, va))
        return 0;
    uint64_t *entry = walk(map, va, 0, &path);
    if (!entry || !(*entry & PTE_PRESENT))
        return 1;
    *entry = 0;
    --map->resident_count;
    prune(map, &path, 3);
    return 1;
}

int amd64_pmap_protect(struct amd64_pmap *map, uintptr_t va, unsigned int prot)
{
    struct walk_path path;
    if (!map->root || !map_editable(map, va))
        return 0;
    if (prot == 0)
        return amd64_pmap_remove(map, va);
    if (!valid_prot(map, va, prot))
        return 0;
    uint64_t *entry = walk(map, va, 0, &path);
    if (!entry || !(*entry & PTE_PRESENT) || (prot & ~decode_prot(*entry)))
        return 0;
    /* Preserve accessed/dirty and other hardware-maintained state. */
    *entry = (*entry & ~(PTE_WRITE | PTE_USER | PTE_NX)) | leaf_flags(map, prot);
    return 1;
}

int amd64_pmap_extract(const struct amd64_pmap *map, uintptr_t va,
                       uintptr_t *pa, unsigned int *prot)
{
    if (!map->root || !canonical(va))
        return 0;
    uintptr_t current = map->root;
    unsigned int effective = 15U;
    for (unsigned int level = 0; level < 4; ++level) {
        uint64_t entry = table(map, current)[index_at(va, level)];
        if (!(entry & PTE_PRESENT))
            return 0;
        effective &= decode_prot(entry);
        if (level == 3 || (level == 2 && (entry & PTE_LARGE))) {
            uintptr_t mask = (UINT64_C(1) << shifts[level]) - 1;
            if (pa) *pa = (entry & PTE_ADDRESS & ~mask) | (va & mask);
            if (prot) *prot = effective;
            return 1;
        }
        current = entry & PTE_ADDRESS;
    }
    return 0;
}

/* Only ordinary leaves are tracked; permanent bootstrap aliases are excluded. */
unsigned int amd64_pmap_leaf_attributes(struct amd64_pmap *map, uintptr_t va,
                                        unsigned int clear)
{
    struct walk_path path;
    if (!map->root || !map_editable(map, va))
        return 0;
    uint64_t *entry = walk(map, va, 0, &path);
    if (!entry || !(*entry & PTE_PRESENT))
        return 0;
    unsigned int mask = AMD64_PMAP_ACCESSED | AMD64_PMAP_DIRTY;
    unsigned int old = *entry & mask;
    *entry &= ~(uint64_t)(clear & mask);
    return old;
}
