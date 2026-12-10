/* Real CR3 and accessed/dirty test. Called after the Phase 4 probe. */
#include <machine/mach_pmap.h>
#include <machine/physmem.h>
#include <machine/console.h>

extern const char __bss_end[];
#define USER_VA 0x40000000UL
#define KERNEL_VA (AMD64_DIRECT_BASE + AMD64_DIRECT_SIZE)

int amd64_mach_pmap_hardware_test(unsigned int multiboot_info)
{
    struct amd64_pmap boot = {0};
    __asm__ volatile("mov %%cr3,%0" : "=r"(boot.root));
    if (!amd64_physmem_init(multiboot_info, (uintptr_t)__bss_end) ||
        !amd64_pmap_enable_protection())
        return 0;
    size_t reserve = amd64_physmem_free_count() / 8;
    if (reserve > 4096) reserve = 4096;
    if (!amd64_mach_pmap_bootstrap(&amd64_physmem_ops, reserve,
        amd64_pmap_activate, amd64_pmap_invalidate)) return 0;
    vm_offset_t pa, pb;
    if (!pmap_next_page(&pa) || !pmap_next_page(&pb) || amd64_physmem_free(pa)) return 0;
    pmap_t a = pmap_create(0), b = pmap_create(0);
    if (!a || !b) return 0;
    pmap_enter(a, USER_VA, pa, VM_PROT_DEFAULT, TRUE);
    pmap_enter(b, USER_VA, pa, VM_PROT_DEFAULT, FALSE);
    pmap_activate(a, 0, 0);
    pmap_enter(kernel_pmap, KERNEL_VA, pb, VM_PROT_DEFAULT, TRUE);
    volatile uint64_t *user = (volatile uint64_t *)USER_VA;
    volatile uint64_t *shared = (volatile uint64_t *)KERNEL_VA;
    *user = 0x12345678;
    *shared = 0xabcdef;
    if (!pmap_is_modified(pa) || !pmap_is_referenced(pa)) return 0;
    pmap_clear_modify(pa);
    pmap_clear_reference(pa);
    if (pmap_is_modified(pa) || pmap_is_referenced(pa)) return 0;
    *user = 0x11223344;
    if (!pmap_is_modified(pa) || !pmap_is_referenced(pa)) return 0;
    pmap_activate(b, 0, 0);
    if (*user != 0x11223344 || *shared != 0xabcdef) return 0;
    pmap_page_protect(pa, VM_PROT_READ);
    unsigned int prot;
    if (!amd64_pmap_extract(a, USER_VA, 0, &prot) || (prot & AMD64_PMAP_WRITE) ||
        !amd64_pmap_extract(b, USER_VA, 0, &prot) || (prot & AMD64_PMAP_WRITE)) return 0;
    pmap_change_wiring(a, USER_VA, FALSE);
    pmap_page_protect(pa, VM_PROT_NONE);
    if (pmap_access(a, USER_VA) || pmap_access(b, USER_VA) || !pmap_is_modified(pa)) return 0;
    pmap_activate(kernel_pmap, 0, 0);
    pmap_destroy(a);
    pmap_destroy(b);
    if (*shared != 0xabcdef) return 0;
    pmap_remove(kernel_pmap, KERNEL_VA, KERNEL_VA + 4096);
    amd64_pmap_activate(&boot);
    if (!amd64_mach_pmap_shutdown() || amd64_physmem_free_count() != reserve) return 0;
    amd64_console_puts("Mach pmap adapter shared CR3 / PV / hardware A-D / ownership: PASS\r\n");
    return 1;
}
