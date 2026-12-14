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
#include <vm/vm_object.h>
#include <vm/vm_page.h>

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
extern kern_return_t vm_deallocate(vm_map_t, vm_offset_t, vm_size_t);
extern boolean_t vm_map_lookup_entry(vm_map_t, vm_offset_t, vm_map_entry_t *);
extern kern_return_t mach_port_type(ipc_space_t, mach_port_t, mach_port_type_t *);
extern kern_return_t mach_port_deallocate(ipc_space_t, mach_port_t);
extern kern_return_t mach_port_destroy(ipc_space_t, mach_port_t);
extern kern_return_t mach_port_set_qlimit(ipc_space_t, mach_port_t, mach_port_msgcount_t);
extern kern_return_t mach_port_get_refs(ipc_space_t, mach_port_t, mach_port_right_t, mach_port_urefs_t *);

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

static void receive_typed_right(mach_port_t name, struct right_message *message,
    mach_msg_type_name_t expected)
{
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_RCV_MSG | MACH_RCV_TIMEOUT, .r10 = sizeof(*message), .r8 = name };
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS, "bootstrap IPC receive");
    require(!copyin(buffer, (vm_offset_t)message, sizeof(*message)), "bootstrap IPC copyin");
    require((message->head.msgh_bits & MACH_MSGH_BITS_COMPLEX) &&
        message->head.msgh_size == sizeof(*message) &&
        message->type.msgt_name == expected,
        "bootstrap IPC complex receive");
}

/* OOL messages carry a VM address, not an inline data payload. */
struct ool_message {
    mach_msg_header_t head;
    mach_msg_type_long_t type;
    vm_offset_t address;
};
struct ool_short_message {
    mach_msg_header_t head;
    mach_msg_type_t type;
    vm_offset_t address;
};

static void receive_right(mach_port_t name, struct right_message *message)
{
    receive_typed_right(name, message, MACH_MSG_TYPE_PORT_SEND);
}

static unsigned long ool_pattern = 0x789abcde12345678UL;

static unsigned long send_ool_buffer(void *message, vm_size_t size)
{
    require(!copyout((vm_offset_t)message, buffer, size), "OOL copyout header");
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_SEND_MSG, .rdx = size };
    return amd64_mach_trap_call(&f);
}

/* Destroy an unreceived message and confirm its moved VM page is freed. */
static void discard_queued_ool(void)
{
    vm_map_t map = current_task()->map;
    vm_offset_t source = buffer + 10 * PAGE_SIZE;
    mach_port_t receive;
    ipc_port_t port;
    vm_map_entry_t entry;
    vm_page_t page;
    require(vm_allocate(map, &source, PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        !copyout((vm_offset_t)&ool_pattern, source, sizeof(ool_pattern)), "OOL discard source");
    vm_map_lock_read(map);
    require(vm_map_lookup_entry(map, source, &entry) && entry->object.vm_object,
        "OOL discard map object");
    vm_object_t object = entry->object.vm_object;
    vm_object_lock(object);
    page = vm_page_lookup(object, entry->offset + source - entry->vme_start);
    require(page && !page->free, "OOL discard resident page");
    vm_object_unlock(object);
    vm_map_unlock_read(map);
    require(ipc_port_alloc(current_task()->itk_space, &receive, &port) == KERN_SUCCESS,
        "OOL discard port");
    struct ool_short_message m = {0};
    m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    m.head.msgh_remote_port = receive;
    m.head.msgh_id = 7107;
    m.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_INTEGER_32,
        .msgt_size = 32, .msgt_number = PAGE_SIZE / 4, .msgt_deallocate = 1 };
    m.address = source;
    require(send_ool_buffer(&m, sizeof(m)) == MACH_MSG_SUCCESS && !page->free,
        "OOL queued copy owns page");
    require(mach_port_destroy(current_task()->itk_space, receive) == KERN_SUCCESS && page->free,
        "OOL queued copy discard frees page");
}

