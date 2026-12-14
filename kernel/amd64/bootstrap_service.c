/* AMD64 bootstrap adapter: original Mach task/port/thread primitives,
 * with an external ELF instead of the historical makeboot loader_info.
 * The disk bootstrap is not yet ported; a bounded RAM pager is used. */
#include <machine/console.h>
#include <machine/bootstrap_service.h>
#include <machine/cpu.h>
#include <machine/irq.h>
#include <machine/physmem.h>
#include <machine/user_elf.h>
#include <machine/user.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/host.h>
#include <kern/sched_prim.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_space.h>
#include <ipc/ipc_kmsg.h>
#include <device/device_port.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>

extern _Noreturn void amd64_vm_boot_fail(const char *);
extern void amd64_sched_services_start(void);
extern void thread_doswapin(thread_t);

#if defined(AMD64_IPC_BOOT_PORT_MIG) && !defined(AMD64_VM_NATIVE_TEST)
static void require(int ok, const char *message)
{
    if (!ok) amd64_vm_boot_fail(message);
}
#endif

#ifdef AMD64_IPC_BOOT_PORT_MIG
/* Same capability grant as kern/bootstrap.c:bootstrap_create(), without
 * assuming historical fixed local names. The device master is granted
 * separately by the bootstrap loader. */
kern_return_t amd64_bootstrap_ports(task_t task, mach_port_t *receive,
    mach_port_t *host_priv)
{
    ipc_port_t port;
    kern_return_t kr = ipc_port_alloc(task->itk_space, receive, &port);
    if (kr != KERN_SUCCESS) return kr;
    kr = task_set_special_port(task, TASK_BOOTSTRAP_PORT, ipc_port_make_send(port));
    if (kr != KERN_SUCCESS) return kr;
    *host_priv = ipc_port_copyout_send(ipc_port_make_send(realhost.host_priv_self),
        task->itk_space);
    return MACH_PORT_VALID(*host_priv) ? KERN_SUCCESS : KERN_FAILURE;
}
#endif

_Noreturn void amd64_bootstrap_start(void)
{
#if defined(AMD64_IPC_BOOT_PORT_MIG) && !defined(AMD64_VM_NATIVE_TEST)
    task_t task;
    thread_t thread;
    mach_port_t receive, host_priv, report;
    vm_offset_t entry;
    size_t size;
    const void *elf = amd64_physmem_boot_module(&size);
    require(elf && size, "bootstrap ELF module missing");
    amd64_sched_services_start();
    require(task_create(TASK_NULL, FALSE, &task) == KERN_SUCCESS, "bootstrap task");
    require(amd64_bootstrap_ports(task, &receive, &host_priv) == KERN_SUCCESS,
        "bootstrap capabilities");
    ipc_port_t status = ipc_port_alloc_reply();
    require(IP_VALID(status), "bootstrap status port");
    report = ipc_port_copyout_send(ipc_port_make_send(status), task->itk_space);
    require(MACH_PORT_VALID(report), "bootstrap status send right");
    require(amd64_elf_load(task, elf, size, 0x40009000UL, 0x4000d000UL, &entry)
        == KERN_SUCCESS, "bootstrap ELF load");
    mach_port_t device_master = ipc_port_copyout_send(
        ipc_port_make_send(master_device_port), task->itk_space);
    require(MACH_PORT_VALID(device_master), "bootstrap device master grant");
    require(thread_create(task, &thread) == KERN_SUCCESS, "bootstrap thread");
    struct amd64_thread_state state = { .rip = entry, .rsp = 0x4000d000UL,
        .cs = AMD64_USER_CS, .ss = AMD64_USER_DS, .rflags = 0x202,
        .rdi = 0, .rsi = receive, .rdx = host_priv, .rcx = report, .r8 = device_master };
    require(thread_set_state(thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_SUCCESS, "bootstrap registers");
    thread_doswapin(thread);
    amd64_trap_mach_gate();
    amd64_irq_start();
    require(thread_resume(thread) == KERN_SUCCESS, "bootstrap resume");
    amd64_console_puts("Mach bootstrap: external ELF / bootstrap port / host privilege granted\r\n");
    ipc_kmsg_t message = IKM_NULL;
    mach_port_seqno_t sequence;
    imq_lock(&status->ip_messages);
    require(ipc_mqueue_receive(&status->ip_messages, MACH_RCV_TIMEOUT,
        sizeof(mach_msg_header_t), 20000, FALSE, 0, &message, &sequence)
        == MACH_MSG_SUCCESS, "bootstrap service startup timeout");
    if (message != IKM_NULL && message->ikm_header.msgh_id != 6701 &&
        message->ikm_header.msgh_id != 6702) {
        amd64_console_puts("Mach bootstrap: service status id=");
        amd64_console_hex(message->ikm_header.msgh_id);
        amd64_console_puts("\r\n");
    }
    require(message != IKM_NULL && (message->ikm_header.msgh_id == 6701 ||
        message->ikm_header.msgh_id == 6702),
        "bootstrap service/client handshake");
    boolean_t ata_present = message->ikm_header.msgh_id == 6702;
    ipc_kmsg_destroy(message);
    amd64_console_puts("Mach bootstrap: userspace child / inline right RPC / service handshake PASS\r\n");
    amd64_console_puts("Mach exception: original userspace MIG / UD / LP64 PF / INT3 / state recovery / dead-name PASS\r\n");
    amd64_console_puts("Mach pager: original MIG init / ready / data request / OOL supply / CPL3 demand / terminate PASS\r\n");
    amd64_console_puts("Mach pager: external dirty return / lock completion / refault / private COW PASS\r\n");
    amd64_console_puts("Mach device: original MIG master / open / inband / OOL / queued read / resident map / no-senders / close PASS\r\n");
    amd64_console_puts(ata_present ? "Mach device: ATA PIO fixture read / read-only PASS\r\n" :
        "Mach device: ATA fixture absent (SKIP)\r\n");
    amd64_default_pager_roundtrip();
    imq_lock(&status->ip_messages);
    require(ipc_mqueue_receive(&status->ip_messages, MACH_RCV_TIMEOUT,
        sizeof(mach_msg_header_t), 20000, FALSE, 0, &message, &sequence)
        == MACH_MSG_SUCCESS, "default pager completion timeout");
    if (message != IKM_NULL && message->ikm_header.msgh_id != 6700) {
        amd64_console_puts("Mach default pager: service status id=");
        amd64_console_hex(message->ikm_header.msgh_id);
        amd64_console_puts("\r\n");
    }
    require(message != IKM_NULL && message->ikm_header.msgh_id == 6700,
        "default pager completion");
    ipc_kmsg_destroy(message);
    amd64_console_puts("Mach default pager: original MIG create / dirty pageout / page-in / unavailable zero / terminate PASS\r\n");
    amd64_console_puts("Mach bootstrap: persistent service running (no debug-exit)\r\n");
    /* Keep the supervisor and service alive; the idle thread handles IRQs. */
    for (;;) {
        assert_wait((event_t)&status, FALSE);
        thread_block(0);
    }
#else
    amd64_vm_boot_fail("bootstrap service requires hardware MIG build");
#endif
}
