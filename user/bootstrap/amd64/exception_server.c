/* Independent exception service. The initial private probe exercises
 * state recovery; after it completes, unhandled exceptions are rejected. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/exception.h>
#include <mach/exc.h>
#include <mach/mig_errors.h>
#include <mach/mig_support.h>
#include <mach/thread_status.h>
#include "service_startup.h"

extern boolean_t exc_server(mach_msg_header_t *, mach_msg_header_t *);
extern void mach_msg_destroy(mach_msg_header_t *);
static mach_port_t owner, endpoint, child, worker;
static unsigned int stage;
static boolean_t rejected_probe;
static struct { natural_t start, high, load, brk, end; } probe;

/* The original MIG dispatcher validates the wire ABI before calling us.
 * Consume both transferred send rights even when refusing an exception. */
kern_return_t catch_exception_raise(mach_port_t port, mach_port_t thread,
    mach_port_t task, integer_t type, integer_t code, integer_t subcode)
{
    struct amd64_thread_state state = {0};
    natural_t count = AMD64_THREAD_STATE_COUNT;
    /* After the recovery probe, no arbitrary instruction is skipped.
     * Verify one more UD2 request to exercise the persistent reject path. */
    if (stage == 4 && !rejected_probe && port == endpoint && type == EXC_BAD_INSTRUCTION &&
        code == EXC_AMD64_INVALID_OP &&
        thread_get_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state, &count)
            == KERN_SUCCESS && count == AMD64_THREAD_STATE_COUNT &&
        state.rip == probe.start) rejected_probe = TRUE;
    int ok = port == endpoint && stage < 4 &&
        (stage == 0 || (thread == worker && task == child)) &&
        thread_get_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state, &count) == KERN_SUCCESS &&
        count == AMD64_THREAD_STATE_COUNT;
    if (ok) {
        switch (stage) {
        case 0:
            ok = type == EXC_BAD_INSTRUCTION && code == EXC_AMD64_INVALID_OP &&
                state.rip == probe.start;
            state.rip = probe.high;
            break;
        case 1:
            ok = type == EXC_BAD_ACCESS && code == KERN_INVALID_ADDRESS &&
                (natural_t)subcode == 0x123456789000UL &&
                state.rip == probe.load;
            state.rip = probe.brk;
            break;
        case 2:
            ok = type == EXC_BREAKPOINT && code == EXC_AMD64_BREAKPOINT &&
                state.rip == probe.end;
            break;
        case 3:
            ok = type == EXC_BAD_INSTRUCTION && code == EXC_AMD64_INVALID_OP &&
                state.rip == probe.end;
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
    if (ok && stage == 0) {
        /* Retain the first pair of transferred rights to authenticate the
         * remaining probe requests. The endpoint is private to this test. */
        worker = thread;
        child = task;
        ++stage;
        return KERN_SUCCESS;
    }
    kern_return_t tr = mach_port_deallocate(owner, thread);
    kern_return_t ta = mach_port_deallocate(owner, task);
    if (tr || ta) return KERN_INVALID_ARGUMENT;
    if (stage == 4) return KERN_FAILURE;
    if (!ok) return KERN_INVALID_ARGUMENT;
    if (++stage != 4) return KERN_SUCCESS;
    (void)mach_port_deallocate(owner, worker);
    (void)mach_port_deallocate(owner, child);
    worker = child = MACH_PORT_NULL;
    return KERN_FAILURE; /* No handler: original Mach terminates the task. */
}

_Noreturn void service_main(mach_port_t receive, natural_t start,
    natural_t high, natural_t load, natural_t brk, natural_t end)
{
    mig_init(0);
    owner = mach_task_self();
    endpoint = receive;
    probe.start = start; probe.high = high; probe.load = load;
    probe.brk = brk; probe.end = end;
    mach_port_t report = service_startup_report();
    if (service_send_status(report, SERVICE_READY)) service_park();
    for (;;) {
        union { mach_msg_header_t head; natural_t words[32]; } request = {0};
        mig_reply_header_t reply = {0};
        unsigned int before = stage;
        if (mach_msg(&request.head, MACH_RCV_MSG, 0, sizeof(request),
            endpoint, 0, MACH_PORT_NULL)) continue;
        boolean_t handled = exc_server(&request.head, &reply.Head);
        if (!handled || reply.RetCode == MIG_BAD_ARGUMENTS) {
            request.head.msgh_remote_port = MACH_PORT_NULL;
            mach_msg_destroy(&request.head);
        }
        if (MACH_PORT_VALID(reply.Head.msgh_remote_port) &&
            mach_msg(&reply.Head, MACH_SEND_MSG | MACH_SEND_TIMEOUT,
                reply.Head.msgh_size, 0, MACH_PORT_NULL, 5000, MACH_PORT_NULL)) {
            mach_msg_destroy(&reply.Head);
            if (MACH_PORT_VALID(report)) service_park();
        }
        if (before < 4 && stage == 4 && MACH_PORT_VALID(report)) {
            if (service_send_status(report, SERVICE_COMPLETE)) service_park();
        } else if (rejected_probe && MACH_PORT_VALID(report)) {
            if (service_send_status(report, SERVICE_PERSISTENT)) service_park();
            (void)mach_port_deallocate(owner, report);
            report = MACH_PORT_NULL;
        }
    }
}
