/* Phase 6.6: load the standalone ELF from a Multiboot module. */
#include <machine/cpu.h>
#include <machine/console.h>
#include <machine/user.h>
#include <machine/user_elf.h>
#include <machine/bootstrap_service.h>
#include <machine/physmem.h>
#include <machine/mach_pmap.h>
#include <machine/machspl.h>
#include <machine/irq.h>
#include <kern/time_out.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <vm/vm_map.h>
#include <mach/thread_status.h>
#include <mach/task_special_ports.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_object.h>
#include <device/device_port.h>
#include <kern/host.h>
#include <mach/vm_param.h>
#include <stdint.h>

#ifdef AMD64_IPC_BOOT_PORT_MIG
#define RPC_TEXT 0x40000000UL
#define RPC_DATA 0x40006000UL
#define RPC_STACK 0x40009000UL
#define RPC_STACK_TOP 0x4000d000UL
static vm_offset_t rpc_entry;
extern _Noreturn void amd64_vm_boot_fail(const char *);
extern kern_return_t vm_allocate(vm_map_t, vm_offset_t *, vm_size_t, boolean_t);
extern kern_return_t vm_protect(vm_map_t, vm_offset_t, vm_size_t, boolean_t, vm_prot_t);
extern kern_return_t vm_fault(vm_map_t, vm_offset_t, vm_prot_t, boolean_t, boolean_t, void (*)(void));
extern void thread_doswapin(thread_t);
extern void thread_start(thread_t, continuation_t);
static task_t rpc_task;
static thread_t rpc_thread;
static unsigned long result;
static int completed;

static void require(int ok, const char *message)
{
    if (!ok) amd64_vm_boot_fail(message);
}

/* A minimal synthetic file with no executable payload is never loaded.
 * The validator must reject malformed headers before touching any VM map. */
