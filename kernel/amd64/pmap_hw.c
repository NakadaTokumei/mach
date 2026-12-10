#include <machine/pmap.h>

/* Single CPU only, PCID and global mappings are not enabled. The caller
 * must invalidate after a change and before reusing any removed data page.
 * Table pages may be reused only with interrupts disabled until flush. */
void amd64_pmap_activate(const struct amd64_pmap *map)
{
    __asm__ volatile("mov %0,%%cr3" : : "r"(map->root) : "memory");
}

void amd64_pmap_invalidate(uintptr_t va)
{
    __asm__ volatile("invlpg (%0)" : : "r"(va) : "memory");
}

int amd64_pmap_enable_protection(void)
{
    uint32_t a, b, c, d;
    uintptr_t cr0;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                     : "a"(0x80000000U), "c"(0));
    if (a < 0x80000001U)
        return 0;
    __asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d)
                     : "a"(0x80000001U), "c"(0));
    if (!(d & (1U << 20)))
        return 0;
    __asm__ volatile("rdmsr" : "=a"(a), "=d"(d) : "c"(0xc0000080U));
    a |= 1U << 11; /* EFER.NXE */
    __asm__ volatile("wrmsr" : : "a"(a), "d"(d), "c"(0xc0000080U) : "memory");
    __asm__ volatile("mov %%cr0,%0" : "=r"(cr0));
    cr0 |= 1UL << 16; /* CR0.WP: enforce RO pages at CPL0 */
    __asm__ volatile("mov %0,%%cr0" : : "r"(cr0) : "memory");
    return 1;
}
