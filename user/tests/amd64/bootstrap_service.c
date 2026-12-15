/* Small standalone bootstrap service for the AMD64 bring-up profile.
 * Uses the original Mach bootstrap special port and generated MIG clients.
 * This is not the historical device/default-pager bootstrap executable. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/mig_support.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>
#include <mach/machine/bootstrap_layout.h>
#include "../../bootstrap/amd64/namespace.h"
#include "../../bootstrap/amd64/service_startup.h"

extern void _start(void);
extern unsigned int device_rpc_check(mach_port_t);
extern unsigned int ata_rpc_check(mach_port_t, boolean_t *);
extern unsigned int exception_rpc_check(mach_port_t exception_task);
extern unsigned int pager_rpc_check(mach_port_t receive);
extern unsigned int default_pager_launch(mach_port_t task, mach_port_t host_priv,
    struct service_startup *startup);
extern _Noreturn void pager_child_main(void);
extern _Noreturn void privileged_child_main(void);
extern unsigned int namespace_rpc_check(mach_port_t, mach_port_t);
extern unsigned int abi_rpc_check(mach_port_t);

struct right_message {
    mach_msg_header_t head;
    mach_msg_type_t type;
    mach_port_t right;
};

_Static_assert(sizeof(struct right_message) == 56, "LP64 inline right message");

static mach_msg_return_t send_header(mach_port_t port, mach_msg_id_t id,
    mach_msg_type_name_t disposition)
{
    mach_msg_header_t m = {0};
    m.msgh_bits = MACH_MSGH_BITS(disposition, 0);
    m.msgh_remote_port = port;
    m.msgh_id = id;
    return mach_msg(&m, MACH_SEND_MSG, sizeof(m), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
}

static _Noreturn void park(void)
{
    mach_port_t port = mach_reply_port();
    mach_msg_header_t m;
    for (;;) {
        (void)mach_msg(&m, MACH_RCV_MSG, 0, sizeof(m), port, 0, MACH_PORT_NULL);
    }
}

static _Noreturn void fail(mach_port_t report, unsigned step)
{
    if (MACH_PORT_VALID(report))
        (void)send_header(report, 6790 + step, MACH_MSG_TYPE_COPY_SEND);
    park();
}

static _Noreturn void child_main(void)
{
    mach_port_t task = mach_task_self(), bootstrap, reply = mach_reply_port();
    if (task_get_bootstrap_port(task, &bootstrap) || !MACH_PORT_VALID(bootstrap)) park();
    struct right_message msg = {0};
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX |
        MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    msg.head.msgh_remote_port = bootstrap;
    msg.head.msgh_local_port = reply;
    msg.head.msgh_id = 6710;
    msg.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_MAKE_SEND,
        .msgt_size = 64, .msgt_number = 1, .msgt_inline = 1 };
    msg.right = reply;
    if (mach_msg(&msg.head, MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT,
        sizeof(msg), sizeof(msg), reply, 5000, MACH_PORT_NULL)) park();
    mach_port_type_t type;
    if (msg.head.msgh_id != 6711 || !(msg.head.msgh_bits & MACH_MSGH_BITS_COMPLEX) ||
        msg.head.msgh_size != sizeof(msg) || msg.type.msgt_name != MACH_MSG_TYPE_PORT_SEND ||
        msg.right != reply || mach_port_type(task, reply, &type) ||
        !(type & MACH_PORT_TYPE_SEND)) park();
    if (send_header(bootstrap, 6712, MACH_MSG_TYPE_COPY_SEND)) park();
    park();
}

extern unsigned int loader_rpc_check(void);

static _Noreturn void server_main(mach_port_t receive, mach_port_t host_priv,
    mach_port_t report, mach_port_t device_master, mach_port_t server_task,
    mach_port_t pager_task, mach_port_t exception_task)
{
    mach_port_t task = mach_task_self(), bootstrap, child, thread;
    mach_port_type_t type;
    if (task_get_bootstrap_port(task, &bootstrap) || bootstrap != receive ||
        mach_port_type(task, receive, &type) || !(type & MACH_PORT_TYPE_RECEIVE)) fail(report, 1);
    if (host_priv == mach_host_self() || mach_port_type(task, host_priv, &type) ||
        !(type & MACH_PORT_TYPE_SEND)) fail(report, 2);
    /* Fork the image with the original VM COW policy. The child inherits
     * only the bootstrap special port, not the privileged host name. */
    if (task_create(task, TRUE, &child) || thread_create(child, &thread)) fail(report, 3);
    struct amd64_thread_state state = { .rip = (natural_t)_start,
        .rsp = BOOTSTRAP_STACK_TOP, .cs = 0x23, .ss = 0x1b, .rflags = 0x202, .rdi = 1 };
    if (thread_set_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT) || thread_resume(thread)) fail(report, 4);
    struct right_message msg = {0};
    if (mach_msg(&msg.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(msg), receive,
        5000, MACH_PORT_NULL)) fail(report, 5);
    if (msg.head.msgh_id != 6710 || msg.head.msgh_size != sizeof(msg) ||
        !(msg.head.msgh_bits & MACH_MSGH_BITS_COMPLEX) ||
        msg.type.msgt_name != MACH_MSG_TYPE_PORT_SEND ||
        mach_port_type(task, msg.right, &type) || !(type & MACH_PORT_TYPE_SEND) ||
        !MACH_PORT_VALID(msg.head.msgh_remote_port)) fail(report, 6);
    mach_port_t right = msg.right;
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    msg.head.msgh_local_port = MACH_PORT_NULL;
    msg.head.msgh_id = 6711;
    msg.type.msgt_name = MACH_MSG_TYPE_COPY_SEND;
    if (mach_msg(&msg.head, MACH_SEND_MSG, sizeof(msg), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL) ||
        mach_port_deallocate(task, right)) fail(report, 7);
    if (mach_msg(&msg.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(msg), receive,
        5000, MACH_PORT_NULL) || msg.head.msgh_id != 6712) fail(report, 8);
    if (task_terminate(child) || mach_port_deallocate(task, thread) ||
        mach_port_deallocate(task, child)) fail(report, 9);
    unsigned int abi_step = abi_rpc_check(receive);
    if (abi_step) fail(report, 600 + abi_step);
    unsigned int exception_step = exception_rpc_check(exception_task);
    if (exception_step) fail(report, 100 + exception_step);
    unsigned int pager_step = pager_rpc_check(receive);
    if (pager_step) fail(report, 200 + pager_step);
    unsigned int device_step = device_rpc_check(device_master);
    if (device_step) fail(report, 400 + device_step);
    boolean_t ata_present;
    unsigned int ata_step = ata_rpc_check(device_master, &ata_present);
    if (ata_step) fail(report, 450 + ata_step);
    struct service_startup dmm;
    unsigned int dmm_step = default_pager_launch(pager_task, host_priv, &dmm);
    if (dmm_step) fail(report, 300 + dmm_step);
    if (send_header(report, ata_present ? 6702 : 6701, MACH_MSG_TYPE_COPY_SEND)) park();
    if (service_startup_wait(&dmm, SERVICE_COMPLETE)) fail(report, 306);
    service_startup_release(&dmm);
    if (send_header(report, 6700, MACH_MSG_TYPE_COPY_SEND)) park();
    if (bootstrap_namespace_init(receive, host_priv, device_master)) fail(report, 500);
    unsigned int namespace_step = namespace_rpc_check(receive, server_task);
    if (namespace_step) fail(report, 500 + namespace_step);
    unsigned int loader_step = loader_rpc_check();
    if (loader_step) {
        fail(report, 700 + loader_step);
    }
    mach_port_t service_set;
    if (mach_port_allocate(task, MACH_PORT_RIGHT_PORT_SET, &service_set) ||
        mach_port_move_member(task, receive, service_set) ||
        mach_port_move_member(task, bootstrap_admin_port(), service_set) ||
        mach_port_move_member(task, bootstrap_notify_port(), service_set)) fail(report, 512);
    if (send_header(report, 6703, MACH_MSG_TYPE_COPY_SEND)) park();
    for (;;) {
        union { mach_msg_header_t head; natural_t words[32]; } message = {0};
        if (!mach_msg(&message.head, MACH_RCV_MSG, 0, sizeof(message), service_set,
            0, MACH_PORT_NULL)) (void)bootstrap_namespace_dispatch(&message.head);
    }
}

_Noreturn void bootstrap_main(unsigned long role, mach_port_t receive,
    mach_port_t host_priv, mach_port_t report, mach_port_t device_master, mach_port_t server_task,
    mach_port_t pager_task, mach_port_t exception_task)
{
    mig_init(0);
    if (role == 1) child_main();
    if (role == 2) pager_child_main();
    if (role == 3) privileged_child_main();
    server_main(receive, host_priv, report, device_master, server_task, pager_task, exception_task);
}
