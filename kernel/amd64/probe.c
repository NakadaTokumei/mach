/* Architecture and Mach pmap bring-up: no full VM/IPC/scheduler startup. */
#include <machine/console.h>
#include <machine/cpu.h>
#include <machine/descriptor.h>
#include <machine/trap.h>

extern int amd64_primitives_test(void);
extern int amd64_machine_test(void);
extern int amd64_trap_test(void);
extern int amd64_pmap_hardware_test(unsigned int multiboot_info);
extern int amd64_mach_pmap_hardware_test(unsigned int multiboot_info);
extern const char boot_stack_top[];

static int long_mode_active(void)
{
    uint64_t cr0, cr4;
    uint32_t eax, edx;

    __asm__ volatile("mov %%cr0,%0" : "=r"(cr0));
    __asm__ volatile("mov %%cr4,%0" : "=r"(cr4));
    __asm__ volatile("rdmsr" : "=a"(eax), "=d"(edx) : "c"(0xc0000080));
    return (cr0 & (1UL << 31)) && (cr4 & (1UL << 5)) && (eax & (1U << 10));
}

void amd64_probe_main(unsigned int multiboot_info)
{
    amd64_console_init();
    amd64_console_puts("Mach MK83A amd64: entering architecture probe\r\n");
    if (!long_mode_active())
        goto fail;

    amd64_descriptor_init((uintptr_t)boot_stack_top);
    amd64_trap_init();
    if (!amd64_trap_test())
        goto fail;
    amd64_console_puts("amd64 GDT/TSS/IDT and #BP/#UD/#GP: PASS\r\n");

    if (!amd64_primitives_test() || !amd64_machine_test())
        goto fail;
    amd64_console_puts("amd64 cooperative context switch: PASS\r\n");
    if (!amd64_pmap_hardware_test(multiboot_info))
        goto fail;
    if (!amd64_mach_pmap_hardware_test(multiboot_info))
        goto fail;
    amd64_console_puts("Mach MK83A amd64: architecture probe PASS\r\n");
    amd64_outl(0xf4, 0x10); /* optional QEMU isa-debug-exit */
    amd64_halt();
fail:
    amd64_console_puts("Mach MK83A amd64: architecture probe FAIL\r\n");
    amd64_outl(0xf4, 0x11);
    amd64_halt();
}
