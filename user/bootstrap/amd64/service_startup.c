#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/task_special_ports.h>
#include "service_startup.h"

extern void mach_msg_destroy(mach_msg_header_t *);

void service_startup_release(struct service_startup *s)
{
    mach_port_t self = mach_task_self();
    if (MACH_PORT_VALID(s->report)) (void)mach_port_destroy(self, s->report);
    if (MACH_PORT_VALID(s->endpoint)) (void)mach_port_deallocate(self, s->endpoint);
    if (MACH_PORT_VALID(s->thread)) (void)mach_port_deallocate(self, s->thread);
    if (MACH_PORT_VALID(s->task)) (void)mach_port_deallocate(self, s->task);
    *s = (struct service_startup){0};
}

void service_startup_abort(struct service_startup *s)
{
    if (MACH_PORT_VALID(s->task)) (void)task_terminate(s->task);
    service_startup_release(s);
}

kern_return_t service_startup_prepare(mach_port_t task, struct service_startup *s)
{
    mach_port_t self = mach_task_self();
    mach_msg_type_name_t disposition;
    *s = (struct service_startup){ .task = task };
    kern_return_t kr = mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &s->receive);
    if (!kr) kr = mach_port_extract_right(task, s->receive, MACH_MSG_TYPE_MAKE_SEND,
        &s->endpoint, &disposition);
    if (!kr && disposition != MACH_MSG_TYPE_PORT_SEND) kr = KERN_FAILURE;
    if (!kr) kr = mach_port_allocate(self, MACH_PORT_RIGHT_RECEIVE, &s->report);
    if (!kr) kr = mach_port_insert_right(self, s->report, s->report, MACH_MSG_TYPE_MAKE_SEND);
    if (!kr) kr = task_set_bootstrap_port(task, s->report);
    if (kr) service_startup_abort(s);
    return kr;
}

kern_return_t service_startup_wait(struct service_startup *s, mach_msg_id_t expected)
{
    mach_msg_header_t message = {0};
    kern_return_t kr = mach_msg(&message, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0,
        sizeof(message), s->report, 5000, MACH_PORT_NULL);
    if (kr) return kr;
    if (message.msgh_id != expected || message.msgh_size != sizeof(message) ||
        (message.msgh_bits & MACH_MSGH_BITS_COMPLEX) ||
        MACH_PORT_VALID(message.msgh_remote_port)) {
        mach_msg_destroy(&message);
        return KERN_FAILURE;
    }
    return KERN_SUCCESS;
}

/* Only this private status capability is inherited by a startup service.
 * Clear the special port immediately; the service keeps one send uref. */
mach_port_t service_startup_report(void)
{
    mach_port_t self = mach_task_self(), report = MACH_PORT_NULL;
    mach_port_t cleared = MACH_PORT_DEAD;
    if (task_get_bootstrap_port(self, &report) || !MACH_PORT_VALID(report) ||
        task_set_bootstrap_port(self, MACH_PORT_NULL) ||
        task_get_bootstrap_port(self, &cleared) || cleared != MACH_PORT_NULL)
        service_park();
    return report;
}

kern_return_t service_send_status(mach_port_t port, mach_msg_id_t id)
{
    mach_msg_header_t message = {0};
    message.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    message.msgh_remote_port = port;
    message.msgh_id = id;
    return mach_msg(&message, MACH_SEND_MSG | MACH_SEND_TIMEOUT, sizeof(message),
        0, MACH_PORT_NULL, 5000, MACH_PORT_NULL);
}

_Noreturn void service_park(void)
{
    mach_port_t wait = mach_reply_port();
    mach_msg_header_t message;
    for (;;) (void)mach_msg(&message, MACH_RCV_MSG, 0, sizeof(message), wait, 0, MACH_PORT_NULL);
}
