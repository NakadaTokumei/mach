/* AMD64 UP thread context and task address-space selection. */
#include <machine/thread.h>
#include <machine/user_context.h>
#include <machine/descriptor.h>
#include <machine/mach_pmap.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/sched_prim.h>
#include <kern/zalloc.h>
#include <kern/mach_param.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <mach/vm_param.h>
#include <mach/kern_return.h>
#include <stdint.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);
static zone_t pcb_zone;
static thread_t previous_thread;
static struct amd64_context boot_context;

void pcb_module_init(void)
{
    amd64_user_context_init();
    pcb_zone = zinit(sizeof(struct pcb), THREAD_MAX * sizeof(struct pcb),
        PAGE_SIZE, FALSE, "amd64 pcb");
}
void pcb_init(thread_t thread)
{
    thread->pcb = (pcb_t)zalloc(pcb_zone);
    if (!thread->pcb)
        amd64_vm_boot_fail("pcb allocation");
    *thread->pcb = (struct pcb){0};
    amd64_user_context_reset(thread->pcb);
}
void pcb_terminate(thread_t thread)
{
    zfree(pcb_zone, (vm_offset_t)thread->pcb);
    thread->pcb = 0;
}
void pcb_collect(thread_t thread) { (void)thread; }

static _Noreturn void context_returned(void)
{
    amd64_vm_boot_fail("kernel continuation returned");
}
static void enter_thread(void *arg)
{
    (void)arg;
    thread_continue(previous_thread);
    context_returned();
}
void stack_attach(thread_t thread, vm_offset_t stack, void (*resume)(thread_t))
{
    if (resume != thread_continue || !amd64_context_init(&thread->pcb->kernel_context,
        (void *)stack, KERNEL_STACK_SIZE, enter_thread, 0, context_returned))
        amd64_vm_boot_fail("stack_attach");
    thread->kernel_stack = stack;
}
vm_offset_t stack_detach(thread_t thread)
{
    vm_offset_t stack = thread->kernel_stack;
    thread->kernel_stack = 0;
    return stack;
}
static void select_context(thread_t next)
{
    if (!next || !next->pcb || !next->kernel_stack || !next->task ||
        !next->task->map || !vm_map_pmap(next->task->map))
        amd64_vm_boot_fail("invalid thread address space");

    /* The scheduler enters here at splsched. Both the outgoing stack and
     * incoming stack are in the shared supervisor-only kernel mapping. */
    pmap_activate(vm_map_pmap(next->task->map), next, 0);
    active_threads[0] = next;
    active_stacks[0] = next->kernel_stack;
#ifndef AMD64_VM_NATIVE_TEST
    amd64_tss_set_rsp0(next->kernel_stack + KERNEL_STACK_SIZE);
#endif
}
thread_t switch_context(thread_t old, continuation_t continuation, thread_t next)
{
    if (old->pcb->preempt_active)
        ++old->pcb->preemptions;
    old->swap_func = continuation;
    previous_thread = old;
    amd64_user_context_save(old->pcb);
    select_context(next);
    amd64_user_context_restore(next->pcb);
    amd64_context_switch(&old->pcb->kernel_context, &next->pcb->kernel_context);
    return previous_thread;
}
_Noreturn void amd64_launch_thread(thread_t next)
{
    previous_thread = THREAD_NULL;
    select_context(next);
    amd64_user_context_restore(next->pcb);
    amd64_context_switch(&boot_context, &next->pcb->kernel_context);
    context_returned();
}
void stack_handoff(thread_t old, thread_t next)
{
    (void)old; (void)next;
    amd64_vm_boot_fail("stack handoff not enabled");
}
void call_continuation(continuation_t continuation)
{
    if (!continuation || !current_stack())
        amd64_vm_boot_fail("invalid continuation stack");
    amd64_context_restart((void *)(current_stack() + KERNEL_STACK_SIZE),
        continuation, context_returned);
}
