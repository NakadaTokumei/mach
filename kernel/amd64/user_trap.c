/* AMD64 Mach trap entry. The original table defines the trap numbers.
 * Use exact function types when calling through its legacy generic pointer. */
#include <machine/user.h>
#include <machine/cpu.h>
#include <machine/machspl.h>
#include <machine/mach_pmap.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <kern/ast.h>
#include <kern/sched_prim.h>
#include <kern/syscall_sw.h>
#include <mach/message.h>
#include <mach/mach_traps.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <stdint.h>

extern void ast_check(void);
extern _Noreturn void amd64_vm_boot_fail(const char *message);

unsigned long amd64_mach_trap_call(struct amd64_trap_frame *f)
{
    /* Unsigned negation also handles INT64_MIN without signed overflow. */
    unsigned long number = 0UL - f->rax;
    if (number < 10 || number >= (unsigned long)mach_trap_count)
        return KERN_INVALID_ARGUMENT;
    mach_trap_t *entry = &mach_trap_table[number];
    switch (number) {
    case 26: case 27: case 28: case 29:
        if (entry->mach_trap_arg_count == 0)
            return ((mach_port_t (*)(void))entry->mach_trap_function)();
        break;
    case 25: {
        typedef mach_msg_return_t (*message_trap_t)(mach_msg_header_t *,
            mach_msg_option_t, mach_msg_size_t, mach_msg_size_t, mach_port_t,
            mach_msg_timeout_t, mach_port_t);
        if (entry->mach_trap_arg_count != 7 || f->rdx > AMD64_PAGE_SIZE ||
            f->r10 > 4 * AMD64_PAGE_SIZE)
            break;
        /* Receive capacity includes original MIG inline info arrays; send
         * remains limited to one page. Inline rights are validated after the message is copied.
         * OOL descriptors and notification options remain disabled. */
        const unsigned long options = MACH_SEND_MSG | MACH_RCV_MSG |
            MACH_SEND_TIMEOUT | MACH_RCV_TIMEOUT;
        if ((f->rsi & ~options) || f->r12 != MACH_PORT_NULL)
            break;
        if ((f->rsi & MACH_RCV_MSG) && f->r10 < sizeof(mach_msg_header_t))
            return MACH_RCV_INVALID_DATA;
        if (f->rsi & MACH_SEND_MSG) {
            mach_msg_header_t header;
            if (f->rdx < sizeof(header) ||
                copyin(f->rdi, (vm_offset_t)&header, sizeof(header)))
                return MACH_SEND_INVALID_DATA;
        }
        return (unsigned int)((message_trap_t)entry->mach_trap_function)(
            (mach_msg_header_t *)f->rdi, (mach_msg_option_t)f->rsi,
            (mach_msg_size_t)f->rdx, (mach_msg_size_t)f->r10,
            (mach_port_t)f->r8, (mach_msg_timeout_t)f->r9, (mach_port_t)f->r12);
    }
    default:
        break;
    }
    return KERN_INVALID_ARGUMENT;
}

/* User AST may discard this kernel stack. The complete user frame must live
 * in the PCB before invoking the original continuation-based AST handler. */
static thread_t user_thread(void)
{
    thread_t self = current_thread();
    if (!self || !self->pcb || !self->pcb->user_state_valid ||
        self->task->map == kernel_map ||
        amd64_mach_pmap_current() != vm_map_pmap(self->task->map))
        amd64_vm_boot_fail("invalid Mach user return context");
    return self;
}

static void drain_user_ast(void)
{
    thread_t self = user_thread();
    (void)splhigh();
    ast_check();
    while (ast_needed(0)) {
        if (ast_needed(0) & AST_BLOCK)
            ++self->pcb->user_ast_requests;
        ast_taken();
        (void)splhigh();
        ast_check();
    }
}

void amd64_user_ast(struct amd64_trap_frame *frame)
{
    thread_t self = user_thread();
    self->pcb->user_state = *frame;
    drain_user_ast();
    *frame = self->pcb->user_state;
}

int amd64_mach_trap(struct amd64_trap_frame *frame)
{
    if (frame->cs != AMD64_USER_CS || frame->ss != AMD64_USER_DS)
        return 0;
    thread_t self = user_thread();
    self->pcb->user_state = *frame;
    /* Trap runs at base SPL; blocking calls can use original continuations. */
    (void)spl0();
    unsigned long result = amd64_mach_trap_call(frame);
    (void)splhigh();
    self->pcb->user_state.rax = result;
    drain_user_ast();
    *frame = self->pcb->user_state;
    return 1;
}

void thread_set_syscall_return(thread_t thread, kern_return_t result)
{
    if (!thread || !thread->pcb || !thread->pcb->user_state_valid)
        amd64_vm_boot_fail("invalid syscall result state");
    thread->pcb->user_state.rax = (unsigned int)result;
}

void thread_exception_return(void)
{
    drain_user_ast();
#ifdef AMD64_VM_NATIVE_TEST
    amd64_vm_boot_fail("native model cannot return to Mach CPL3");
#else
    amd64_user_enter(&user_thread()->pcb->user_state);
#endif
}

_Noreturn void thread_syscall_return(kern_return_t result)
{
    thread_set_syscall_return(user_thread(), result);
    thread_exception_return();
    amd64_vm_boot_fail("user return unexpectedly returned");
}
