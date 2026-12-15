/* CPL3 exception regression driven by the bootstrap supervisor. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/notify.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>
#include <mach/machine/bootstrap_layout.h>

#include "../../bootstrap/amd64/launcher.h"
#include "../../bootstrap/amd64/service_startup.h"

extern const unsigned char exception_probe_start[], exception_probe_high[];
extern const unsigned char exception_probe_load[], exception_probe_break[];
extern const unsigned char exception_probe_end[];

/* The first client exercises recovery; the second inherits the persistent
 * endpoint and must be rejected without entering the recovery policy. */
static unsigned int run_probe(struct service_startup *startup,
    boolean_t inherited, mach_msg_id_t expected)
{
    mach_port_t owner = mach_task_self(), child = MACH_PORT_NULL, worker = MACH_PORT_NULL;
    mach_port_t notify = mach_reply_port(), previous = MACH_PORT_DEAD;
    if (!MACH_PORT_VALID(notify) || task_create(owner, TRUE, &child) ||
        thread_create(child, &worker)) return 3;
    if ((!inherited && task_set_special_port(child, TASK_EXCEPTION_PORT, startup->endpoint)) ||
        mach_port_request_notification(owner, child, MACH_NOTIFY_DEAD_NAME, 0,
            notify, MACH_MSG_TYPE_MAKE_SEND_ONCE, &previous) || previous != MACH_PORT_NULL)
        return 4;
    if (inherited) {
        mach_port_t actual;
        if (task_get_special_port(child, TASK_EXCEPTION_PORT, &actual) ||
            actual != startup->endpoint || mach_port_deallocate(owner, actual)) return 4;
    }
    struct amd64_thread_state state = { .rip = (natural_t)exception_probe_start,
        .rsp = BOOTSTRAP_STACK_TOP, .cs = 0x23, .ss = 0x1b, .rflags = 0x202 };
    if (thread_set_state(worker, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT) || thread_resume(worker)) return 5;
    if (service_startup_wait(startup, expected)) return 6;
    mach_dead_name_notification_t dead = {0};
    mach_port_urefs_t refs;
    if (mach_msg(&dead.not_header, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0,
        sizeof(dead), notify, 5000, MACH_PORT_NULL) ||
        dead.not_header.msgh_id != MACH_NOTIFY_DEAD_NAME || dead.not_port != child)
        return 7;
    if (mach_port_get_refs(owner, child, MACH_PORT_RIGHT_DEAD_NAME, &refs) || refs != 2 ||
        mach_port_mod_refs(owner, child, MACH_PORT_RIGHT_DEAD_NAME, -2) ||
        mach_port_deallocate(owner, worker) || mach_port_destroy(owner, notify)) return 8;
    return 0;
}

/* The supervisor owns the probe task; its exception endpoint is owned by
 * an independently loaded service with no privileged host capability. */
unsigned int exception_rpc_check(mach_port_t exception_task)
{
    mach_port_t owner = mach_task_self();
    struct service_startup startup;
    if (service_startup_prepare(exception_task, &startup)) return 1;
    struct amd64_thread_state server = {
        .rip = EXCEPTION_SERVER_ENTRY, .rsp = EXCEPTION_SERVER_TOP,
        .cs = 0x23, .ss = 0x1b, .rflags = 0x202,
        .rdi = startup.receive, .rsi = (natural_t)exception_probe_start,
        .rdx = (natural_t)exception_probe_high, .rcx = (natural_t)exception_probe_load,
        .r8 = (natural_t)exception_probe_break, .r9 = (natural_t)exception_probe_end
    };
    if (bootstrap_launch_state(exception_task, &server, &startup.thread) ||
        service_startup_wait(&startup, SERVICE_READY)) {
        service_startup_abort(&startup);
        return 2;
    }
    unsigned int result = run_probe(&startup, FALSE, SERVICE_COMPLETE);
    if (result) return result;
    /* Install the persistent reject-by-default service for future children.
     * The kernel owns the special-port reference after the local uref drops. */
    if (task_set_special_port(owner, TASK_EXCEPTION_PORT, startup.endpoint)) return 9;
    result = run_probe(&startup, TRUE, SERVICE_PERSISTENT);
    if (result) return 10 + result;
    service_startup_release(&startup);
    return 0;
}
