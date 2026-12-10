/* User page faults use the original Mach VM resolver. No privileged
 * fault recovery, exception RPC or external pager protocol is added here. */
#include <machine/user.h>
#include <machine/cpu.h>
#include <machine/console.h>
#include <machine/mach_pmap.h>
#include <machine/machspl.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <mach/vm_param.h>

extern kern_return_t vm_fault(vm_map_t, vm_offset_t, vm_prot_t,
    boolean_t, boolean_t, void (*)(void));
extern _Noreturn void amd64_vm_boot_fail(const char *message);

#define PF_WRITE   (1U << 1)
#define PF_USER    (1U << 2)
#define PF_RSVD    (1U << 3)
#define PF_FETCH   (1U << 4)

/* Can block. The running thread owns a reference to its task/map; the
 * original vm_fault handles object references and map version retries. */
kern_return_t amd64_user_fault_resolve(vm_offset_t address, vm_prot_t access)
{
    vm_map_t map = current_map();
    if (address < VM_MIN_ADDRESS || address >= VM_MAX_ADDRESS)
        return KERN_INVALID_ADDRESS;
    if (!map || map == kernel_map ||
        vm_map_pmap(map) != amd64_mach_pmap_current())
        return KERN_INVALID_TASK;
    if (!access || (access & ~VM_PROT_ALL))
        return KERN_INVALID_ARGUMENT;

    kern_return_t result = vm_fault(map, trunc_page(address), access,
        FALSE, FALSE, 0);
    if (result != KERN_SUCCESS)
        return result;

    /* Do not return to an instruction which would fault indefinitely if
     * the MD mapping did not actually acquire the requested permission. */
    unsigned int required = AMD64_PMAP_USER | AMD64_PMAP_READ;
    if (access & VM_PROT_WRITE)
        required |= AMD64_PMAP_WRITE;
    if (access & VM_PROT_EXECUTE)
        required |= AMD64_PMAP_EXEC;
    unsigned int prot;
    spl_t s = splhigh();
    int valid = current_map() == map &&
        vm_map_pmap(map) == amd64_mach_pmap_current() &&
        amd64_pmap_extract(vm_map_pmap(map), trunc_page(address), 0, &prot) &&
        (prot & required) == required;
    splx(s);
    return valid ? KERN_SUCCESS : KERN_PROTECTION_FAILURE;
}

int amd64_user_page_fault(struct amd64_trap_frame *frame, vm_offset_t address)
{
    if (frame->cs != AMD64_USER_CS || frame->ss != AMD64_USER_DS)
        return 0;
    thread_t self = current_thread();
    if (!self || !self->pcb || !self->pcb->user_state_valid ||
        current_map() == kernel_map)
        return 0;

    /* A reserved-bit fault is a page-table invariant failure, not a
     * demand fault. Keep it on the fatal kernel diagnostics path. */
    if ((frame->error & PF_RSVD) || !(frame->error & PF_USER))
        return 0;

    self->pcb->user_state = *frame;
    vm_prot_t access = (frame->error & PF_FETCH) ? VM_PROT_EXECUTE :
        (frame->error & PF_WRITE) ? VM_PROT_WRITE : VM_PROT_READ;
    kern_return_t result = KERN_PROTECTION_FAILURE;
    (void)spl0();
    if (!(frame->error & ~0x1fUL))
        result = amd64_user_fault_resolve(address, access);
    (void)splhigh();
    if (result == KERN_SUCCESS) {
        ++self->pcb->user_page_faults;
        amd64_user_ast(frame);
        return 1;
    }

    /* Bring-up policy: stop the faulting thread, not the entire kernel.
     * Other threads in the same task are not implicitly terminated.
     * An exception-port RPC policy can replace this in a later phase. */
    self->pcb->user_fault_address = address;
    self->pcb->user_fault_result = result;
    amd64_console_puts("Mach user fault: terminate thread address=");
    amd64_console_hex(address);
    amd64_console_puts(" result=");
    amd64_console_hex(result);
    amd64_console_puts("\r\n");
    (void)spl0();
    (void)thread_terminate(self);
    thread_halt_self();
    amd64_vm_boot_fail("faulted user thread returned");
}
