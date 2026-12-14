/* Exercise original Mach run queues and wait queues on distinct kernel stacks. */
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/processor.h>
#include <kern/sched_prim.h>
#include <kern/sched.h>
#include <machine/console.h>
#include <machine/cpu.h>
#include <machine/irq.h>
#include <machine/user.h>
#include <machine/physmem.h>
#include <machine/bootstrap_service.h>
#include <device/device_port.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_kmsg.h>
#include <ipc/ipc_init.h>
#include <ipc/ipc_space.h>
#include <mach/message.h>
#include <mach/machine.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);
extern _Noreturn void amd64_launch_thread(thread_t thread);
extern void cpu_up(int cpu);
extern void amd64_sched_service_checks(void);
extern void amd64_task_vm_checks(void);
extern void init_timeout(void);
extern void init_timers(void);
extern void swapper_init(void);
extern void thread_doswapin(thread_t thread);
extern void thread_start(thread_t thread, continuation_t start);
static int ready, finished, send_finished, resume_continuation, continuation_done;
static thread_t worker;
static ipc_port_t channel, full_channel;
extern mach_msg_return_t mach_msg_send_from_kernel(mach_msg_header_t *, mach_msg_size_t);
struct test_message {
    mach_msg_header_t header;
    unsigned long payload;
};

static void require(int ok, const char *message)
{
    if (!ok) amd64_vm_boot_fail(message);
}
static void worker_continue(void)
{
    require(current_thread() == worker && current_stack() == worker->kernel_stack &&
        current_stack() != 0, "continuation stack");
    continuation_done = 1;
    thread_wakeup((event_t)&continuation_done);
    assert_wait((event_t)&worker, FALSE);
    thread_block(0);
    amd64_vm_boot_fail("parked worker resumed");
}

