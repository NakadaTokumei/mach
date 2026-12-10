#include <machine/console.h>
#include <machine/cpu.h>
#include <machine/physmem.h>
#include <machine/trap.h>

#define TEST_VA UINT64_C(0x40000000)
#define TEST_VALUE_A UINT64_C(0x1122334455667788)
#define TEST_VALUE_B UINT64_C(0x8877665544332211)
#define RW (AMD64_PMAP_READ | AMD64_PMAP_WRITE)
#define PF_PRESENT 1U
#define PF_WRITE 2U
#define PF_INSTRUCTION 16U

extern const char __bss_end[];
extern void amd64_pmap_test_write(uintptr_t va);
extern void amd64_pmap_test_read(uintptr_t va);
extern void amd64_pmap_test_exec(uintptr_t va);
extern const char amd64_pmap_write_fault[], amd64_pmap_write_resume[];
extern const char amd64_pmap_read_fault[], amd64_pmap_read_resume[];
extern const char amd64_pmap_exec_resume[];

static unsigned int faults;

static int fault_handler(struct amd64_trap_frame *frame)
{
    if (frame->cs != AMD64_KERNEL_CS || amd64_read_cr2() != TEST_VA)
        return 0;
    switch (faults) {
    case 0:
        if (frame->rip != (uintptr_t)amd64_pmap_write_fault ||
            frame->error != (PF_PRESENT | PF_WRITE)) return 0;
        frame->rip = (uintptr_t)amd64_pmap_write_resume;
        break;
    case 1:
        if (frame->rip != TEST_VA ||
            frame->error != (PF_PRESENT | PF_INSTRUCTION)) return 0;
        frame->rip = (uintptr_t)amd64_pmap_exec_resume;
        break;
    case 2:
        if (frame->rip != (uintptr_t)amd64_pmap_read_fault || frame->error != 0)
            return 0;
        frame->rip = (uintptr_t)amd64_pmap_read_resume;
        break;
    default:
        return 0;
    }
    ++faults;
    return 1;
}

static int test_mappings(struct amd64_pmap *a, struct amd64_pmap *b,
                         uintptr_t pa, uintptr_t pb)
{
    volatile uint64_t *mapped = (volatile uint64_t *)TEST_VA;
    volatile uint64_t *direct = (volatile uint64_t *)(AMD64_DIRECT_BASE + pa);
    if (!amd64_pmap_enter(a, TEST_VA, pa, RW) ||
        !amd64_pmap_enter(b, TEST_VA, pb, RW)) return 0;

    amd64_pmap_activate(a);
    *mapped = TEST_VALUE_A;
    if (*direct != TEST_VALUE_A) return 0;
    amd64_pmap_activate(b);
    *mapped = TEST_VALUE_B;
    amd64_pmap_activate(a);
    if (*mapped != TEST_VALUE_A || *(volatile uint64_t *)pb != TEST_VALUE_B)
        return 0;
    amd64_console_puts("amd64 pmap CR3 isolation and high direct alias: PASS\r\n");

    if (!amd64_pmap_protect(a, TEST_VA, AMD64_PMAP_READ)) return 0;
    amd64_pmap_invalidate(TEST_VA);
    faults = 0;
    amd64_trap_set_handler(AMD64_TRAP_PF, fault_handler);
    amd64_pmap_test_write(TEST_VA);
    if (faults != 1 || *mapped != TEST_VALUE_A) return 0;
    /* A RET instruction is harmless if NX is accidentally not enforced. */
    *(volatile unsigned char *)pa = 0xc3;
    amd64_pmap_test_exec(TEST_VA);
    if (faults != 2) return 0;
    if (!amd64_pmap_remove(a, TEST_VA)) return 0;
    amd64_pmap_invalidate(TEST_VA);
    amd64_pmap_test_read(TEST_VA);
    if (faults != 3) return 0;
    amd64_console_puts("amd64 pmap RO/NX/unmapped #PF and TLB: PASS\r\n");
    return 1;
}

int amd64_pmap_hardware_test(unsigned int multiboot_info)
{
    struct amd64_pmap boot = {0}, a = {0}, b = {0};
    uintptr_t pa = 0, pb = 0;
    int result = 0;
    __asm__ volatile("mov %%cr3,%0" : "=r"(boot.root));
    if (!amd64_physmem_init(multiboot_info, (uintptr_t)__bss_end)) {
        amd64_console_puts("amd64 physmem: invalid or unavailable Multiboot memory map\r\n");
        return 0;
    }
    size_t initial = amd64_physmem_free_count();
    amd64_console_puts("amd64 physmem free pages: ");
    amd64_console_hex(initial);
    amd64_console_puts("\r\n");
    if (!amd64_pmap_enable_protection()) {
        amd64_console_puts("amd64 pmap: CPU lacks NX support\r\n");
        return 0;
    }
    pa = amd64_physmem_alloc();
    pb = amd64_physmem_alloc();
    if (!pa || !pb || !amd64_pmap_create(&a, &amd64_physmem_ops, 1) ||
        !amd64_pmap_create(&b, &amd64_physmem_ops, 1)) goto cleanup;
    result = test_mappings(&a, &b, pa, pb);
cleanup:
    amd64_pmap_activate(&boot);
    amd64_trap_set_handler(AMD64_TRAP_PF, 0);
    amd64_pmap_destroy(&a);
    amd64_pmap_destroy(&b);
    if (pa && !amd64_physmem_free(pa)) result = 0;
    if (pb && !amd64_physmem_free(pb)) result = 0;
    if (amd64_physmem_free_count() != initial) result = 0;
    if (result) amd64_console_puts("amd64 pmap page-table reclamation: PASS\r\n");
    return result;
}
