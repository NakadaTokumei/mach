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
#include <mach/machine/bootstrap_layout.h>
#include <kern/ipc_tt.h>
#include <stdint.h>

extern _Noreturn void amd64_vm_boot_fail(const char *);
extern void amd64_sched_services_start(void);
extern void thread_doswapin(thread_t);

#if defined(AMD64_IPC_BOOT_PORT_MIG) && !defined(AMD64_VM_NATIVE_TEST)
/* Four static ELF images in one versioned Multiboot module. */
#define BOOT_IMAGE_COUNT 4
#define BOOT_IMAGE_LIMIT (1024 * 1024)
#define BOOT_BUNDLE_HEADER (8 + 8 * BOOT_IMAGE_COUNT)

struct boot_image {
    const unsigned char *data;
    size_t size;
};

static uint64_t bundle_u64(const unsigned char *p)
{
    uint64_t n = 0;
    for (unsigned i = 0; i < 8; ++i) n |= (uint64_t)p[i] << (i * 8);
    return n;
}

static boolean_t parse_bundle(const unsigned char *data, size_t size,
    struct boot_image images[BOOT_IMAGE_COUNT])
{
    const char magic[] = "MACHBT05";
    if (!data || size < BOOT_BUNDLE_HEADER) return FALSE;
    for (unsigned i = 0; i < 8; ++i)
        if (data[i] != (unsigned char)magic[i]) return FALSE;
    size_t offset = BOOT_BUNDLE_HEADER;
    for (unsigned i = 0; i < BOOT_IMAGE_COUNT; ++i) {
        uint64_t length = bundle_u64(data + 8 + 8 * i);
        if (!length || length > BOOT_IMAGE_LIMIT || length > size - offset)
            return FALSE;
        images[i] = (struct boot_image){data + offset, length};
        offset += length;
    }
    return offset == size;
}

static void require(int ok, const char *message)
{
    if (!ok) amd64_vm_boot_fail(message);
}
/* The kernel preloads images, but only the supervisor can start them.
 * No host privilege or device master capability enters these tasks. */
static mach_port_t preload_task(task_t supervisor, const struct boot_image *image,
    vm_offset_t expected_entry, vm_offset_t stack, vm_offset_t top)
{
    task_t child;
    vm_offset_t entry;
    require(task_create(supervisor, FALSE, &child) == KERN_SUCCESS,
        "bootstrap service task");
    kern_return_t kr = expected_entry == BOOT_SERVER_ENTRY ?
        amd64_elf_load_startup(child, image->data, image->size, stack, top, &entry) :
        amd64_elf_load(child, image->data, image->size, stack, top, &entry);
    require(kr == KERN_SUCCESS && entry == expected_entry, "bootstrap service ELF load");
    mach_port_t name = ipc_port_copyout_send(convert_task_to_port(child),
        supervisor->itk_space);
    require(MACH_PORT_VALID(name), "bootstrap service task grant");
    return name;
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
    const void *module = amd64_physmem_boot_module(&size);
    struct boot_image bundle[BOOT_IMAGE_COUNT];
    require(parse_bundle(module, size, bundle), "bootstrap bundle missing or invalid");
    amd64_sched_services_start();
    require(task_create(TASK_NULL, FALSE, &task) == KERN_SUCCESS, "bootstrap task");
    require(amd64_bootstrap_ports(task, &receive, &host_priv) == KERN_SUCCESS,
        "bootstrap capabilities");
    ipc_port_t status = ipc_port_alloc_reply();
    require(IP_VALID(status), "bootstrap status port");
    report = ipc_port_copyout_send(ipc_port_make_send(status), task->itk_space);
    require(MACH_PORT_VALID(report), "bootstrap status send right");
    require(amd64_elf_load(task, bundle[0].data, bundle[0].size,
        BOOTSTRAP_STACK_BASE, BOOTSTRAP_STACK_TOP, &entry) == KERN_SUCCESS,
        "bootstrap ELF load");
    mach_port_t server_task = preload_task(task, &bundle[1], BOOT_SERVER_ENTRY,
        BOOT_SERVER_STACK, BOOT_SERVER_TOP);
    mach_port_t pager_task = preload_task(task, &bundle[2], DEFAULT_PAGER_ENTRY,
        DEFAULT_PAGER_STACK, DEFAULT_PAGER_TOP);
    mach_port_t exception_task = preload_task(task, &bundle[3], EXCEPTION_SERVER_ENTRY,
        EXCEPTION_SERVER_STACK, EXCEPTION_SERVER_TOP);
    mach_port_t device_master = ipc_port_copyout_send(
        ipc_port_make_send(master_device_port), task->itk_space);
    require(MACH_PORT_VALID(device_master), "bootstrap device master grant");
    require(thread_create(task, &thread) == KERN_SUCCESS, "bootstrap thread");
    struct amd64_thread_state state = { .rip = entry, .rsp = BOOTSTRAP_STACK_TOP,
        .cs = AMD64_USER_CS, .ss = AMD64_USER_DS, .rflags = 0x202,
        .rdi = 0, .rsi = receive, .rdx = host_priv, .rcx = report, .r8 = device_master,
        .r9 = server_task, .r12 = pager_task, .r13 = exception_task };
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
    amd64_console_puts("Mach amd64: x87 / SSE2 / FS TLS / cross-task blocking RPC PASS\r\n");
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
    imq_lock(&status->ip_messages);
    require(ipc_mqueue_receive(&status->ip_messages, MACH_RCV_TIMEOUT,
        sizeof(mach_msg_header_t), 20000, FALSE, 0, &message, &sequence)
        == MACH_MSG_SUCCESS, "bootstrap namespace/loader completion timeout");
    if (message != IKM_NULL && message->ikm_header.msgh_id != 6703) {
        amd64_console_puts("Mach bootstrap: namespace/loader status id=");
        amd64_console_hex(message->ikm_header.msgh_id);
        amd64_console_puts("\r\n");
    }
    require(message != IKM_NULL && message->ikm_header.msgh_id == 6703,
        "bootstrap namespace/loader completion");
    ipc_kmsg_destroy(message);
    amd64_console_puts("Mach bootstrap: original privileged RPC / namespace / independent ELF / dead-name PASS\r\n");
    amd64_console_puts("Mach standalone: libmach_sa / LP64 format / setjmp / allocator / exit handlers / unprivileged RPC PASS\r\n");
    amd64_console_puts("Mach loader: userspace ELF / argv / envp / static TLS / W^X / task lifecycle PASS\r\n");
    /* The supervisor is now receiving only namespace messages. Verify
     * that paging still works through the independent persistent loop. */
    amd64_default_pager_roundtrip();
    amd64_console_puts("Mach bootstrap: independent pager / exception server / private startup rights PASS\r\n");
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
