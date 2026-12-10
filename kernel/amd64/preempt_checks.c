/* Two CPU-bound kernel threads. On hardware the loop contains no yield,
 * block or explicit IRQ injection. Native runs exercise the same policy
 * and context switch path via deterministic ticks, not hardware IRETQ. */
#include <machine/console.h>
#include <machine/irq.h>
#include <machine/machspl.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/processor.h>
#include <kern/sched_prim.h>
#include <kern/time_out.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);

static volatile unsigned long progress[2], observed[2];
static volatile unsigned int finished;
static thread_t workers[2];

static void require(int ok, const char *message)
{
    if (!ok)
        amd64_vm_boot_fail(message);
}

static void cpu_worker(unsigned int index)
{
    thread_t self = current_thread();
    volatile unsigned long cookie = 0x123456789abcdef0UL ^ index;
    const unsigned int peer = index ^ 1U;
    unsigned long start = amd64_irq_ticks();

    require(self == workers[index], "preemption worker identity");
    amd64_preempt_enter();
    for (unsigned long i = 0; ; ++i) {
        ++progress[index];
#ifdef AMD64_VM_NATIVE_TEST
        if ((i & 63U) == 0)
            amd64_irq_model_tick();
#endif
        observed[index] = self->pcb->preemptions;
        if (observed[index] >= 2 && observed[peer] >= 2 && progress[peer])
            break;
        if (amd64_irq_ticks() - start > (unsigned long)(5 * hz) ||
            i == 1000000000UL)
            amd64_vm_boot_fail("CPU-bound preemption made no progress");
    }
    amd64_preempt_leave();
    require(current_thread() == self && current_stack() == self->kernel_stack &&
        cookie == (0x123456789abcdef0UL ^ index) && !self->pcb->preempt_active,
        "preempted thread stack / identity");
    spl_t s = splsched();
    require(s != 0, "preempted thread IF restore");
    finished |= 1U << index;
    if (finished == 3)
        thread_wakeup((event_t)&finished);
    splx(s);
    require(thread_terminate(self) == KERN_SUCCESS, "preemption worker termination");
    thread_halt_self();
    amd64_vm_boot_fail("preemption worker returned");
}

static void cpu_worker0(void) { cpu_worker(0); }
static void cpu_worker1(void) { cpu_worker(1); }

void amd64_preempt_checks(void)
{
    int baseline = kernel_task->thread_count;
    int refs = kernel_task->ref_count;
    spl_t s = splsched();
    workers[0] = kernel_thread(kernel_task, cpu_worker0, 0);
    workers[1] = kernel_thread(kernel_task, cpu_worker1, 0);
    assert_wait((event_t)&finished, FALSE);
    thread_block(0);
    require(finished == 3 && observed[0] >= 2 && observed[1] >= 2,
        "both CPU-bound threads were switched by AST");
    splx(s);
    for (unsigned int i = 0; i < 64 && kernel_task->thread_count != baseline; ++i)
        thread_block(0);
    require(kernel_task->thread_count == baseline && kernel_task->ref_count == refs,
        "preemption worker reap / task refs");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach scheduler: injected tick / AST_BLOCK / CPU-bound switches PASS (model)\r\n");
#else
    amd64_console_puts("Mach scheduler: PIT IRQ / AST_BLOCK / CPU-bound preemption PASS\r\n");
#endif
    amd64_console_puts("Mach scheduler: preemption stack / IF / reaper PASS\r\n");
}
