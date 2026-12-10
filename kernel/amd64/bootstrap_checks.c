/* Cross-task bootstrap IPC regression. Keep diagnostics separate from
 * the persistent service startup. */
#include <machine/bootstrap_service.h>
#include <machine/console.h>
#include <machine/user.h>
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_space.h>
#include <mach/task_special_ports.h>
#include <mach/vm_param.h>
#include <vm/vm_map.h>

extern _Noreturn void amd64_vm_boot_fail(const char *);
#ifdef AMD64_IPC_BOOT_PORT_MIG
static void require(int ok, const char *message)
{
    if (!ok) amd64_vm_boot_fail(message);
}
#endif

#ifdef AMD64_IPC_BOOT_PORT_MIG
/* Exercise actual inline rights across two independent IPC namespaces.
 * Workers execute at CPL0 in both builds; the copied buffers are user VAs,
 * and the original mach_msg trap/body walker is used. Explicit events avoid
 * pretending that the Linux model can execute a hardware user continuation. */
struct right_message {
    mach_msg_header_t head;
    mach_msg_type_t type;
    mach_port_t right;
};
static task_t server_task, client_task;
static mach_port_t service_receive, service_send, client_reply;
static int sent, answered, done;
static const vm_offset_t buffer = VM_MIN_ADDRESS;
extern kern_return_t vm_allocate(vm_map_t, vm_offset_t *, vm_size_t, boolean_t);
extern kern_return_t mach_port_type(ipc_space_t, mach_port_t, mach_port_type_t *);
extern kern_return_t mach_port_deallocate(ipc_space_t, mach_port_t);

static void prepare_buffer(void)
{
    vm_offset_t addr = buffer;
    require(vm_allocate(current_task()->map, &addr, PAGE_SIZE, FALSE) == KERN_SUCCESS,
        "bootstrap IPC buffer");
}

static void send_right(struct right_message *message)
{
    require(!copyout((vm_offset_t)message, buffer, sizeof(*message)), "bootstrap IPC copyout");
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_SEND_MSG, .rdx = sizeof(*message) };
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS, "bootstrap IPC send");
}

static void receive_right(mach_port_t name, struct right_message *message)
{
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_RCV_MSG | MACH_RCV_TIMEOUT, .r10 = sizeof(*message), .r8 = name };
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS, "bootstrap IPC receive");
    require(!copyin(buffer, (vm_offset_t)message, sizeof(*message)), "bootstrap IPC copyin");
    require((message->head.msgh_bits & MACH_MSGH_BITS_COMPLEX) &&
        message->head.msgh_size == sizeof(*message) &&
        message->type.msgt_name == MACH_MSG_TYPE_PORT_SEND,
        "bootstrap IPC complex receive");
}

static _Noreturn void stop_worker(void)
{
    require(thread_terminate(current_thread()) == KERN_SUCCESS, "bootstrap worker termination");
    thread_halt_self();
    amd64_vm_boot_fail("bootstrap worker returned");
}

static void client_worker(void)
{
    prepare_buffer();
    struct right_message msg = {0};
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX |
        MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    msg.head.msgh_remote_port = service_send;
    msg.head.msgh_local_port = client_reply;
    msg.head.msgh_id = 6710;
    msg.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_MAKE_SEND,
        .msgt_size = 64, .msgt_number = 1, .msgt_inline = 1 };
    msg.right = client_reply;
    send_right(&msg);
    sent = 1;
    thread_wakeup((event_t)&sent);
    while (!answered) {
        assert_wait((event_t)&answered, FALSE);
        thread_block(0);
    }
    receive_right(client_reply, &msg);
    mach_port_type_t type;
    require(msg.head.msgh_id == 6711 && msg.right == client_reply &&
        mach_port_type(client_task->itk_space, client_reply, &type) == KERN_SUCCESS &&
        (type & MACH_PORT_TYPE_SEND) && (type & MACH_PORT_TYPE_RECEIVE),
        "bootstrap IPC returned right merges with receive");
    done = 1;
    thread_wakeup((event_t)&done);
    stop_worker();
}

static void server_worker(void)
{
    prepare_buffer();
    struct right_message msg;
    receive_right(service_receive, &msg);
    mach_port_type_t type;
    require(msg.head.msgh_id == 6710 && MACH_PORT_VALID(msg.head.msgh_remote_port) &&
        MACH_MSGH_BITS_REMOTE(msg.head.msgh_bits) == MACH_MSG_TYPE_PORT_SEND_ONCE &&
        mach_port_type(server_task->itk_space, msg.right, &type) == KERN_SUCCESS &&
        (type & MACH_PORT_TYPE_SEND), "bootstrap IPC translated right");
    mach_port_t translated = msg.right;
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    msg.head.msgh_local_port = MACH_PORT_NULL;
    msg.head.msgh_id = 6711;
    msg.type.msgt_name = MACH_MSG_TYPE_COPY_SEND;
    send_right(&msg);
    require(mach_port_deallocate(server_task->itk_space, translated) == KERN_SUCCESS,
        "bootstrap IPC right cleanup");
    answered = 1;
    thread_wakeup((event_t)&answered);
    stop_worker();
}
#endif

void amd64_bootstrap_ipc_checks(void)
{
#ifdef AMD64_IPC_BOOT_PORT_MIG
    mach_port_t host_priv;
    ipc_port_t inherited = IP_NULL, reply = IP_NULL;
    require(task_create(TASK_NULL, FALSE, &server_task) == KERN_SUCCESS,
        "bootstrap test server task");
    require(amd64_bootstrap_ports(server_task, &service_receive, &host_priv) == KERN_SUCCESS,
        "bootstrap test server ports");
    require(task_create(server_task, FALSE, &client_task) == KERN_SUCCESS &&
        task_get_special_port(client_task, TASK_BOOTSTRAP_PORT, &inherited) == KERN_SUCCESS &&
        IP_VALID(inherited), "bootstrap test inherited port");
    service_send = ipc_port_copyout_send(inherited, client_task->itk_space);
    require(MACH_PORT_VALID(service_send) &&
        ipc_port_alloc(client_task->itk_space, &client_reply, &reply) == KERN_SUCCESS,
        "bootstrap test client rights");
    kernel_thread(client_task, client_worker, 0);
    while (!sent) { assert_wait((event_t)&sent, FALSE); thread_block(0); }
    kernel_thread(server_task, server_worker, 0);
    while (!done) { assert_wait((event_t)&done, FALSE); thread_block(0); }
    for (unsigned i = 0; i < 64 && (server_task->thread_count || client_task->thread_count); ++i)
        thread_block(0);
    require(!server_task->thread_count && !client_task->thread_count, "bootstrap IPC worker reaping");
    require(task_terminate(client_task) == KERN_SUCCESS, "bootstrap IPC child cleanup");
    task_deallocate(client_task);
    require(task_terminate(server_task) == KERN_SUCCESS, "bootstrap IPC server cleanup");
    task_deallocate(server_task);
    amd64_console_puts("Mach bootstrap: cross-task inline send right / send-once RPC / cleanup PASS (CPL0)\r\n");
#endif
}
