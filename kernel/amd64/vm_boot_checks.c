/* Shared checks: actual original VM allocator code, in QEMU or Linux model. */
#include <machine/console.h>
#include <machine/mach_pmap.h>
#include <machine/physmem.h>
#include <mach/vm_param.h>
#include <kern/kalloc.h>
#include <vm/vm_kern.h>
#include <vm/vm_page.h>
#include <vm/vm_map.h>
#include <vm/vm_object.h>

extern void vm_mem_bootstrap(void);
extern void sched_init(void);
extern void amd64_vm_boot_thread_init(void);
extern _Noreturn void amd64_vm_boot_fail(const char *message);

static void require(int condition, const char *message)
{
    if (!condition)
        amd64_vm_boot_fail(message);
}

static void test_allocators(void)
{
    vm_offset_t a, b;
    int before = vm_page_free_count;
    vm_page_t page = vm_page_grab();
    require(page != VM_PAGE_NULL && amd64_physmem_is_vm_owned(page->phys_addr),
        "vm_page_grab ownership");
    require(vm_page_free_count == before - 1, "vm_page_grab count");
    vm_page_release(page);
    require(vm_page_free_count == before, "vm_page_release count");
    amd64_console_puts("Mach VM: vm_page grab/release PASS\r\n");

    a = kalloc(64);
    b = kalloc(64);
    require(a && b && a != b, "kalloc small");
    *(volatile uint64_t *)a = 0x0123456789abcdefUL;
    *(volatile uint64_t *)b = 0xfedcba9876543210UL;
    require(*(volatile uint64_t *)a == 0x0123456789abcdefUL, "kalloc alias");
    kfree(a, 64);
    require(kalloc(64) == a, "kalloc free list reuse");
    kfree(a, 64);
    kfree(b, 64);
    amd64_console_puts("Mach VM: kalloc/kfree PASS\r\n");

    /* The collectable 8 KiB zone grows through real kmem_alloc_wired. */
    before = vm_page_free_count;
    a = kalloc(8192);
    require(a && vm_page_free_count == before - 2, "collectable zone growth");
    *(volatile uint64_t *)(a + 8192 - 8) = 0xabcdef;
    require(*(volatile uint64_t *)(a + 8192 - 8) == 0xabcdef, "zone contents");
    kfree(a, 8192);
    require(kalloc(8192) == a, "collectable zone reuse");
    kfree(a, 8192);
    require(vm_page_free_count == before - 2, "zone retains backing until collection");
    amd64_console_puts("Mach VM: collectable zone growth/reuse PASS\r\n");

    /* Above kalloc_max the original kalloc uses its wired submap directly. */
    before = vm_page_free_count;
    a = kalloc(5 * PAGE_SIZE);
    require(a && vm_page_free_count == before - 5, "large kalloc");
    *(volatile uint64_t *)(a + 4 * PAGE_SIZE) = 0xaabbccdd;
    require(*(volatile uint64_t *)(a + 4 * PAGE_SIZE) == 0xaabbccdd, "large kalloc contents");
    kfree(a, 5 * PAGE_SIZE);
    require(vm_page_free_count == before && !pmap_access(kernel_pmap, a), "large kfree");
    amd64_console_puts("Mach VM: large kalloc/kfree PASS\r\n");

    before = vm_page_free_count;
    struct pmap_statistics stats_before, stats_after;
    pmap_statistics(kernel_pmap, &stats_before);
    require(kmem_alloc_wired(kernel_map, &a, 2 * PAGE_SIZE) == KERN_SUCCESS,
        "kmem_alloc_wired");
    require(a >= AMD64_DIRECT_BASE + AMD64_DIRECT_SIZE, "kernel VA");
    *(volatile uint64_t *)a = 0x11223344;
    *(volatile uint64_t *)(a + PAGE_SIZE) = 0x55667788;
    vm_offset_t pa = pmap_extract(kernel_pmap, a);
    vm_offset_t pb = pmap_extract(kernel_pmap, a + PAGE_SIZE);
    require(pa != pb && amd64_physmem_is_vm_owned(pa) && amd64_physmem_is_vm_owned(pb),
        "wired physical isolation and ownership");
    require(*(volatile uint64_t *)a == 0x11223344, "wired contents");
    require(vm_page_free_count == before - 2, "wired allocation count");
    pmap_statistics(kernel_pmap, &stats_after);
    require(stats_after.resident_count == stats_before.resident_count + 2 &&
        stats_after.wired_count == stats_before.wired_count + 2, "pmap wiring count");
    kmem_free(kernel_map, a, 2 * PAGE_SIZE);
    require(!pmap_access(kernel_pmap, a) && !pmap_access(kernel_pmap, a + PAGE_SIZE),
        "kmem_free mapping removal");
    require(vm_page_free_count == before, "kmem_free page return");

    /* Split an existing map entry and free its middle page independently. */
    require(kmem_alloc_wired(kernel_map, &a, 3 * PAGE_SIZE) == KERN_SUCCESS,
        "three-page allocation");
    *(volatile uint64_t *)a = 1;
    *(volatile uint64_t *)(a + 2 * PAGE_SIZE) = 3;
    kmem_free(kernel_map, a + PAGE_SIZE, PAGE_SIZE);
    require(!pmap_access(kernel_pmap, a + PAGE_SIZE) &&
        *(volatile uint64_t *)a == 1 && *(volatile uint64_t *)(a + 2 * PAGE_SIZE) == 3,
        "map split isolation");
    require(vm_page_free_count == before - 2, "map split accounting");
    kmem_free(kernel_map, a, PAGE_SIZE);
    kmem_free(kernel_map, a + 2 * PAGE_SIZE, PAGE_SIZE);
    require(vm_page_free_count == before, "map split reclamation");
    pmap_statistics(kernel_pmap, &stats_after);
    require(stats_after.resident_count == stats_before.resident_count &&
        stats_after.wired_count == stats_before.wired_count, "pmap reclamation count");
    amd64_console_puts("Mach VM: kmem_alloc_wired/kmem_free PASS\r\n");
}

void amd64_vm_boot_checks(void)
{
    amd64_vm_boot_thread_init();
    sched_init();
    vm_mem_bootstrap();
    require(kernel_map != VM_MAP_NULL && kernel_object != VM_OBJECT_NULL &&
        vm_page_free_count > 0 && pmap_free_pages() == 0, "VM bootstrap invariants");
    amd64_console_puts("Mach VM: vm_mem_bootstrap complete\r\n");
    test_allocators();
}
