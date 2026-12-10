/* Native regression test. Emulate the hardware's A/D bit writes explicitly. */
#include <machine/mach_pmap.h>
#include <machine/physmem.h>
#include <stdio.h>
#include <stdlib.h>

#define PAGES 160U
#define USER_VA 0x40000000UL
#define KERNEL_VA (AMD64_DIRECT_BASE + AMD64_DIRECT_SIZE)
#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "mach pmap check failed at line %d: %s\n", __LINE__, #test); \
    exit(1); } } while (0)
static uint64_t memory[PAGES + 1][512];
static pmap_t current;
static unsigned int flushes;

static uintptr_t allocate(void *arg) { (void)arg; return amd64_physmem_alloc(); }
static void release(void *arg, uintptr_t pa) { (void)arg; CHECK(amd64_physmem_free(pa)); }
static uint64_t *access(void *arg, uintptr_t pa)
{
    (void)arg;
    CHECK(pa && pa / AMD64_PAGE_SIZE <= PAGES && !(pa & 4095));
    return memory[pa / AMD64_PAGE_SIZE];
}
static void activate(const struct amd64_pmap *map) { current = (pmap_t)map; }
static void invalidate(uintptr_t va) { (void)va; CHECK(current); ++flushes; }
static const struct amd64_page_ops ops = {allocate, release, access, 0};

static uint64_t *leaf(pmap_t map, uintptr_t va)
{
    uintptr_t pa = map->root;
    for (unsigned int shift = 39; shift > 12; shift -= 9) {
        uint64_t pte = access(0, pa)[(va >> shift) & 511];
        CHECK((pte & 1) && !(pte & 128));
        pa = pte & UINT64_C(0x000ffffffffff000);
    }
    return &access(0, pa)[(va >> 12) & 511];
}

