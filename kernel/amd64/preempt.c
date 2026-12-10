/* UP kernel preemption at an explicitly safe, lock-free IRQ return boundary.
 * Original ast_taken() is for user return and discards the kernel stack.
 * Here AST_BLOCK must retain the interrupted stack and complete with IRETQ.
 */
#include <machine/irq.h>
#include <machine/machspl.h>
#include <kern/thread.h>
#include <kern/processor.h>
#include <kern/ast.h>
#include <kern/sched_prim.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);

void amd64_preempt_enter(void)
{
    spl_t s = splsched();
    thread_t self = current_thread();
    if (!s || !self->pcb || self->pcb->preemptible || self->pcb->preempt_active)
        amd64_vm_boot_fail("invalid preemption window entry");
    self->pcb->preemptible = 1;
    splx(s);
}

void amd64_preempt_leave(void)
{
    spl_t s = splsched();
    thread_t self = current_thread();
    if (!s || !self->pcb || !self->pcb->preemptible || self->pcb->preempt_active)
        amd64_vm_boot_fail("invalid preemption window exit");
    self->pcb->preemptible = 0;
    splx(s);
}

/* Called after the PIC EOI, with IF clear. Do not enable IRQs in the
 * suspended interrupt frame: thread_block restores its caller's SPL.
 * Only this thread owns its in-flight frame, so another thread may receive
 * timer interrupts while this one is suspended. */
void amd64_preempt_irq_return(int interrupted_if)
{
    if (!interrupted_if)
        return;
    thread_t self = current_thread();
    processor_t p = current_processor();
    if (!self || !self->pcb || !self->pcb->preemptible ||
        self->pcb->preempt_active || p->state != PROCESSOR_RUNNING ||
        self == p->idle_thread || self->state != TH_RUN ||
        !(ast_needed(0) & AST_BLOCK))
        return;

    self->pcb->preempt_active = 1;
    thread_block(0); /* consumes AST_BLOCK; preserve IRQ and kernel frames */
    if (current_thread() != self || splsched() != 0 ||
        !self->pcb->preempt_active)
        amd64_vm_boot_fail("preemption return context / IF");
    self->pcb->preempt_active = 0;
}