static void client_ool(void)
{
    vm_offset_t source = buffer + 2 * PAGE_SIZE;
    vm_offset_t moved = buffer + 5 * PAGE_SIZE;
    unsigned long changed = ~ool_pattern;
    unsigned long value = 0;
    require(vm_allocate(current_task()->map, &source, 2 * PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        vm_allocate(current_task()->map, &moved, PAGE_SIZE, FALSE) == KERN_SUCCESS,
        "OOL source allocation");
    require(!copyout((vm_offset_t)&ool_pattern, source, sizeof(ool_pattern)) &&
        !copyout((vm_offset_t)&ool_pattern, source + 2 * PAGE_SIZE - sizeof(ool_pattern), sizeof(ool_pattern)),
        "OOL source seed");
    struct ool_message m = {0};
    m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    m.head.msgh_remote_port = service_send;
    m.head.msgh_id = 7100;
    m.type.msgtl_header.msgt_longform = 1;
    m.type.msgtl_name = MACH_MSG_TYPE_BYTE;
    m.type.msgtl_size = 8;
    m.type.msgtl_number = 2 * PAGE_SIZE;
    m.address = source + 1;
    m.type.msgtl_header.msgt_deallocate = 1;
    require(send_ool_buffer(&m, sizeof(m)) == MACH_SEND_INVALID_DATA, "OOL unaligned move rejected");
    m.type.msgtl_header.msgt_deallocate = 0;
    m.address = source;
    m.type.msgtl_number = ~0UL;
    require(send_ool_buffer(&m, sizeof(m)) == MACH_SEND_INVALID_DATA, "OOL oversized rejected");
    m.type.msgtl_number = 2 * PAGE_SIZE;
    m.address = buffer + 8 * PAGE_SIZE;
    require(send_ool_buffer(&m, sizeof(m)) == MACH_SEND_INVALID_MEMORY, "OOL unmapped rejected");
    m.address = source;
    require(send_ool_buffer(&m, sizeof(m)) == MACH_MSG_SUCCESS, "OOL copy send");
    require(!copyout((vm_offset_t)&changed, source, sizeof(changed)) &&
        !copyin(source, (vm_offset_t)&value, sizeof(value)) && value == changed,
        "OOL sender COW");
    struct ool_short_message move = {0};
    move.head = m.head;
    move.head.msgh_id = 7101;
    move.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_INTEGER_32,
        .msgt_size = 32, .msgt_number = PAGE_SIZE / 4, .msgt_deallocate = 1 };
    move.address = moved;
    /* The source is deliberately untouched: exercise the null VM object case. */
    require(send_ool_buffer(&move, sizeof(move)) == MACH_MSG_SUCCESS, "OOL move send");
    require(copyin(moved, (vm_offset_t)&value, sizeof(value)), "OOL move removed source");
    /* Partial byte range straddles two pages; surrounding sentinels must
     * not be visible in the receiving task. */
    unsigned char sample[] = {0xa5, 0x11, 0x22, 0x33, 0x44, 0x5a};
    require(!copyout((vm_offset_t)sample, source + PAGE_SIZE - 3, sizeof(sample)),
        "OOL partial source seed");
    m.head.msgh_id = 7110;
    m.type.msgtl_number = 4;
    m.address = source + PAGE_SIZE - 2;
    require(send_ool_buffer(&m, sizeof(m)) == MACH_MSG_SUCCESS, "OOL partial send");
    /* A failed second right must release the first translated right. */
    struct ool_short_message ports = {0};
    ports.head = m.head;
    ports.head.msgh_id = 7111;
    ports.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_COPY_SEND,
        .msgt_size = 64, .msgt_number = 2 };
    ports.address = source;
    mach_port_t names[2] = {service_send, 0x7fffff01UL};
    mach_port_urefs_t before, after;
    ipc_port_t object;
    require(ipc_port_translate_send(current_task()->itk_space, service_send, &object) == KERN_SUCCESS,
        "OOL port kernel refs before");
    mach_port_rights_t srights = object->ip_srights;
    ip_unlock(object);
    require(mach_port_get_refs(current_task()->itk_space, service_send,
        MACH_PORT_RIGHT_SEND, &before) == KERN_SUCCESS, "OOL port refs before");
    require(!copyout((vm_offset_t)names, source, sizeof(names)) &&
        send_ool_buffer(&ports, sizeof(ports)) == MACH_SEND_INVALID_RIGHT,
        "OOL invalid second right");
    require(mach_port_get_refs(current_task()->itk_space, service_send,
        MACH_PORT_RIGHT_SEND, &after) == KERN_SUCCESS && before == after,
        "OOL failed send retains original urefs");
    require(ipc_port_translate_send(current_task()->itk_space, service_send, &object) == KERN_SUCCESS,
        "OOL port kernel refs after");
    require(object->ip_srights == srights, "OOL failed send releases kernel send right");
    ip_unlock(object);
    names[1] = service_send;
    require(!copyout((vm_offset_t)names, source, sizeof(names)) &&
        send_ool_buffer(&ports, sizeof(ports)) == MACH_MSG_SUCCESS,
        "OOL port array send");
    require(vm_deallocate(current_task()->map, source, 2 * PAGE_SIZE) == KERN_SUCCESS,
        "OOL source cleanup");
    discard_queued_ool();
}