int main(void)
{
    const uint32_t mmap[][6] = {{20, 4096, 0, PAGES * 4096, 0, 1}};
    CHECK(amd64_physmem_init_map(mmap, sizeof(mmap), 4096));
    uintptr_t allocated = amd64_physmem_alloc();
    CHECK(allocated && !amd64_physmem_reserve_tables(40));
    CHECK(amd64_physmem_free(allocated));
    CHECK(amd64_mach_pmap_bootstrap(&ops, 40, activate, invalidate));
    CHECK(current == kernel_pmap && pmap_free_pages() == PAGES - 40);
    CHECK(amd64_physmem_free_count() == 35);
    vm_offset_t start, end, pa, pb, pc;
    pmap_virtual_space(&start, &end);
    CHECK(start == KERNEL_VA && end == AMD64_KERNEL_SLOT_END);
    CHECK(pmap_next_page(&pa) && pmap_next_page(&pb) && pmap_next_page(&pc));
    CHECK(pa == 41 * 4096 && pb == pa + 4096 && pc == pb + 4096);
    CHECK(!amd64_physmem_free(pa) && pmap_free_pages() == PAGES - 43);
    /* Consume all VM-owned pages, which never return to the table pool. */
    vm_offset_t extra;
    unsigned int n = 0;
    while (pmap_next_page(&extra)) { CHECK(extra > pc && !amd64_physmem_free(extra)); ++n; }
    CHECK(n == PAGES - 43 && !pmap_free_pages());
    pmap_init();
    CHECK(!pmap_next_page(&extra));
    CHECK(!pmap_create(1));
    pmap_t a = pmap_create(0), b = pmap_create(0);
    CHECK(a && b && a != b);
    pmap_enter(a, USER_VA, pa, VM_PROT_DEFAULT, TRUE);
    pmap_enter(b, USER_VA, pb, VM_PROT_DEFAULT, FALSE);
    pmap_enter(b, USER_VA + 4096, pa, VM_PROT_DEFAULT, FALSE);
    pmap_activate(b, 0, 0);
    unsigned int before = flushes;
    pmap_enter(kernel_pmap, start, pc, VM_PROT_DEFAULT, TRUE);
    CHECK(flushes == before + 1 && pmap_extract(a, start + 17) == pc + 17 &&
        pmap_extract(b, start) == pc);
    unsigned int permissions;
    CHECK(amd64_pmap_extract(b, start, 0, &permissions) && !(permissions & AMD64_PMAP_USER));
    CHECK(!amd64_pmap_enter(b, start, pa, AMD64_PMAP_READ));
    CHECK(pmap_extract(a, USER_VA + 9) == pa + 9 && pmap_extract(b, USER_VA) == pb);
    struct pmap_statistics stats;
    pmap_statistics(a, &stats);
    CHECK(stats.resident_count == 1 && stats.wired_count == 1);
    pmap_change_wiring(a, USER_VA, FALSE);
    pmap_statistics(a, &stats);
    CHECK(stats.wired_count == 0);
    *leaf(a, USER_VA) |= AMD64_PMAP_ACCESSED;
    *leaf(b, USER_VA + 4096) |= AMD64_PMAP_DIRTY;
    CHECK(pmap_is_referenced(pa) && pmap_is_modified(pa));
    pmap_enter(a, USER_VA, pa, VM_PROT_DEFAULT, TRUE);
    CHECK(pmap_is_referenced(pa));
    pmap_page_protect(pa, VM_PROT_READ);
    CHECK(!(*leaf(a, USER_VA) & 2) && !(*leaf(b, USER_VA + 4096) & 2));
    CHECK(*leaf(b, USER_VA) & 2);
    pmap_protect(a, USER_VA, USER_VA + 4096, VM_PROT_ALL);
    CHECK(!(*leaf(a, USER_VA) & 2));
    pmap_clear_reference(pa);
    CHECK(!pmap_is_referenced(pa) && pmap_is_modified(pa));
    pmap_enter(b, USER_VA + 4096, pb, VM_PROT_DEFAULT, TRUE);
    CHECK(pmap_is_modified(pa) && !pmap_is_modified(pb));
    pmap_clear_modify(pa);
    CHECK(!pmap_is_modified(pa));
    pmap_change_wiring(b, USER_VA + 4096, FALSE);
    pmap_page_protect(pb, VM_PROT_NONE);
    CHECK(!pmap_access(b, USER_VA) && !pmap_access(b, USER_VA + 4096));
    pmap_statistics(b, &stats);
    CHECK(!stats.resident_count && !stats.wired_count);
    pmap_remove(a, USER_VA, USER_VA + 4096);
    CHECK(!pmap_access(a, USER_VA));
    access(0, pa)[511] = 123;
    pmap_copy_page(pa, pb);
    CHECK(access(0, pb)[511] == 123);
    pmap_zero_page(pb);
    CHECK(!access(0, pb)[511]);
    pmap_reference(a);
    pmap_destroy(a);
    CHECK(a->root);
    pmap_destroy(a);
    pmap_deactivate(b, 0, 0);
    CHECK(current == kernel_pmap);
    pmap_destroy(b);
    CHECK(pmap_extract(kernel_pmap, start) == pc);
    pmap_remove(kernel_pmap, start, start + 4096);
    CHECK(amd64_physmem_free_count() == 35);
    /* Exhaust the private-root pool and ensure failed creation rolls back. */
    struct amd64_pmap many[128];
    unsigned int count = 0;
    while (count < 128 && amd64_pmap_create_shared(&many[count], kernel_pmap))
        ++count;
    CHECK(count > 0 && count < 128);
    while (count) amd64_pmap_destroy(&many[--count]);
    CHECK(amd64_physmem_free_count() == 35);
    current = 0;
    CHECK(amd64_mach_pmap_shutdown() && amd64_physmem_free_count() == 40);
    /* Finish a partial handoff: unclaimed frames are safe to repurpose. */
    CHECK(amd64_physmem_init_map(mmap, sizeof(mmap), 4096));
    CHECK(amd64_mach_pmap_bootstrap(&ops, 40, activate, invalidate));
    CHECK(pmap_next_page(&pa) && amd64_physmem_is_vm_owned(pa));
    pmap_init();
    CHECK(!pmap_free_pages() && !amd64_physmem_is_table_pool(pa));
    CHECK(amd64_physmem_free_count() == PAGES - 6);
    CHECK(!amd64_physmem_free(pa));
    current = 0;
    CHECK(amd64_mach_pmap_shutdown() && amd64_physmem_free_count() == PAGES - 1);
    puts("Mach pmap ownership / shared kernel / PV / A-D / wiring / lifecycle: PASS");
    return 0;
}
