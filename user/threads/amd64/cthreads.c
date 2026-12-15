/* AMD64 freestanding C Threads backend. The original M:N scheduler remains
 * in ../cthreads.c and ../cprocs.c; here each cthread owns one Mach thread. */
#include <mach.h>
#include <mach/thread_status.h>
#include <mach/vm_prot.h>
#include <mach/mig_support.h>
#include "../../crt/amd64/tls.h"
#include "../../crt/mach_crt.h"
#include "cthreads.h"

#define CTHREAD_STACK_SIZE (64UL * 1024)
struct cthread {
    cthread_fn_t func;
    void *arg, *result, *data;
    const char *name;
    mach_port_t thread;
    vm_offset_t stack;
    vm_size_t stack_size;
    struct mach_tls_block tls;
    unsigned int returned, joining;
};
static struct cthread main_thread;

vm_offset_t cthread_init(void)
{
    if (!mach_tls_ready()) return 0;
    struct mach_tcb *tcb = mach_tcb_current();
    if (!tcb->cthread) tcb->cthread = &main_thread;
    vm_offset_t sp;
    __asm__ volatile("movq %%rsp,%0" : "=r"(sp));
    return sp; /* no stack replacement in the 1:1 backend */
}

cthread_t cthread_self(void)
{
    return mach_tls_ready() ? mach_tcb_current()->cthread : NO_CTHREAD;
}

_Noreturn void cthread_exit(void *result)
{
    cthread_t self = cthread_self();
    if (!self || self == &main_thread) mach_exit((int)(natural_t)result);
    self->result = result;
    __atomic_store_n(&self->returned, 1, __ATOMIC_RELEASE);
    /* The joiner halts the kernel thread before freeing its stack and TCB.
     * Do not self-terminate and race the joiner's reclamation. */
    for (;;) cthread_yield();
}

static _Noreturn void cthread_body(cthread_t self)
{
    cthread_exit(self->func(self->arg));
}

cthread_t cthread_fork(cthread_fn_t func, void *arg)
{
    if (!func || !cthread_self() || !vm_page_size) return NO_CTHREAD;
    mach_port_t task = mach_task_self();
    vm_offset_t address = 0;
    if (vm_allocate(task, &address, sizeof(struct cthread), TRUE)) return NO_CTHREAD;
    cthread_t t = (void *)address;
    *t = (struct cthread){ .func = func, .arg = arg };
    if (mach_tls_create(&t->tls)) goto fail;
    t->tls.tcb->cthread = t;
    t->stack_size = CTHREAD_STACK_SIZE + vm_page_size;
    if (vm_allocate(task, &t->stack, t->stack_size, TRUE)) goto fail;
    if (vm_protect(task, t->stack, vm_page_size, FALSE, VM_PROT_NONE)) goto fail;
    vm_offset_t sp = t->stack + t->stack_size - sizeof(natural_t);
    *(natural_t *)sp = 0;
    if (thread_create(task, &t->thread)) goto fail;
    struct amd64_thread_state state = {
        .rip = (natural_t)cthread_body, .rsp = sp, .rdi = (natural_t)t,
        .cs = 0x23, .ss = 0x1b, .rflags = 0x202
    };
    struct amd64_tls_state tls = { (natural_t)t->tls.tcb };
    if (thread_set_state(t->thread, AMD64_THREAD_STATE, (thread_state_t)&state,
            AMD64_THREAD_STATE_COUNT) ||
        thread_set_state(t->thread, AMD64_TLS_STATE, (thread_state_t)&tls,
            AMD64_TLS_STATE_COUNT) || thread_resume(t->thread)) goto fail;
    return t;
fail:
    if (MACH_PORT_VALID(t->thread)) {
        /* A failed resume may have reached the kernel. Never unmap a stack
         * unless the thread is known to have stopped. */
        if (thread_terminate(t->thread)) return NO_CTHREAD;
        (void)mach_port_deallocate(task, t->thread);
    }
    if (t->stack) (void)vm_deallocate(task, t->stack, t->stack_size);
    if (t->tls.size) (void)mach_tls_destroy(&t->tls);
    (void)vm_deallocate(task, address, sizeof(*t));
    return NO_CTHREAD;
}

kern_return_t cthread_join_result(cthread_t t, void **result)
{
    if (!cthread_self() || !t || !result || t == cthread_self() || t == &main_thread ||
        __atomic_exchange_n(&t->joining, 1, __ATOMIC_ACQUIRE))
        return KERN_INVALID_ARGUMENT;
    while (!__atomic_load_n(&t->returned, __ATOMIC_ACQUIRE)) cthread_yield();
    kern_return_t kr = thread_terminate(t->thread);
    if (kr) {
        __atomic_store_n(&t->joining, 0, __ATOMIC_RELEASE);
        return kr;
    }
    *result = t->result;
    mach_port_t task = mach_task_self();
    /* Termination has halted the owner. Its cached receive right is now
     * safe to destroy using the joining thread's separate MIG slot. */
    if (MACH_PORT_VALID(t->tls.tcb->reply_port))
        (void)mach_port_destroy(task, t->tls.tcb->reply_port);
    (void)mach_port_deallocate(task, t->thread);
    (void)vm_deallocate(task, t->stack, t->stack_size);
    (void)mach_tls_destroy(&t->tls);
    (void)vm_deallocate(task, (vm_offset_t)t, sizeof(*t));
    return KERN_SUCCESS;
}

void *cthread_join(cthread_t t)
{
    void *result = 0;
    if (cthread_join_result(t, &result)) return 0;
    return result;
}

void cthread_set_name(cthread_t t, const char *name) { t->name = name; }
const char *cthread_name(cthread_t t) { return t->name ? t->name : "?"; }
void cthread_set_data(cthread_t t, void *data) { t->data = data; }
void *cthread_data(cthread_t t) { return t->data; }