static void server_ool(void)
{
    struct ool_message m;
    unsigned long first = 0, last = 0;
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_RCV_MSG | MACH_RCV_TIMEOUT, .r10 = sizeof(m), .r8 = service_receive };
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&m, sizeof(m)) && m.head.msgh_id == 7100 &&
        m.type.msgtl_header.msgt_deallocate && m.type.msgtl_number == 2 * PAGE_SIZE,
        "OOL copy receive");
    require(!copyin(m.address, (vm_offset_t)&first, sizeof(first)) &&
        !copyin(m.address + 2 * PAGE_SIZE - sizeof(last), (vm_offset_t)&last, sizeof(last)) &&
        first == ool_pattern && last == ool_pattern, "OOL snapshot / cross-page data");
    require(vm_deallocate(current_task()->map, m.address, 2 * PAGE_SIZE) == KERN_SUCCESS,
        "OOL receiver cleanup");
    struct ool_short_message move;
    f.r10 = sizeof(move);
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&move, sizeof(move)) && move.head.msgh_id == 7101 &&
        move.type.msgt_deallocate && move.type.msgt_number == PAGE_SIZE / 4,
        "OOL move receive");
    first = ~0UL;
    require(!copyin(move.address, (vm_offset_t)&first, sizeof(first)) && !first,
        "OOL demand zero moved page");
    require(vm_deallocate(current_task()->map, move.address, PAGE_SIZE) == KERN_SUCCESS,
        "OOL move receiver cleanup");
    f.r10 = sizeof(m);
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&m, sizeof(m)) && m.head.msgh_id == 7110 &&
        m.type.msgtl_number == 4 && (m.address & (PAGE_SIZE - 1)) == PAGE_SIZE - 2,
        "OOL partial receive");
    unsigned char sample[6];
    require(!copyin(m.address - 1, (vm_offset_t)sample, sizeof(sample)) &&
        sample[0] == 0 && sample[1] == 0x11 && sample[2] == 0x22 &&
        sample[3] == 0x33 && sample[4] == 0x44 && sample[5] == 0,
        "OOL partial boundary zeroing");
    require(vm_deallocate(current_task()->map, m.address, 4) == KERN_SUCCESS,
        "OOL partial receiver cleanup");
    f.r10 = sizeof(move);
    require(amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&move, sizeof(move)) && move.head.msgh_id == 7111 &&
        move.type.msgt_name == MACH_MSG_TYPE_PORT_SEND && move.type.msgt_number == 2 &&
        move.type.msgt_deallocate, "OOL port array receive");
    mach_port_t names[2];
    require(!copyin(move.address, (vm_offset_t)names, sizeof(names)) &&
        names[0] == service_receive && names[1] == service_receive,
        "OOL port array translated names");
    require(mach_port_deallocate(current_task()->itk_space, names[0]) == KERN_SUCCESS &&
        mach_port_deallocate(current_task()->itk_space, names[1]) == KERN_SUCCESS &&
        vm_deallocate(current_task()->map, move.address, sizeof(names)) == KERN_SUCCESS,
        "OOL port array receiver cleanup");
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
    client_ool();
    mach_port_t moving;
    ipc_port_t moving_port;
    mach_port_type_t moved_type;
    require(ipc_port_alloc(client_task->itk_space, &moving, &moving_port) == KERN_SUCCESS,
        "receive transfer allocation");
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    msg.head.msgh_local_port = MACH_PORT_NULL;
    msg.head.msgh_id = 7102;
    msg.type.msgt_name = MACH_MSG_TYPE_MOVE_RECEIVE;
    msg.right = moving;
    send_right(&msg);
    require(mach_port_type(client_task->itk_space, moving, &moved_type) == KERN_INVALID_NAME,
        "receive right removed from sender");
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
    receive_typed_right(client_reply, &msg, MACH_MSG_TYPE_PORT_RECEIVE);
    require(msg.head.msgh_id == 7103 &&
        mach_port_type(client_task->itk_space, msg.right, &type) == KERN_SUCCESS &&
        type == MACH_PORT_TYPE_RECEIVE, "receive right returned to client");
    require(mach_port_destroy(client_task->itk_space, msg.right) == KERN_SUCCESS,
        "returned receive right destroy");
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
    server_ool();
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    msg.head.msgh_local_port = MACH_PORT_NULL;
    msg.head.msgh_id = 6711;
    msg.type.msgt_name = MACH_MSG_TYPE_COPY_SEND;
    send_right(&msg);
    receive_typed_right(service_receive, &msg, MACH_MSG_TYPE_PORT_RECEIVE);
    require(msg.head.msgh_id == 7102 &&
        mach_port_type(server_task->itk_space, msg.right, &type) == KERN_SUCCESS &&
        type == MACH_PORT_TYPE_RECEIVE, "receive right translated into server");
    msg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    msg.head.msgh_remote_port = translated;
    msg.head.msgh_local_port = MACH_PORT_NULL;
    msg.head.msgh_id = 7103;
    msg.type.msgt_name = MACH_MSG_TYPE_MOVE_RECEIVE;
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
    /* The sender deliberately queues all test cases before the receiver starts. */
    require(mach_port_set_qlimit(server_task->itk_space, service_receive, 8) == KERN_SUCCESS,
        "bootstrap test queue capacity");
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
    amd64_console_puts("Mach IPC: cross-task move receive / return / destroy PASS (CPL0)\r\n");
    amd64_console_puts("Mach IPC OOL: cross-task copy / COW snapshot / move / demand zero / queued discard / cleanup PASS (CPL0)\r\n");
    amd64_console_puts("Mach IPC OOL: partial boundary zeroing / send-right array / failed second right PASS (CPL0)\r\n");
#endif
}
