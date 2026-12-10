/* Phase 5.6.1: start the original Mach scheduler service threads.
 * No interrupt source is enabled. An explicit one-shot test event exercises
 * the idle dispatch path without pretending to be a hardware interrupt.
 */
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/processor.h>
#include <kern/sched.h>
#include <kern/sched_prim.h>
#include <kern/thread_swap.h>
#include <kern/ast.h>
#include <machine/console.h>
#include <machine/machspl.h>
#include <machine/irq.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);
extern void idle_thread(void);
extern void reaper_thread(void);
extern void swapin_thread(void);
extern void sched_thread(void);
extern void thread_start(thread_t thread, continuation_t start);
extern void thread_bind(thread_t thread, processor_t processor);
extern void stack_collect(void);
extern unsigned int stack_free_limit, stack_free_count, stack_alloc_misses;
extern thread_t sched_thread_id;

static thread_t reaper, swapper, load_thread;
static int idle_event, idle_armed, idle_seen;
static int exit_entered, swap_waiting, swap_resumed;

static void require(int ok, const char *message)
{
    if (!ok)
        amd64_vm_boot_fail(message);
}

/* Called by the original idle loop. Recheck the run queues under SPL
 * before enabling interrupts and halting to avoid a lost wakeup. */
void machine_idle(int cpu)
{
    if (idle_armed) {
        require(cpu == 0 && current_thread() == current_processor()->idle_thread &&
            current_processor()->state == PROCESSOR_IDLE, "idle processor state");
        idle_armed = 0;
        idle_seen++;
        thread_wakeup((event_t)&idle_event);
    }
    if (amd64_irq_enabled()) {
        spl_t s = splsched();
        processor_t p = current_processor();
        if (p->next_thread == THREAD_NULL && !p->runq.count &&
            !p->processor_set->runq.count)
            amd64_irq_idle();
        splx(s);
    } else {
        __asm__ volatile("pause" ::: "memory");
    }
}

void amd64_sched_services_start(void)
{
    thread_t idle;

    /* Same order and binding as kern/startup.c:start_kernel_threads. */
    require(thread_create(kernel_task, &idle) == KERN_SUCCESS,
        "idle thread creation");
    thread_bind(idle, current_processor());
    thread_start(idle, idle_thread);
    thread_doswapin(idle);
    require(thread_resume(idle) == KERN_SUCCESS, "idle thread resume");
    thread_deallocate(idle); /* drop the caller's reference */

    reaper = kernel_thread(kernel_task, reaper_thread, 0);
    swapper = kernel_thread(kernel_task, swapin_thread, 0);
    load_thread = kernel_thread(kernel_task, sched_thread, 0);
    for (unsigned int i = 0; i < 32; ++i) {
        thread_block(0);
        if (current_processor()->idle_thread == idle &&
            (reaper->state & TH_WAIT) && (swapper->state & TH_WAIT) &&
            (load_thread->state & TH_WAIT))
            break;
    }
    require(current_processor()->idle_thread == idle &&
        (idle->state & TH_IDLE) && (reaper->state & TH_WAIT) &&
        (swapper->state & TH_WAIT) && (load_thread->state & TH_WAIT) &&
        sched_thread_id == load_thread, "scheduler service startup");
    amd64_console_puts("Mach scheduler: idle / reaper / swapper / load service PASS\r\n");
}

static void terminate_self(void)
{
    thread_t self = current_thread();
    exit_entered++;
    require(thread_terminate(self) == KERN_SUCCESS && !self->active &&
        (self->ast & AST_TERMINATE), "self termination request");
    /* A kernel service has no user-return AST boundary yet. */
    thread_halt_self();
    amd64_vm_boot_fail("terminated thread returned");
}

static void await_reap(int baseline)
{
    for (unsigned int i = 0; i < 64 && kernel_task->thread_count != baseline; ++i)
        thread_block(0);
    require(kernel_task->thread_count == baseline, "reaper did not remove thread");
}

static void swap_continue(void)
{
    require(current_thread()->kernel_stack != 0, "swapper supplied stack");
    swap_resumed = 1;
    terminate_self();
}

static void swap_worker(void)
{
    swap_waiting = 1;
    thread_wakeup((event_t)&swap_waiting);
    assert_wait((event_t)&swap_resumed, FALSE);
    thread_block(swap_continue);
    amd64_vm_boot_fail("discarded swap worker returned");
}

void amd64_sched_service_checks(void)
{
    amd64_sched_services_start();
    /* Wake the original periodic load service without claiming a timer tick. */
    long old_load = default_pset.load_average;
    clear_wait(load_thread, THREAD_AWAKENED, FALSE);
    for (unsigned int i = 0; i < 32 && !(load_thread->state & TH_WAIT); ++i)
        thread_block(0);
    require((load_thread->state & TH_WAIT) &&
        default_pset.load_average != old_load, "scheduler load calculation");
    amd64_console_puts("Mach scheduler: load service wake / calculation PASS\r\n");

    int baseline = kernel_task->thread_count;
    int task_refs = kernel_task->ref_count;
    int exits = exit_entered;
    /* Repeat with recycled thread/PCB/stack storage. */
    for (int i = 0; i < 16; ++i) {
        (void)kernel_thread(kernel_task, terminate_self, 0);
        await_reap(baseline);
        require(exit_entered == exits + i + 1 && kernel_task->ref_count == task_refs,
            "reaper task reference cleanup");
    }
    amd64_console_puts("Mach scheduler: self termination / reaper cleanup PASS\r\n");

    thread_t target = kernel_thread(kernel_task, swap_worker, 0);
    assert_wait((event_t)&swap_waiting, FALSE);
    thread_block(0);
    require(swap_waiting && (target->state & TH_SWAPPED) &&
        target->kernel_stack == 0, "swapper test discarded stack");
    unsigned int saved_limit = stack_free_limit;
    stack_free_limit = 0;
    stack_collect();
    stack_free_limit = saved_limit;
    require(stack_free_count == 0, "empty stack cache");
    unsigned int misses = stack_alloc_misses;
    thread_wakeup((event_t)&swap_resumed);
    await_reap(baseline);
    require(swap_resumed && stack_alloc_misses > misses &&
        kernel_task->ref_count == task_refs, "original swapin service path");
    amd64_console_puts("Mach scheduler: stack cache miss / swapin service PASS\r\n");

    /* Every other service is parked. Wake the test thread from the actual
     * idle loop, exercising the original PROCESSOR_IDLE/DISPATCHING path. */
    idle_armed = 1;
    assert_wait((event_t)&idle_event, FALSE);
    thread_block(0);
    require(!idle_armed && idle_seen == 1 &&
        current_processor()->state == PROCESSOR_RUNNING,
        "idle dispatch / wakeup");
    amd64_console_puts("Mach scheduler: idle dispatch / synthetic wakeup PASS\r\n");
}