static void worker_main(void)
{
    volatile unsigned long cookie = 0x123456789abcdef0UL;
    require(current_thread() == worker, "worker current_thread");
    ready = 1;
    thread_wakeup((event_t)&ready);
    assert_wait((event_t)&finished, FALSE);
    thread_block(0);
    require(cookie == 0x123456789abcdef0UL, "worker stack");
    finished = 2;
    thread_wakeup((event_t)&finished);
    assert_wait((event_t)&channel, FALSE);
    thread_block(0);
    require(channel != IP_NULL && (current_thread()->state & TH_WAIT) == 0,
        "IPC sender state");
    struct test_message message = {0};
    message.header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    message.header.msgh_remote_port = (mach_port_t)channel;
    message.header.msgh_size = sizeof(message);
    message.header.msgh_id = 8100;
    message.payload = 0xfeed0123456789abUL;
    require(mach_msg_send_from_kernel(&message.header, sizeof(message)) == MACH_MSG_SUCCESS,
        "blocking IPC sender");
    assert_wait((event_t)&full_channel, FALSE);
    thread_block(0);
    message.header.msgh_remote_port = (mach_port_t)full_channel;
    message.header.msgh_id = 8102;
    ipc_kmsg_t pending = IKM_NULL;
    require(ipc_kmsg_get_from_kernel(&message.header, sizeof(message), &pending) == MACH_MSG_SUCCESS,
        "allocate blocked send");
    ipc_kmsg_copyin_from_kernel(pending);
    require(ipc_mqueue_send(pending, 0, 0) == MACH_MSG_SUCCESS,
        "blocking send completion");
    send_finished = 1;
    thread_wakeup((event_t)&send_finished);
    assert_wait((event_t)&resume_continuation, FALSE);
    thread_block(worker_continue);
    amd64_vm_boot_fail("discarded continuation returned");
}
static void finish_checks(void)
{
    require(current_thread()->task == kernel_task && continuation_done,
        "same-thread continuation");
    amd64_console_puts("Mach scheduler: same-thread continuation PASS\r\n");
    amd64_sched_service_checks();
    amd64_clock_checks();
    amd64_task_vm_checks();
    amd64_user_checks();
    amd64_user_rpc_checks();
    amd64_bootstrap_ipc_checks();
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach VM / IPC / scheduler: Linux mapping model PASS (not hardware)\n");
#endif
    amd64_console_puts("Mach MK83A amd64: scheduler / clock / bounded preemption PASS\r\n");
    amd64_console_puts("Mach MK83A amd64: task address spaces PASS\r\n");
#ifndef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach MK83A amd64: CPL3 entry / user state PASS\r\n");
    amd64_console_puts("Mach MK83A amd64: Mach traps / user AST PASS\r\n");
    amd64_console_puts("Mach MK83A amd64: user demand faults / COW PASS\r\n");
#ifdef AMD64_IPC_BOOT_PORT_MIG
    amd64_console_puts("Mach MK83A amd64: external ELF loader / libmach RPC PASS\r\n");
#endif
#endif
#ifdef AMD64_VM_NATIVE_TEST
    extern _Noreturn void amd64_vm_native_exit(int status);
    amd64_vm_native_exit(0);
#else
    amd64_outl(0xf4, 0x10);
    amd64_halt();
#endif
}
static void scheduler_main(void)
{
    thread_t self = current_thread();
    require(self->task == kernel_task && self->kernel_stack, "startup thread");
#ifdef AMD64_IPC_BOOT_PORT_MIG
    device_service_create();
#endif
    if (amd64_physmem_bootstrap_mode()) amd64_bootstrap_start();
    worker = kernel_thread(kernel_task, worker_main, 0);
    assert_wait((event_t)&ready, FALSE);
    thread_block(0);
    require(ready == 1 && current_thread() == self && worker->kernel_stack != self->kernel_stack,
        "original wait/run queue");
    finished = 1;
    thread_wakeup((event_t)&finished);
    assert_wait((event_t)&finished, FALSE);
    thread_block(0);
    require(finished == 2 && current_thread() == self, "worker resume");
    amd64_console_puts("Mach scheduler: kernel threads / wait / wakeup PASS\r\n");
    channel = ipc_port_alloc_reply();
    require(IP_VALID(channel), "blocking IPC port");
    ipc_port_make_send(channel);
    thread_wakeup((event_t)&channel);
    ipc_kmsg_t received = IKM_NULL;
    mach_port_seqno_t sequence;
    imq_lock(&channel->ip_messages);
    require(ipc_mqueue_receive(&channel->ip_messages, 0, sizeof(struct test_message),
        0, FALSE, 0, &received, &sequence) == MACH_MSG_SUCCESS,
        "blocking IPC receive");
    require(received != IKM_NULL && sequence == 0 &&
        received->ikm_header.msgh_id == 8100 &&
        *(unsigned long *)(&received->ikm_header + 1) == 0xfeed0123456789abUL,
        "blocking IPC payload");
    ipc_kmsg_destroy(received);
    require(channel->ip_msgcount == 0 && channel->ip_srights == 1,
        "blocking IPC reference cleanup");
    ipc_port_release_send(channel);
    ipc_port_dealloc_special(channel, ipc_space_reply);
    amd64_console_puts("Mach IPC: blocking receive / thread wakeup PASS\r\n");

    full_channel = ipc_port_alloc_reply();
    require(IP_VALID(full_channel), "full IPC port");
    ipc_port_make_send(full_channel);
    ip_lock(full_channel);
    ipc_port_set_qlimit(full_channel, 1);
    ip_unlock(full_channel);
    struct test_message filler = {0};
    filler.header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    filler.header.msgh_remote_port = (mach_port_t)full_channel;
    filler.header.msgh_size = sizeof(filler);
    filler.header.msgh_id = 8101;
    require(mach_msg_send_from_kernel(&filler.header, sizeof(filler)) == MACH_MSG_SUCCESS,
        "fill blocking IPC queue");
    thread_wakeup((event_t)&full_channel);
    thread_block(0);
    require(!send_finished && (worker->state & TH_WAIT) &&
        worker->ith_state == MACH_SEND_IN_PROGRESS && full_channel->ip_msgcount == 1,
        "sender actually blocked");
    imq_lock(&full_channel->ip_messages);
    require(ipc_mqueue_receive(&full_channel->ip_messages, 0, sizeof(filler),
        0, FALSE, 0, &received, &sequence) == MACH_MSG_SUCCESS &&
        received->ikm_header.msgh_id == 8101 && sequence == 0, "drain full queue");
    ipc_kmsg_destroy(received);
    assert_wait((event_t)&send_finished, FALSE);
    thread_block(0);
    require(send_finished && full_channel->ip_msgcount == 1, "sender resumed");
    imq_lock(&full_channel->ip_messages);
    require(ipc_mqueue_receive(&full_channel->ip_messages, 0, sizeof(filler),
        0, FALSE, 0, &received, &sequence) == MACH_MSG_SUCCESS &&
        received->ikm_header.msgh_id == 8102 && sequence == 1 &&
        *(unsigned long *)(&received->ikm_header + 1) == 0xfeed0123456789abUL,
        "blocked send payload");
    ipc_kmsg_destroy(received);
    require(full_channel->ip_msgcount == 0 && full_channel->ip_srights == 1,
        "blocked send cleanup");
    ipc_port_release_send(full_channel);
    ipc_port_dealloc_special(full_channel, ipc_space_reply);
    amd64_console_puts("Mach IPC: full queue blocking send / wakeup PASS\r\n");
    require((worker->state & TH_SWAPPED) && !worker->kernel_stack,
        "continuation released old stack");
    thread_wakeup((event_t)&resume_continuation);
    assert_wait((event_t)&continuation_done, FALSE);
    thread_block(0);
    require(continuation_done && worker->kernel_stack, "continuation resumed");
    amd64_console_puts("Mach scheduler: stack discard / continuation PASS\r\n");
    thread_block(finish_checks);
    amd64_vm_boot_fail("same-thread continuation returned");
}

_Noreturn void amd64_sched_boot_checks(void)
{
    thread_t first;
    init_timers();
    init_timeout();
    task_init();
    thread_init();
    swapper_init();
    machine_info.max_cpus = NCPUS;
    machine_slot[0].is_cpu = TRUE;
    cpu_up(0);
    require(thread_create(kernel_task, &first) == KERN_SUCCESS, "startup thread creation");
    thread_start(first, scheduler_main);
    thread_doswapin(first);
    first->state |= TH_RUN;
    require(thread_resume(first) == KERN_SUCCESS, "startup thread resume");
    amd64_console_puts("Mach scheduler: task / thread initialization complete\r\n");
    amd64_launch_thread(first);
}
