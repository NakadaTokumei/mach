/* Phase 5.5: original VM, IPC and cooperative scheduler bootstrap. */
#include <machine/console.h>
#include <machine/cpu.h>
#include <machine/descriptor.h>
#include <machine/trap.h>
#include <machine/mach_pmap.h>
#include <machine/physmem.h>

extern const char boot_stack_top[], __bss_end[];
extern void amd64_vm_boot_checks(void);
extern void amd64_ipc_boot_checks(void);
extern _Noreturn void amd64_sched_boot_checks(void);
extern _Noreturn void amd64_vm_boot_fail(const char *message);

static void require(int condition, const char *message)
{
    if (!condition)
        amd64_vm_boot_fail(message);
}


void amd64_vm_boot_main(unsigned int multiboot_info)
{
    amd64_console_init();
    amd64_console_puts("Mach MK83A amd64: VM / IPC / scheduler kernel entry\r\n");
    amd64_descriptor_init((uintptr_t)boot_stack_top);
    amd64_trap_init();
    require(amd64_physmem_init(multiboot_info, (uintptr_t)__bss_end), "physical memory");
    require(amd64_pmap_enable_protection(), "NX/WP support");
    size_t reserve = amd64_physmem_free_count() / 8;
    if (reserve > 4096) reserve = 4096;
    require(amd64_mach_pmap_bootstrap(&amd64_physmem_ops, reserve,
        amd64_pmap_activate, amd64_pmap_invalidate), "Mach pmap bootstrap");
    amd64_vm_boot_checks();
    amd64_ipc_boot_checks();
    amd64_sched_boot_checks();
}
