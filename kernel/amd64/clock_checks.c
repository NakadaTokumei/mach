/* Run the original Mach clock, timeout and scheduler paths after services
 * are online. Native builds inject ticks at idle; only QEMU proves IRQs. */
#include <machine/console.h>
#include <machine/irq.h>
#include <machine/machspl.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/processor.h>
#include <kern/sched.h>
#include <kern/sched_prim.h>
#include <kern/time_out.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_kmsg.h>
#include <ipc/ipc_init.h>
#include <ipc/ipc_space.h>
#include <mach/message.h>
#include <mach/machine.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);
extern void recompute_priorities(void);
extern mach_msg_return_t mach_msg_send_from_kernel(mach_msg_header_t *, mach_msg_size_t);

static int wait_event, callbacks[3], callback_count;
static char first, second, canceled;

static void require(int ok, const char *message)
{
    if (!ok)
        amd64_vm_boot_fail(message);
}

static int record_callback(char *param)
{
    require(callback_count < 3, "timeout callback overflow");
    callbacks[callback_count++] = param == &first ? 1 : param == &second ? 2 : 3;
    return 0;
}

static void wait_ticks(int ticks)
{
    /* Keep the assertion and timer setup atomic with respect to IRQs. */
    spl_t s = splsched();
    unsigned long start = elapsed_ticks;
    assert_wait((event_t)&wait_event, FALSE);
    thread_set_timeout(ticks);
    thread_block(0);
    require(current_thread()->wait_result == THREAD_TIMED_OUT &&
        elapsed_ticks - start >= (unsigned long)ticks, "timed thread wait");
    splx(s);
}

static void test_ipc_timeouts(void)
{
    ipc_port_t port = ipc_port_alloc_reply();
    ipc_kmsg_t msg = IKM_NULL;
    mach_port_seqno_t seq;
    mach_msg_header_t header = {0};
    require(IP_VALID(port), "timed IPC port");
    ipc_port_make_send(port);
    unsigned long start = amd64_irq_ticks();
    imq_lock(&port->ip_messages);
    require(ipc_mqueue_receive(&port->ip_messages, MACH_RCV_TIMEOUT,
        sizeof(header), 30, FALSE, 0, &msg, &seq) == MACH_RCV_TIMED_OUT,
        "timed IPC receive");
    require(amd64_irq_ticks() - start >= 3 && port->ip_msgcount == 0,
        "timed receive elapsed / empty queue");

    header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    header.msgh_size = sizeof(header);
    header.msgh_remote_port = (mach_port_t)port;
    header.msgh_id = 8200;
    ip_lock(port);
    ipc_port_set_qlimit(port, 1);
    ip_unlock(port);
    require(mach_msg_send_from_kernel(&header, sizeof(header)) == MACH_MSG_SUCCESS,
        "fill timed IPC queue");
    require(ipc_kmsg_get_from_kernel(&header, sizeof(header), &msg) == MACH_MSG_SUCCESS,
        "timed send buffer");
    ipc_kmsg_copyin_from_kernel(msg);
    start = amd64_irq_ticks();
    require(ipc_mqueue_send(msg, MACH_SEND_TIMEOUT, 30) == MACH_SEND_TIMED_OUT,
        "timed IPC send");
    require(amd64_irq_ticks() - start >= 3 && port->ip_msgcount == 1,
        "timed send elapsed / queue unchanged");
    ipc_kmsg_destroy(msg);
    imq_lock(&port->ip_messages);
    require(ipc_mqueue_receive(&port->ip_messages, 0, sizeof(header),
        0, FALSE, 0, &msg, &seq) == MACH_MSG_SUCCESS && seq == 0,
        "timed IPC queue drain");
    ipc_kmsg_destroy(msg);
    require(port->ip_msgcount == 0 && port->ip_srights == 1,
        "timed IPC right cleanup");
    ipc_port_release_send(port);
    ipc_port_dealloc_special(port, ipc_space_reply);
    amd64_console_puts("Mach clock: timed IPC receive / send PASS\r\n");
}

void amd64_clock_checks(void)
{
    /* Start the original periodic scheduler timeout before unmasking IRQ0. */
    recompute_priorities();
    amd64_irq_start();
    spl_t outer = splhigh();
    spl_t inner = splsched();
    require(outer != 0 && inner == 0, "nested SPL mask");
    splx(inner);
    require(splclock() == 0, "nested SPL restore");
    splx(outer);
    outer = splhigh();
    require(outer != 0, "SPL IF restore");
    splx(outer);
    amd64_console_puts("Mach clock: nested SPL / IF restore PASS\r\n");

    unsigned long start = amd64_irq_ticks();
    integer_t idle_ticks = machine_slot[0].cpu_ticks[CPU_STATE_IDLE];
    wait_ticks(4);
    require(amd64_irq_ticks() - start >= 4 &&
        machine_slot[0].cpu_ticks[CPU_STATE_IDLE] > idle_ticks,
        "clock tick / idle accounting");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach clock: injected tick / idle timeout PASS (model)\r\n");
#else
    amd64_console_puts("Mach clock: PIT IRQ0 / idle timeout PASS\r\n");
#endif

    outer = splsched();
    timeout(record_callback, &second, 4);
    timeout(record_callback, &first, 2);
    timeout(record_callback, &canceled, 3);
    require(untimeout(record_callback, &canceled), "cancel timeout");
    splx(outer);
    wait_ticks(6);
    require(callback_count == 2 && callbacks[0] == 1 && callbacks[1] == 2 &&
        !untimeout(record_callback, &canceled), "timeout order / cancellation");
    amd64_console_puts("Mach clock: ordered timeout / untimeout PASS\r\n");

    /* Exercise the active-thread accounting/quantum path, not only idle.
     * HLT here is a test wait for a tick; the running thread is not blocked
     * and the original clock must charge its system timer. */
    outer = splsched();
    integer_t system_ticks = machine_slot[0].cpu_ticks[CPU_STATE_SYSTEM];
    unsigned int system_usec = current_thread()->system_timer.low_bits;
    int quantum = current_processor()->quantum;
    unsigned long active_start = amd64_irq_ticks();
    require(quantum > 0 && quantum <= hz, "active quantum range");
    for (int i = 0; i <= quantum; ++i)
        amd64_irq_idle();
    require(amd64_irq_ticks() - active_start >= (unsigned long)quantum &&
        machine_slot[0].cpu_ticks[CPU_STATE_SYSTEM] > system_ticks &&
        current_thread()->system_timer.low_bits > system_usec &&
        !current_processor()->first_quantum, "active clock / quantum accounting");
    splx(outer);
    amd64_console_puts("Mach clock: system time / quantum expiration PASS (no preemption)\r\n");

    test_ipc_timeouts();
    unsigned int old_sched_tick = sched_tick;
    wait_ticks(hz + 2);
    require(sched_tick > old_sched_tick, "periodic scheduler timeout");
    require(amd64_irq_ticks() == elapsed_ticks, "IRQ / original clock tick count");
    amd64_console_puts("Mach clock: periodic scheduler tick PASS\r\n");
    amd64_preempt_checks();
    test_ipc_timeouts(); /* regression after interrupt-return scheduling */
    amd64_irq_stop();
}
