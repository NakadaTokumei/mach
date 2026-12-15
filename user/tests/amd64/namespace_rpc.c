/* Bootstrap namespace integration test, executed by the initial task. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>
#include <mach/machine/bootstrap_layout.h>
#include <mach/machine/startup.h>
#include <mach/notify.h>
#include <mach/mig_errors.h>
#include <mach/bootstrap.h>
#include <mach/service_registry.h>
#include "../../bootstrap/amd64/namespace.h"
#include "../../bootstrap/amd64/launcher.h"

extern void _start(void);
extern kern_return_t do_service_lookup(mach_port_t, service_name_t, mach_port_t *);

static kern_return_t receive_message(mach_port_t port, mach_msg_header_t *message,
    mach_msg_size_t size)
{
    return mach_msg(message, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, size,
        port, 5000, MACH_PORT_NULL);
}

static kern_return_t dispatch_one(mach_port_t port, mach_msg_id_t expected)
{
    union { mach_msg_header_t head; natural_t words[32]; } request = {0};
    if (receive_message(port, &request.head, sizeof(request)) ||
        request.head.msgh_id != expected || !bootstrap_namespace_dispatch(&request.head))
        return KERN_FAILURE;
    return KERN_SUCCESS;
}

/* An explicitly authorized startup task uses the original bootstrap.defs.
 * Its admin capability is set before thread_resume, never inherited by the
 * ordinary independent server. */
static unsigned int privileged_check(void)
{
    mach_port_t self = mach_task_self(), child, thread;
    mach_port_t admin = bootstrap_admin_port();
    mach_msg_header_t result;
    if (task_create(self, TRUE, &child) ||
        task_set_bootstrap_port(child, admin) ||
        bootstrap_launch_task(child, (natural_t)_start, BOOTSTRAP_STACK_TOP, 3, &thread)) return 1;
    if (dispatch_one(admin, 1000000) || receive_message(admin, &result, sizeof(result)) ||
        result.msgh_id != 6812) return 2;
    if (task_terminate(child) || mach_port_deallocate(self, thread) ||
        mach_port_deallocate(self, child)) return 3;
    return 0;
}

_Noreturn void privileged_child_main(void)
{
    mach_port_t self = mach_task_self(), bootstrap, host, device;
    if (!task_get_bootstrap_port(self, &bootstrap) &&
        !bootstrap_privileged_ports(bootstrap, &host, &device) &&
        MACH_PORT_VALID(host) && MACH_PORT_VALID(device) && host != mach_host_self() &&
        host != device && !mach_port_deallocate(self, host) &&
        !mach_port_deallocate(self, device)) {
        mach_msg_header_t result = {0};
        result.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        result.msgh_remote_port = bootstrap;
        result.msgh_id = 6812;
        (void)mach_msg(&result, MACH_SEND_MSG, sizeof(result), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
    }
    mach_port_t wait = mach_reply_port();
    mach_msg_header_t message;
    for (;;) (void)mach_msg(&message, MACH_RCV_MSG, 0, sizeof(message), wait, 0, MACH_PORT_NULL);
}

unsigned int namespace_rpc_check(mach_port_t public_port, mach_port_t server_task)
{
    unsigned int result = privileged_check();
    if (result) return result;
    mach_port_t self = mach_task_self(), receive, service, thread;
    mach_msg_type_name_t disposition;
    service_name_t name = "test.echo";
    /* Allocate the endpoint in the independent task's IPC space, then
     * extract exactly one send uref for the supervisor's registry. */
    if (mach_port_allocate(server_task, MACH_PORT_RIGHT_RECEIVE, &receive) ||
        mach_port_extract_right(server_task, receive, MACH_MSG_TYPE_MAKE_SEND,
            &service, &disposition) || disposition != MACH_MSG_TYPE_PORT_SEND ||
        bootstrap_register(name, service) ||
        bootstrap_register(name, service) != KERN_NAME_EXISTS) return 4;
    if (bootstrap_launch_task(server_task, BOOT_SERVER_ENTRY, BOOT_SERVER_TOP - MACH_STARTUP_STACK_SIZE, receive, &thread)) return 5;
    if (dispatch_one(public_port, 1000000) || dispatch_one(public_port, 6800) ||
        dispatch_one(public_port, 6800)) return 6;
    mach_port_t reply = mach_reply_port();
    /* Probe the generic server's error and success replies through real IPC. */
    mig_reply_header_t ping;
    for (unsigned i = 0; i < 2; ++i) {
        ping = (mig_reply_header_t){0};
        ping.Head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
        ping.Head.msgh_remote_port = service;
        ping.Head.msgh_local_port = reply;
        ping.Head.msgh_size = sizeof(ping.Head);
        ping.Head.msgh_id = 6810 + i;
        if (mach_msg(&ping.Head, MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT,
            sizeof(ping.Head), sizeof(ping), reply, 5000, MACH_PORT_NULL) ||
            ping.Head.msgh_size != sizeof(ping) || ping.Head.msgh_id != 6910 + i ||
            ping.RetCode != (i ? MIG_BAD_ID : KERN_SUCCESS)) return 7;
    }
    if (mach_port_destroy(self, reply)) return 7;
    if (task_terminate(server_task) || mach_port_deallocate(self, thread) ||
        mach_port_deallocate(self, server_task)) return 8;
    if (dispatch_one(bootstrap_notify_port(), MACH_NOTIFY_DEAD_NAME)) return 9;
    mach_port_t found;
    if (do_service_lookup(public_port, name, &found) != KERN_INVALID_NAME) return 10;
    /* Re-register the same name, proving that death actually freed the slot. */
    mach_port_t replacement = mach_reply_port();
    if (mach_port_insert_right(self, replacement, replacement, MACH_MSG_TYPE_MAKE_SEND) ||
        bootstrap_register(name, replacement) ||
        do_service_lookup(public_port, name, &found) || found != replacement ||
        mach_port_mod_refs(self, replacement, MACH_PORT_RIGHT_RECEIVE, -1) ||
        dispatch_one(bootstrap_notify_port(), MACH_NOTIFY_DEAD_NAME) ||
        do_service_lookup(public_port, name, &found) != KERN_INVALID_NAME) return 11;
    return 0;
}
