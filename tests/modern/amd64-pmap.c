/* Native model tests: simulated physical page numbers, real page-table code. */
#include <machine/pmap.h>
#include <machine/physmem.h>

#define POOL_PAGES 24U
#define TEST_VA UINT64_C(0x40000000)
#define RW (AMD64_PMAP_READ | AMD64_PMAP_WRITE)
#define RX (AMD64_PMAP_READ | AMD64_PMAP_EXEC)
static uint64_t pool[POOL_PAGES][512];
static unsigned int used[POOL_PAGES];
static unsigned int live, limit;

static uintptr_t allocate(void *arg)
{
    (void)arg;
    if (live >= limit)
        return 0;
    for (unsigned int i = 0; i < POOL_PAGES; ++i) {
        if (!used[i]) {
            used[i] = 1;
            ++live;
            return (i + 1) * AMD64_PAGE_SIZE;
        }
    }
    return 0;
}

static void release(void *arg, uintptr_t pa)
{
    (void)arg;
    unsigned int i = pa / AMD64_PAGE_SIZE - 1;
    if (i >= POOL_PAGES || !used[i])
        __builtin_trap();
    used[i] = 0;
    --live;
}

static uint64_t *access(void *arg, uintptr_t pa)
{
    (void)arg;
    unsigned int i = pa / AMD64_PAGE_SIZE - 1;
    if (i >= POOL_PAGES || !used[i])
        __builtin_trap();
    return pool[i];
}

static const struct amd64_page_ops ops = {allocate, release, access, 0};

static int translation(struct amd64_pmap *map, uintptr_t va,
                       uintptr_t expected, unsigned int permissions)
{
    uintptr_t pa;
    unsigned int prot;
    return amd64_pmap_extract(map, va, &pa, &prot) &&
        pa == expected && prot == permissions;
}

static int physmem_test(void)
{
    /* Multiboot mmap entry: size, base, length, type (packed little endian). */
    const uint32_t entries[][6] = {
        {20, 0x1000, 0, 0x9000, 0, 1},
        {20, 0x3001, 0, 1, 0, 2},
        {20, 0x40000000, 0, 0x1000, 0, 1},
        {20, 0xa001, 0, 0x1fff, 0, 1},
    };
    if (!amd64_physmem_init_map(entries, sizeof(entries), 0x2001) ||
        amd64_physmem_free_count() != 7)
        return 0;
    uintptr_t first = amd64_physmem_alloc();
    if (first != 0x4000 || !amd64_physmem_free(first) || amd64_physmem_free(first) ||
        amd64_physmem_alloc() != first || amd64_physmem_free(0x3000))
        return 0;
    for (unsigned int i = 0; i < 6; ++i)
        if (!amd64_physmem_alloc()) return 0;
    return !amd64_physmem_alloc() && !amd64_physmem_free_count() &&
        !amd64_physmem_init_map(entries, sizeof(entries) - 1, 0) &&
        !amd64_physmem_free_count();
}

int amd64_pmap_model_test(void)
{
    struct amd64_pmap a, b;
    if (!physmem_test()) return 0;
    /* Test creation rollback at every possible initial allocation failure. */
    for (limit = 0; limit < 5; ++limit)
        if (amd64_pmap_create(&a, &ops, 1) || live) return 0;
    limit = POOL_PAGES;
    if (!amd64_pmap_create(&a, &ops, 1) || !amd64_pmap_create(&b, &ops, 1) || live != 10)
        return 0;
    if (!translation(&a, 0x123456, 0x123456, RW | AMD64_PMAP_EXEC) ||
        !translation(&a, AMD64_DIRECT_BASE + 0x345678, 0x345678, RW | AMD64_PMAP_EXEC) ||
        amd64_pmap_enter(&a, 0x1000, 0x2000, RW) ||
        amd64_pmap_enter(&a, AMD64_DIRECT_BASE, 0x2000, RW) ||
        amd64_pmap_enter(&a, UINT64_C(0x800000000000), 0x2000, RW) ||
        amd64_pmap_enter(&a, TEST_VA + 1, 0x2000, RW) ||
        amd64_pmap_enter(&a, TEST_VA, 0x2001, RW)) return 0;
    /* Force a failure after allocating one intermediate table. */
    limit = live + 1;
    if (amd64_pmap_enter(&a, TEST_VA, 0x5000, RW) || live != 10) return 0;
    limit = POOL_PAGES;
    if (!amd64_pmap_enter(&a, TEST_VA, 0x5000, RW | AMD64_PMAP_USER) ||
        !amd64_pmap_enter(&b, TEST_VA, 0x6000, RX) ||
        !translation(&a, TEST_VA + 7, 0x5007, RW | AMD64_PMAP_USER) ||
        !translation(&b, TEST_VA, 0x6000, RX) ||
        !amd64_pmap_enter(&a, TEST_VA + AMD64_PAGE_SIZE, 0, RW) ||
        !translation(&a, TEST_VA + AMD64_PAGE_SIZE, 0, RW) || a.resident_count != 2)
        return 0;
    if (!amd64_pmap_protect(&a, TEST_VA, AMD64_PMAP_READ) ||
        amd64_pmap_protect(&a, TEST_VA, RW) ||
        !translation(&a, TEST_VA, 0x5000, AMD64_PMAP_READ) ||
        !amd64_pmap_enter(&a, TEST_VA, 0x7000, RW) || a.resident_count != 2 ||
        !translation(&a, TEST_VA, 0x7000, RW) ||
        !amd64_pmap_remove(&a, TEST_VA) || amd64_pmap_extract(&a, TEST_VA, 0, 0) ||
        !amd64_pmap_remove(&a, TEST_VA + AMD64_PAGE_SIZE) || a.resident_count || live != 12)
        return 0;
    /* A different PML4 slot requires three fresh tables. Check rollback
     * after each allocation, and high-half supervisor permissions. */
    const uintptr_t high = UINT64_C(0xffff808000000000);
    for (unsigned int budget = 0; budget < 3; ++budget) {
        limit = 12 + budget;
        if (amd64_pmap_enter(&a, high, 0x8000, RW) || live != 12)
            return 0;
    }
    limit = POOL_PAGES;
    if (amd64_pmap_enter(&a, high, 0x8000, RW | AMD64_PMAP_USER) ||
        !amd64_pmap_enter(&a, high, 0x8000, RW) ||
        !translation(&a, high + 4095, 0x8fff, RW) ||
        !amd64_pmap_remove(&a, high) || live != 12)
        return 0;
    amd64_pmap_destroy(&a);
    amd64_pmap_destroy(&b);
    if (live || !amd64_pmap_create(&a, &ops, 0))
        return 0;
    /* Without NX hardware, refuse promises of non-executable memory. */
    if (amd64_pmap_enter(&a, TEST_VA, 0x5000, RW) ||
        !amd64_pmap_enter(&a, TEST_VA, 0x5000, RX) ||
        !translation(&a, TEST_VA, 0x5000, RX))
        return 0;
    amd64_pmap_destroy(&a);
    return live == 0;
}
