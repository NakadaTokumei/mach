/* Native integer, floating-point and TLS thread state. */
#include <machine/cpu.h>
#include <machine/user.h>
#include <machine/user_context.h>
#include <machine/machspl.h>
#include <machine/mach_pmap.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <mach/thread_status.h>
#include <mach/vm_param.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);

#define USER_RFLAGS_REQUIRED 0x202UL /* reserved bit 1 and IF */
#define USER_RFLAGS_ALLOWED  0xad7UL /* arithmetic flags, IF, OF, bit 1 */

static int valid_state(const struct amd64_thread_state *s)
{
    return s->rip >= VM_MIN_ADDRESS && s->rip < VM_MAX_ADDRESS &&
        s->rsp > VM_MIN_ADDRESS && s->rsp < VM_MAX_ADDRESS &&
        s->cs == AMD64_USER_CS && s->ss == AMD64_USER_DS &&
        (s->rflags & USER_RFLAGS_REQUIRED) == USER_RFLAGS_REQUIRED &&
        !(s->rflags & ~USER_RFLAGS_ALLOWED);
}

kern_return_t thread_setstatus(thread_t thread, int flavor,
    thread_state_t state, natural_t count)
{
    if (!thread || !thread->pcb || !thread->task ||
        thread->task->map == kernel_map || !state)
        return KERN_INVALID_ARGUMENT;
    if (flavor == AMD64_TLS_STATE && thread == current_thread()) {
        spl_t level = splsched();
        kern_return_t kr = amd64_user_context_set(thread->pcb, flavor, state, count);
        if (kr == KERN_SUCCESS)
            amd64_user_tls_restore(thread->pcb);
        splx(level);
        return kr;
    }
    if (flavor == AMD64_FLOAT_STATE || flavor == AMD64_TLS_STATE)
        return amd64_user_context_set(thread->pcb, flavor, state, count);
    if (flavor != AMD64_THREAD_STATE || count != AMD64_THREAD_STATE_COUNT)
        return KERN_INVALID_ARGUMENT;
    const struct amd64_thread_state *s = (const void *)state;
    if (!valid_state(s))
        return KERN_INVALID_ARGUMENT;
    thread->pcb->user_state = (struct amd64_trap_frame){
        .rax = s->rax, .rbx = s->rbx, .rcx = s->rcx, .rdx = s->rdx,
        .rsi = s->rsi, .rdi = s->rdi, .rbp = s->rbp, .rsp = s->rsp,
        .r8 = s->r8, .r9 = s->r9, .r10 = s->r10, .r11 = s->r11,
        .r12 = s->r12, .r13 = s->r13, .r14 = s->r14, .r15 = s->r15,
        .rip = s->rip, .rflags = s->rflags, .cs = s->cs, .ss = s->ss
    };
    thread->pcb->user_state_valid = 1;
    return KERN_SUCCESS;
}

kern_return_t thread_getstatus(thread_t thread, int flavor,
    thread_state_t state, natural_t *count)
{
    if (!thread || !thread->pcb || !state || !count)
        return KERN_INVALID_ARGUMENT;
    if (flavor == THREAD_STATE_FLAVOR_LIST) {
        if (*count < 3)
            return KERN_INVALID_ARGUMENT;
        state[0] = AMD64_THREAD_STATE;
        state[1] = AMD64_FLOAT_STATE;
        state[2] = AMD64_TLS_STATE;
        *count = 3;
        return KERN_SUCCESS;
    }
    if (flavor == AMD64_FLOAT_STATE || flavor == AMD64_TLS_STATE) {
        if (!thread->task || thread->task->map == kernel_map)
            return KERN_INVALID_ARGUMENT;
        if (flavor == AMD64_TLS_STATE && thread == current_thread()) {
            spl_t level = splsched();
            amd64_user_tls_save(thread->pcb);
            kern_return_t kr = amd64_user_context_get(thread->pcb, flavor, state, count);
            splx(level);
            return kr;
        }
        return amd64_user_context_get(thread->pcb, flavor, state, count);
    }
    if (flavor != AMD64_THREAD_STATE || *count < AMD64_THREAD_STATE_COUNT ||
        !thread->pcb->user_state_valid)
        return KERN_INVALID_ARGUMENT;
    const struct amd64_trap_frame *f = &thread->pcb->user_state;
    struct amd64_thread_state *s = (void *)state;
    *s = (struct amd64_thread_state){
        .rax = f->rax, .rbx = f->rbx, .rcx = f->rcx, .rdx = f->rdx,
        .rsi = f->rsi, .rdi = f->rdi, .rbp = f->rbp, .rsp = f->rsp,
        .r8 = f->r8, .r9 = f->r9, .r10 = f->r10, .r11 = f->r11,
        .r12 = f->r12, .r13 = f->r13, .r14 = f->r14, .r15 = f->r15,
        .rip = f->rip, .rflags = f->rflags, .cs = f->cs, .ss = f->ss
    };
    *count = AMD64_THREAD_STATE_COUNT;
    return KERN_SUCCESS;
}

void thread_bootstrap_return(void)
{
    thread_t self = current_thread();
    if (!self || !self->pcb || !self->pcb->user_state_valid ||
        self->task->map == kernel_map ||
        amd64_mach_pmap_current() != vm_map_pmap(self->task->map))
        amd64_vm_boot_fail("invalid user bootstrap state");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_vm_boot_fail("native model cannot enter Mach CPL3");
#else
    amd64_user_enter(&self->pcb->user_state);
#endif
}
