/* Hardware-only bootstrap child / original exc.defs server regression. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/exception.h>
#include <mach/exc.h>
#include <mach/mig_errors.h>
#include <mach/notify.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>

extern boolean_t exc_server(mach_msg_header_t *, mach_msg_header_t *);
extern const unsigned char exception_probe_start[], exception_probe_high[];
extern const unsigned char exception_probe_load[], exception_probe_break[];
extern const unsigned char exception_probe_end[];

static mach_port_t owner, endpoint, child, worker;
static unsigned int stage;

/* The original MIG dispatcher validates the wire ABI before calling us.
 * Consume both transferred send rights even when refusing an exception. */
kern_return_t catch_exception_raise(mach_port_t port, mach_port_t thread,
    mach_port_t task, integer_t type, integer_t code, integer_t subcode)
{
    struct amd64_thread_state state = {0};
    natural_t count = AMD64_THREAD_STATE_COUNT;
    int ok = port == endpoint && thread == worker && task == child &&
        thread_get_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state, &count) == KERN_SUCCESS &&
        count == AMD64_THREAD_STATE_COUNT;
    if (ok) {
        switch (stage) {
        case 0:
            ok = type == EXC_BAD_INSTRUCTION && code == EXC_AMD64_INVALID_OP &&
                state.rip == (natural_t)exception_probe_start;
            state.rip = (natural_t)exception_probe_high;
            break;
        case 1:
            ok = type == EXC_BAD_ACCESS && code == KERN_INVALID_ADDRESS &&
                (natural_t)subcode == 0x123456789000UL &&
                state.rip == (natural_t)exception_probe_load;
            state.rip = (natural_t)exception_probe_break;
            break;
        case 2:
            ok = type == EXC_BREAKPOINT && code == EXC_AMD64_BREAKPOINT &&
                state.rip == (natural_t)exception_probe_end;
            break;
        case 3:
            ok = type == EXC_BAD_INSTRUCTION && code == EXC_AMD64_INVALID_OP &&
                state.rip == (natural_t)exception_probe_end;
            break;
        default:
            ok = 0;
        }
    }
    if (ok && stage < 2) {
        /* A fault can set RF in the saved frame. The current MD state
         * interface does not allow users to set RF explicitly. */
        state.rflags &= ~0x10000UL;
        ok = thread_set_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state,
            AMD64_THREAD_STATE_COUNT) == KERN_SUCCESS;
    }
    kern_return_t tr = mach_port_deallocate(owner, thread);
    kern_return_t ta = mach_port_deallocate(owner, task);
    if (!ok || tr || ta) return KERN_INVALID_ARGUMENT;
    return ++stage == 4 ? KERN_FAILURE : KERN_SUCCESS;
}

unsigned int exception_rpc_check(mach_port_t receive)
{
    owner = mach_task_self();
    endpoint = receive;
    stage = 0;
    mach_port_t notify = mach_reply_port(), previous = MACH_PORT_DEAD;
    if (!MACH_PORT_VALID(notify) || task_create(owner, TRUE, &child) ||
        thread_create(child, &worker)) return 1;
    if (task_set_special_port(child, TASK_EXCEPTION_PORT, endpoint) ||
        mach_port_request_notification(owner, child, MACH_NOTIFY_DEAD_NAME, 0,
            notify, MACH_MSG_TYPE_MAKE_SEND_ONCE, &previous) || previous != MACH_PORT_NULL)
        return 2;
    struct amd64_thread_state state = { .rip = (natural_t)exception_probe_start,
        .rsp = 0x4000c000UL, .cs = 0x23, .ss = 0x1b, .rflags = 0x202 };
    if (thread_set_state(worker, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT) || thread_resume(worker)) return 3;
    for (unsigned int i = 0; i < 4; ++i) {
        union { mach_msg_header_t head; natural_t words[32]; } request = {0};
        mig_reply_header_t reply = {0};
        if (mach_msg(&request.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT,
            0, sizeof(request), endpoint, 5000, MACH_PORT_NULL)) return 4 + i;
        if (!exc_server(&request.head, &reply.Head) || stage != i + 1 ||
            reply.RetCode != (i == 3 ? KERN_FAILURE : KERN_SUCCESS) ||
            reply.Head.msgh_id != 2500 ||
            MACH_MSGH_BITS_REMOTE(reply.Head.msgh_bits) != MACH_MSG_TYPE_MOVE_SEND_ONCE)
            return 8 + i;
        if (mach_msg(&reply.Head, MACH_SEND_MSG, sizeof(reply),
            0, MACH_PORT_NULL, 0, MACH_PORT_NULL)) return 12 + i;
    }
    /* The final rejection must terminate the task, not resume UD2. The
     * original dead-name notification carries an additional dead-name uref. */
    mach_dead_name_notification_t dead = {0};
    mach_port_urefs_t refs;
    if (mach_msg(&dead.not_header, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0,
        sizeof(dead), notify, 5000, MACH_PORT_NULL) ||
        dead.not_header.msgh_id != MACH_NOTIFY_DEAD_NAME || dead.not_port != child)
        return 16;
    if (mach_port_get_refs(owner, child, MACH_PORT_RIGHT_DEAD_NAME, &refs) || refs != 2 ||
        mach_port_mod_refs(owner, child, MACH_PORT_RIGHT_DEAD_NAME, -2) ||
        mach_port_deallocate(owner, worker) || mach_port_destroy(owner, notify)) return 17;
    return 0;
}