static void elf_rejection_checks(void)
{
    static unsigned char fixture[4097];
    fixture[0] = 0x7f; fixture[1] = 'E'; fixture[2] = 'L'; fixture[3] = 'F';
    fixture[4] = 2; fixture[5] = 1; fixture[6] = 1;
    fixture[16] = 2; fixture[18] = 62; fixture[20] = 1;
    fixture[27] = 0x40; /* entry 0x40000000 */
    fixture[32] = 64; fixture[52] = 64; fixture[54] = 56; fixture[56] = 1;
    unsigned char *ph = fixture + 64;
    ph[0] = 1; ph[4] = 5; ph[9] = 0x10; ph[19] = 0x40;
    ph[32] = 1; ph[40] = 1; ph[49] = 0x10;
    require(amd64_elf_validate(fixture, sizeof(fixture), RPC_STACK, RPC_STACK_TOP, 0) == KERN_SUCCESS,
        "ELF synthetic valid baseline");
    ph[4] = 7;
    require(amd64_elf_validate(fixture, sizeof(fixture), RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS,
        "ELF W+X rejection");
    ph[4] = 5; ph[32] = 2;
    require(amd64_elf_validate(fixture, sizeof(fixture), RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS,
        "ELF filesz/memsz rejection");
    ph[32] = 1; ph[0] = 3;
    require(amd64_elf_validate(fixture, sizeof(fixture), RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS,
        "ELF interpreter rejection");
    ph[0] = 1; fixture[27] = 0x41;
    require(amd64_elf_validate(fixture, sizeof(fixture), RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS,
        "ELF invalid entry rejection");
    fixture[27] = 0x40; fixture[56] = 2;
    for (unsigned i = 0; i < 56; ++i) ph[56 + i] = ph[i];
    require(amd64_elf_validate(fixture, sizeof(fixture), RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS,
        "ELF overlapping segment rejection");
    fixture[56] = 1;
    require(amd64_elf_validate(fixture, 4096, RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS,
        "ELF truncated payload rejection");
    amd64_console_puts("Mach ELF: malformed header / W+X / overlap / entry rejection PASS\r\n");
}

static _Noreturn void finish(unsigned long value)
{
    require(current_thread() == rpc_thread && current_task() == rpc_task,
        "RPC client context");
    result = value;
    completed = 1;
    thread_wakeup((event_t)&completed);
    (void)spl0();
    (void)thread_terminate(current_thread());
    thread_halt_self();
    amd64_vm_boot_fail("RPC thread termination returned");
}

#ifdef AMD64_VM_NATIVE_TEST
extern unsigned long amd64_rpc_model_enter(vm_offset_t entry, vm_offset_t stack);
extern void amd64_rpc_model_trap(void);
static void model_worker(void)
{
    finish(amd64_rpc_model_enter(rpc_entry, RPC_STACK_TOP));
}
#else
static int completion_trap(struct amd64_trap_frame *frame)
{
    if (current_thread() != rpc_thread || frame->cs != AMD64_USER_CS ||
        frame->ss != AMD64_USER_DS) return 0;
    finish(frame->rax);
}
static void watchdog(void *arg)
{
    (void)arg;
    amd64_vm_boot_fail("RPC client watchdog");
}
#endif
#endif

void amd64_user_rpc_checks(void)
{
#ifdef AMD64_IPC_BOOT_PORT_MIG
    elf_rejection_checks();
    require(task_create(kernel_task, FALSE, &rpc_task) == KERN_SUCCESS, "RPC task_create");
    mach_port_t bootstrap_name;
    mach_port_t host_priv;
    require(amd64_bootstrap_ports(rpc_task, &bootstrap_name, &host_priv) == KERN_SUCCESS,
        "RPC bootstrap capabilities");
    ipc_object_t granted;
    require(ipc_object_copyin(rpc_task->itk_space, host_priv,
        MACH_MSG_TYPE_COPY_SEND, &granted) == KERN_SUCCESS &&
        (ipc_port_t)granted == realhost.host_priv_self &&
        realhost.host_priv_self != realhost.host_self, "privileged host port identity");
    ipc_port_release_send((ipc_port_t)granted);
    size_t size;
    const unsigned char *elf = amd64_physmem_boot_module(&size);
    require(elf && size, "missing Multiboot ELF module (use -initrd)");
    for (uintptr_t pa = trunc_page((uintptr_t)elf);
         pa < (uintptr_t)elf + size; pa += PAGE_SIZE)
        require(!amd64_physmem_is_table_pool(pa) && !amd64_physmem_is_vm_owned(pa),
            "ELF module allocator ownership");
#ifndef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach ELF: Multiboot module reservation / ownership PASS\r\n");
#endif
    require(amd64_elf_validate(elf, size, RPC_STACK, RPC_STACK_TOP, &rpc_entry) == KERN_SUCCESS,
        "ELF header / program headers");
    require(amd64_elf_validate(elf, 63, RPC_STACK, RPC_STACK_TOP, 0) != KERN_SUCCESS &&
        amd64_elf_validate(elf, size, RPC_TEXT + PAGE_SIZE, RPC_TEXT + 2 * PAGE_SIZE, 0) != KERN_SUCCESS,
        "ELF truncated header / stack overlap rejection");
    require(amd64_elf_load(rpc_task, elf, size, RPC_STACK, RPC_STACK_TOP, &rpc_entry) == KERN_SUCCESS,
        "ELF PT_LOAD mapping");
    require(!pmap_access(vm_map_pmap(rpc_task->map), RPC_STACK - PAGE_SIZE), "RPC stack guard");
    amd64_console_puts("Mach ELF: header / PT_LOAD / W^X / stack guard PASS\r\n");
    mach_port_t device_master = ipc_port_copyout_send(
        ipc_port_make_send(master_device_port), rpc_task->itk_space);
    require(MACH_PORT_VALID(device_master), "RPC device master grant");
    vm_offset_t device_slot = pmap_extract(vm_map_pmap(rpc_task->map), RPC_DATA + 8);
    require(device_slot != 0, "RPC device capability slot");
    *(mach_port_t *)device_slot = device_master;
    require(thread_create(rpc_task, &rpc_thread) == KERN_SUCCESS, "RPC thread_create");
    struct amd64_thread_state state = {
        .rip = rpc_entry, .rsp = RPC_STACK_TOP, .cs = AMD64_USER_CS,
        .ss = AMD64_USER_DS, .rflags = 0x202
    };
    require(thread_set_state(rpc_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_SUCCESS, "RPC thread state");
#ifdef AMD64_VM_NATIVE_TEST
    /* No native code pointer is included in the hardware ELF. */
    vm_offset_t data_pa = pmap_extract(vm_map_pmap(rpc_task->map), RPC_DATA);
    *(uintptr_t *)data_pa = (uintptr_t)amd64_rpc_model_trap;
    thread_start(rpc_thread, model_worker);
#else
    amd64_trap_set_handler(AMD64_USER_PROBE_VECTOR, completion_trap);
    amd64_trap_user_probe_gate(1);
    amd64_irq_start();
    timeout(watchdog, 0, 500);
#endif
    thread_doswapin(rpc_thread);
    require(thread_resume(rpc_thread) == KERN_SUCCESS, "RPC thread resume");
    for (;;) {
        spl_t s = splsched();
        if (completed) { splx(s); break; }
        assert_wait((event_t)&completed, FALSE);
        thread_block(0);
        splx(s);
    }
    if (result) {
        amd64_console_puts("Mach user RPC: failed test step=");
        amd64_console_hex(result);
        amd64_console_puts("\r\n");
        amd64_vm_boot_fail("libmach/MIG C client");
    }
#ifndef AMD64_VM_NATIVE_TEST
    require(untimeout(watchdog, 0), "RPC watchdog cancellation");
    amd64_trap_user_probe_gate(0);
    amd64_trap_set_handler(AMD64_USER_PROBE_VECTOR, 0);
#endif
    for (unsigned int i = 0; i < 64 && rpc_thread->active; ++i) {
#ifndef AMD64_VM_NATIVE_TEST
        spl_t s = splsched();
        assert_wait((event_t)&completed, FALSE);
        thread_set_timeout(1);
        thread_block(0);
        splx(s);
#else
        thread_block(0);
#endif
    }
    require(!rpc_thread->active, "RPC thread stopped");
#ifndef AMD64_VM_NATIVE_TEST
    amd64_irq_stop();
#endif
    thread_deallocate(rpc_thread);
    for (unsigned int i = 0; i < 64 && rpc_task->thread_count; ++i) thread_block(0);
    require(!rpc_task->thread_count, "RPC reaper cleanup");
    pmap_t root = vm_map_pmap(rpc_task->map);
    require(task_terminate(rpc_task) == KERN_SUCCESS, "RPC task terminate");
    task_deallocate(rpc_task);
    require(!root->root && current_task() == kernel_task, "RPC address space cleanup");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach user RPC: original libmach / generated MIG C client PASS (native trap bridge)\r\n");
#else
    amd64_console_puts("Mach user RPC: CPL3 original libmach / generated MIG C client PASS\r\n");
#endif
    amd64_console_puts("Mach amd64: original MIG floating-point state / self TLS PASS\r\n");
    amd64_console_puts("Mach bootstrap: special port inheritance / inline rights / task-thread MIG PASS (including insert/extract)\r\n");
    amd64_console_puts("Mach default pager: remote send right / host privilege rejection / uref preservation PASS\r\n");
    amd64_console_puts("Mach exception: task/thread special port set / replace / clear / urefs PASS\r\n");
    amd64_console_puts("Mach IPC: C libmach partial OOL / send-right array PASS\r\n");
    amd64_console_puts("Mach IPC: long inline / timeout pseudo-copyout / large receive / invalid buffer cleanup PASS\r\n");
    amd64_console_puts("Mach IPC: OOL make/move send / send-once / receive dispositions PASS\r\n");
    amd64_console_puts("Mach IPC: original MIG no-senders / dead-name notification PASS\r\n");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach device: original MIG inband / OOL / resident map / no-senders / close PASS (model)\r\n");
#else
    amd64_console_puts("Mach device: original MIG inband / OOL / queued read / resident map / no-senders / close PASS\r\n");
#endif
    amd64_console_puts("Mach ELF: initialized data / BSS zero-fill PASS\r\n");
    amd64_console_puts("Mach user RPC: combined send/receive / port lifecycle / reply cache PASS\r\n");
    amd64_console_puts("Mach user RPC: task/thread info / VM allocate-protect-deallocate / demand IPC copy PASS\r\n");
    amd64_console_puts("Mach user RPC: unsupported interface MIG_BAD_ID / task cleanup PASS\r\n");
    amd64_console_puts("Mach libmach: mach_init / self urefs / VM statistics / MIG allocation / message helpers PASS\r\n");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach ELF: standalone ELF / task lifecycle PASS (native model)\r\n");
#else
    amd64_console_puts("Mach ELF: Multiboot module / CPL3 ELF / task lifecycle PASS\r\n");
#endif
#endif
}
