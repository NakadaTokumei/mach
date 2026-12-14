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
#include <mach/memory_object.h>
#include <mach/mig_errors.h>
#include <mach/vm_param.h>
#include <vm/vm_map.h>
#include <vm/vm_object.h>
#include <vm/vm_page.h>
#include <vm/vm_pageout.h>
#include <vm/vm_fault.h>
#include <vm/memory_object.h>
#include <kern/host.h>
#include <machine/physmem.h>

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

/* A real original VM fault in a different task, serviced by a kernel
 * worker through the userspace message ABI. This also runs in the Linux
 * mapping model; run-bootstrap exercises actual CPL3 and generated stubs. */
#define PAGER_VA (VM_MIN_ADDRESS + 2 * PAGE_SIZE)
static mach_port_t pager_receive, pager_child_name;
static int pager_mapped, pager_client_done, pager_server_done, pager_error_case;
static int pager_dirty, pager_flushed;
static unsigned long pager_changed = 0x87654321fedcba90UL;

static mach_msg_type_t pager_type(unsigned name, unsigned bits)
{
    return (mach_msg_type_t){ .msgt_name = name, .msgt_size = bits,
        .msgt_number = 1, .msgt_inline = 1 };
}

static void pager_receive_message(void *message, vm_size_t length, mach_msg_id_t id)
{
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_RCV_MSG | MACH_RCV_TIMEOUT, .r10 = length, .r8 = pager_receive };
    unsigned long result;
    /* CPL0 fixture cannot use a continuation which returns to CPL3. */
    while ((result = amd64_mach_trap_call(&f)) == MACH_RCV_TIMED_OUT)
        thread_block(0);
    require(result == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)message, length) &&
        ((mach_msg_header_t *)message)->msgh_id == id &&
        ((mach_msg_header_t *)message)->msgh_size == length, "pager callback message");
}

static void pager_client_worker(void)
{
    unsigned long data[2];
    if (pager_error_case == 1) {
        require(amd64_user_fault_resolve(PAGER_VA, VM_PROT_READ) == KERN_MEMORY_ERROR,
            "pager data error wakes fault with KERN_MEMORY_ERROR");
    } else {
        require(!copyin(PAGER_VA, (vm_offset_t)&data[0], sizeof(data[0])) &&
            !copyin(PAGER_VA + PAGE_SIZE - sizeof(data[1]), (vm_offset_t)&data[1], sizeof(data[1])) &&
            data[0] == ool_pattern && data[1] == ~ool_pattern, "pager fault supplied data");
    }
    if (pager_error_case == 2) {
        require(!copyout((vm_offset_t)&pager_changed, PAGER_VA, sizeof(pager_changed)),
            "pager write mapping");
#ifdef AMD64_VM_NATIVE_TEST
        /* Linux does not update our emulated PTE dirty bits. Record the
         * successful write in the resident descriptor for this fixture. */
        vm_map_entry_t entry;
        require(vm_map_lookup_entry(current_map(), PAGER_VA, &entry), "pager dirty entry");
        vm_object_t object = entry->object.vm_object;
        vm_object_lock(object);
        vm_page_lookup(object, entry->offset)->dirty = TRUE;
        vm_object_unlock(object);
#endif
        pager_dirty = 1;
        thread_wakeup((event_t)&pager_dirty);
        while (!pager_flushed) { assert_wait((event_t)&pager_flushed, FALSE); thread_block(0); }
        require(!copyin(PAGER_VA, (vm_offset_t)&data[0], sizeof(data[0])) &&
            data[0] == pager_changed &&
            !copyin(PAGER_VA + PAGE_SIZE, (vm_offset_t)&data[1], sizeof(data[1])) &&
            data[1] == pager_changed, "pager refault / private shadow");
        require(!copyout((vm_offset_t)&ool_pattern, PAGER_VA + PAGE_SIZE, sizeof(ool_pattern)) &&
            !copyin(PAGER_VA, (vm_offset_t)&data[0], sizeof(data[0])) &&
            !copyin(PAGER_VA + PAGE_SIZE, (vm_offset_t)&data[1], sizeof(data[1])) &&
            data[0] == pager_changed && data[1] == ool_pattern, "pager private COW isolation");
    }
    pager_client_done = 1;
    thread_wakeup((event_t)&pager_client_done);
    stop_worker();
}

static void pager_server_worker(void)
{
    prepare_buffer();
    ipc_space_t space = current_task()->itk_space;
    /* Call the config-selected original MIG vm_map stub, not a private
     * mapping helper. Check its kernel error reply before the valid map. */
    struct {
        mach_msg_header_t head;
        mach_msg_type_t address_type; vm_offset_t address;
        mach_msg_type_t size_type; vm_size_t size;
        mach_msg_type_t mask_type; vm_offset_t mask;
        mach_msg_type_t anywhere_type; boolean_t anywhere;
        mach_msg_type_t object_type; mach_port_t object;
        mach_msg_type_t offset_type; vm_offset_t offset;
        mach_msg_type_t copy_type; boolean_t copy;
        mach_msg_type_t prot_type; vm_prot_t prot;
        mach_msg_type_t max_type; vm_prot_t max;
        mach_msg_type_t inherit_type; vm_inherit_t inherit;
    } map = {0};
    struct { mig_reply_header_t reply; mach_msg_type_t address_type; vm_offset_t address; } mapped;
    _Static_assert(sizeof(map) == 160 && sizeof(mapped) == 64, "vm_map wire ABI");
    mach_port_t reply_name;
    ipc_port_t reply_port;
    require(ipc_port_alloc(space, &reply_name, &reply_port) == KERN_SUCCESS, "pager map reply port");
    map.head.msgh_bits = MACH_MSGH_BITS_COMPLEX |
        MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    map.head.msgh_remote_port = pager_child_name;
    map.head.msgh_local_port = reply_name;
    map.head.msgh_id = 2089;
    map.address_type = map.size_type = map.mask_type = map.offset_type =
        pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
    map.address = PAGER_VA;
    map.size = PAGE_SIZE;
    map.anywhere_type = map.copy_type = pager_type(MACH_MSG_TYPE_BOOLEAN, 32);
    map.object_type = pager_type(MACH_MSG_TYPE_COPY_SEND, 64);
    map.object = pager_receive;
    map.prot_type = map.max_type = map.inherit_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
    map.prot = VM_PROT_READ;
    map.max = VM_PROT_READ;
    map.offset = 1;
    map.inherit = VM_INHERIT_NONE;
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT,
        .rdx = sizeof(map), .r10 = sizeof(mapped), .r8 = reply_name };
    require(!copyout((vm_offset_t)&map, buffer, sizeof(map)) &&
        amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&mapped, sizeof(mig_reply_header_t)) &&
        mapped.reply.Head.msgh_id == 2189 && mapped.reply.RetCode == KERN_INVALID_ARGUMENT,
        "pager unaligned offset rejection");
    map.offset = 0;
    if (pager_error_case == 2) map.prot = map.max = VM_PROT_READ | VM_PROT_WRITE;
    require(!copyout((vm_offset_t)&map, buffer, sizeof(map)) &&
        amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&mapped, sizeof(mapped)) &&
        mapped.reply.Head.msgh_id == 2189 && mapped.reply.RetCode == KERN_SUCCESS &&
        mapped.address == PAGER_VA,
        "original MIG external vm_map");
    pager_mapped = 1;
    thread_wakeup((event_t)&pager_mapped);
    struct {
        mach_msg_header_t head;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t name_type; mach_port_t name;
        mach_msg_type_t size_type; vm_size_t page_size;
    } init;
    _Static_assert(sizeof(init) == 88, "memory_object_init wire ABI");
    pager_receive_message(&init, sizeof(init), 2200);
    require(init.control_type.msgt_name == MACH_MSG_TYPE_PORT_SEND &&
        init.name_type.msgt_name == MACH_MSG_TYPE_PORT_SEND &&
        init.page_size == PAGE_SIZE, "pager init rights/page size");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t cache_type; boolean_t cache;
        mach_msg_type_t strategy_type; int strategy;
    } ready = {0};
    _Static_assert(sizeof(ready) == 56, "memory_object_ready wire ABI");
    ready.head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    ready.head.msgh_remote_port = init.control;
    ready.head.msgh_id = 2094;
    ready.cache_type = pager_type(MACH_MSG_TYPE_BOOLEAN, 32);
    ready.strategy_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
    ready.strategy = pager_error_case == 2 ? MEMORY_OBJECT_COPY_DELAY : MEMORY_OBJECT_COPY_NONE;
    require(send_ool_buffer(&ready, sizeof(ready)) == MACH_MSG_SUCCESS, "pager ready RPC");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t offset_type; vm_offset_t offset;
        mach_msg_type_t length_type; vm_size_t length;
        mach_msg_type_t access_type; vm_prot_t access;
    } request;
    _Static_assert(sizeof(request) == 96, "memory_object_data_request wire ABI");
    pager_receive_message(&request, sizeof(request), 2203);
    require(request.control == init.control && request.offset == 0 &&
        request.length == PAGE_SIZE && (request.access & VM_PROT_READ), "pager data request");
    if (pager_error_case == 1) {
        struct {
            mach_msg_header_t head;
            mach_msg_type_t offset_type; vm_offset_t offset;
            mach_msg_type_t size_type; vm_size_t size;
            mach_msg_type_t error_type; kern_return_t error;
        } error = {0};
        _Static_assert(sizeof(error) == 80, "memory_object_data_error wire ABI");
        error.head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        error.head.msgh_remote_port = init.control;
        error.head.msgh_id = 2090;
        error.offset_type = error.size_type = pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
        error.size = PAGE_SIZE;
        error.error_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
        error.error = KERN_MEMORY_ERROR;
        require(send_ool_buffer(&error, sizeof(error)) == MACH_MSG_SUCCESS &&
            mach_port_deallocate(space, request.control) == KERN_SUCCESS, "pager data error RPC");
    } else {
        vm_offset_t source = buffer + PAGE_SIZE;
        unsigned long inverse = ~ool_pattern;
        require(vm_allocate(current_map(), &source, PAGE_SIZE, FALSE) == KERN_SUCCESS &&
            !copyout((vm_offset_t)&ool_pattern, source, sizeof(ool_pattern)) &&
            !copyout((vm_offset_t)&inverse, source + PAGE_SIZE - sizeof(inverse), sizeof(inverse)),
            "pager supply source");
        struct {
            mach_msg_header_t head;
            mach_msg_type_t offset_type; vm_offset_t offset;
            mach_msg_type_long_t data_type; vm_offset_t data;
            mach_msg_type_t lock_type; vm_prot_t lock;
            mach_msg_type_t precious_type; boolean_t precious;
            mach_msg_type_t reply_type; mach_port_t reply;
        } supply = {0};
        _Static_assert(sizeof(supply) == 112, "memory_object_data_supply wire ABI");
        supply.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        supply.head.msgh_remote_port = init.control;
        supply.head.msgh_id = 2093;
        supply.offset_type = pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
        supply.data_type.msgtl_header.msgt_longform = TRUE;
        supply.data_type.msgtl_name = MACH_MSG_TYPE_BYTE;
        supply.data_type.msgtl_size = 8;
        supply.data_type.msgtl_number = PAGE_SIZE - 1;
        supply.data = source;
        supply.lock_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
        supply.precious_type = pager_type(MACH_MSG_TYPE_BOOLEAN, 32);
        supply.reply_type = pager_type(MACH_MSG_TYPE_MAKE_SEND_ONCE, 64);
        require(send_ool_buffer(&supply, sizeof(supply)) == MACH_SEND_INVALID_TYPE,
            "pager partial supply rejection");
        supply.data_type.msgtl_number = PAGE_SIZE;
        supply.data_type.msgtl_header.msgt_deallocate = TRUE;
        require(send_ool_buffer(&supply, sizeof(supply)) == MACH_MSG_SUCCESS &&
            mach_port_deallocate(space, request.control) == KERN_SUCCESS, "pager OOL supply RPC");
    }
    if (pager_error_case == 2) {
        while (!pager_dirty) { assert_wait((event_t)&pager_dirty, FALSE); thread_block(0); }
        struct {
            mach_msg_header_t head;
            mach_msg_type_t offset_type; vm_offset_t offset;
            mach_msg_type_t size_type; vm_size_t size;
            mach_msg_type_t return_type; memory_object_return_t should_return;
            mach_msg_type_t flush_type; boolean_t flush;
            mach_msg_type_t lock_type; vm_prot_t lock;
            mach_msg_type_t reply_type; mach_port_t reply;
        } lock = {0};
        _Static_assert(sizeof(lock) == 112, "memory_object_lock_request ABI");
        lock.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        lock.head.msgh_remote_port = init.control;
        lock.head.msgh_id = 2044;
        lock.offset_type = lock.size_type = pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
        lock.size = PAGE_SIZE;
        lock.return_type = lock.lock_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
        lock.should_return = MEMORY_OBJECT_RETURN_DIRTY;
        lock.flush_type = pager_type(MACH_MSG_TYPE_BOOLEAN, 32); lock.flush = TRUE;
        lock.reply_type = pager_type(MACH_MSG_TYPE_MAKE_SEND_ONCE, 64); lock.reply = pager_receive;
        require(send_ool_buffer(&lock, sizeof(lock)) == MACH_MSG_SUCCESS, "pager lock request");
        struct {
            mach_msg_header_t head;
            mach_msg_type_t control_type; mach_port_t control;
            mach_msg_type_t offset_type; vm_offset_t offset;
            mach_msg_type_long_t data_type; vm_offset_t data;
            mach_msg_type_t dirty_type; boolean_t dirty;
            mach_msg_type_t copy_type; boolean_t kernel_copy;
        } returned;
        _Static_assert(sizeof(returned) == 112, "memory_object_data_return ABI");
        pager_receive_message(&returned, sizeof(returned), 2208);
        unsigned long changed, inverse;
        require(returned.control == init.control && returned.dirty && !returned.kernel_copy &&
            returned.offset == 0 && returned.data_type.msgtl_number == PAGE_SIZE &&
            !copyin(returned.data, (vm_offset_t)&changed, sizeof(changed)) &&
            !copyin(returned.data + PAGE_SIZE - sizeof(inverse), (vm_offset_t)&inverse, sizeof(inverse)) &&
            changed == pager_changed && inverse == ~ool_pattern &&
            mach_port_deallocate(space, returned.control) == KERN_SUCCESS, "pager dirty return");
        struct {
            mach_msg_header_t head;
            mach_msg_type_t control_type; mach_port_t control;
            mach_msg_type_t offset_type; vm_offset_t offset;
            mach_msg_type_t size_type; vm_size_t size;
        } completed;
        pager_receive_message(&completed, sizeof(completed), 2206);
        require(completed.control == init.control && completed.offset == 0 && completed.size == PAGE_SIZE &&
            mach_port_deallocate(space, completed.control) == KERN_SUCCESS, "pager lock completed");
        map.address = PAGER_VA + PAGE_SIZE; map.copy = TRUE;
        require(!copyout((vm_offset_t)&map, buffer, sizeof(map)) &&
            amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
            !copyin(buffer, (vm_offset_t)&mapped, sizeof(mapped)) &&
            mapped.reply.RetCode == KERN_SUCCESS && mapped.address == map.address,
            "pager private copy mapping");
        pager_flushed = 1;
        thread_wakeup((event_t)&pager_flushed);
        pager_receive_message(&request, sizeof(request), 2203);
        require(request.control == init.control && request.offset == 0 && request.length == PAGE_SIZE,
            "pager refault request");
        struct {
            mach_msg_header_t head;
            mach_msg_type_t offset_type; vm_offset_t offset;
            mach_msg_type_long_t data_type; vm_offset_t data;
            mach_msg_type_t lock_type; vm_prot_t lock;
            mach_msg_type_t precious_type; boolean_t precious;
            mach_msg_type_t reply_type; mach_port_t reply;
        } supply = {0};
        supply.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        supply.head.msgh_remote_port = init.control; supply.head.msgh_id = 2093;
        supply.offset_type = pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
        supply.data_type.msgtl_header.msgt_longform = TRUE;
        supply.data_type.msgtl_header.msgt_deallocate = TRUE;
        supply.data_type.msgtl_name = MACH_MSG_TYPE_BYTE; supply.data_type.msgtl_size = 8;
        supply.data_type.msgtl_number = PAGE_SIZE; supply.data = returned.data;
        supply.lock_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
        supply.precious_type = pager_type(MACH_MSG_TYPE_BOOLEAN, 32);
        supply.reply_type = pager_type(MACH_MSG_TYPE_MAKE_SEND_ONCE, 64);
        require(send_ool_buffer(&supply, sizeof(supply)) == MACH_MSG_SUCCESS &&
            mach_port_deallocate(space, request.control) == KERN_SUCCESS, "pager refault supply");
    }
    require(mach_port_destroy(space, reply_name) == KERN_SUCCESS &&
        mach_port_deallocate(space, pager_child_name) == KERN_SUCCESS, "pager map rights cleanup");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t name_type; mach_port_t name;
    } terminate;
    _Static_assert(sizeof(terminate) == 72, "memory_object_terminate wire ABI");
    pager_receive_message(&terminate, sizeof(terminate), 2201);
    require(terminate.control == init.control && terminate.name == init.name &&
        terminate.control_type.msgt_name == MACH_MSG_TYPE_PORT_RECEIVE &&
        terminate.name_type.msgt_name == MACH_MSG_TYPE_PORT_RECEIVE &&
        mach_port_destroy(space, terminate.control) == KERN_SUCCESS &&
        mach_port_destroy(space, terminate.name) == KERN_SUCCESS, "pager termination rights");
    pager_server_done = 1;
    thread_wakeup((event_t)&pager_server_done);
    stop_worker();
}

static void pager_checks(int error_case)
{
    pager_error_case = error_case;
    ipc_port_t endpoint = IP_NULL;
    require(task_create(TASK_NULL, FALSE, &server_task) == KERN_SUCCESS &&
        task_create(TASK_NULL, FALSE, &client_task) == KERN_SUCCESS &&
        ipc_port_alloc(server_task->itk_space, &pager_receive, &endpoint) == KERN_SUCCESS,
        "pager test tasks and endpoint");
    require(ipc_port_copyout_send(ipc_port_make_send(endpoint), server_task->itk_space)
        == pager_receive, "pager send right");
    pager_child_name = ipc_port_copyout_send(ipc_port_make_send(client_task->itk_self),
        server_task->itk_space);
    require(MACH_PORT_VALID(pager_child_name), "pager client task right");
    pager_mapped = pager_client_done = pager_server_done = pager_dirty = pager_flushed = 0;
    kernel_thread(server_task, pager_server_worker, 0);
    while (!pager_mapped) { assert_wait((event_t)&pager_mapped, FALSE); thread_block(0); }
    kernel_thread(client_task, pager_client_worker, 0);
    while (!pager_client_done) { assert_wait((event_t)&pager_client_done, FALSE); thread_block(0); }
    for (unsigned i = 0; i < 64 && client_task->thread_count; ++i) thread_block(0);
    require(!client_task->thread_count && task_terminate(client_task) == KERN_SUCCESS,
        "pager client cleanup");
    task_deallocate(client_task);
    while (!pager_server_done) { assert_wait((event_t)&pager_server_done, FALSE); thread_block(0); }
    for (unsigned i = 0; i < 64 && server_task->thread_count; ++i) thread_block(0);
    require(!server_task->thread_count && task_terminate(server_task) == KERN_SUCCESS,
        "pager server cleanup");
    task_deallocate(server_task);
    if (error_case == 1)
        amd64_console_puts("Mach pager: original MIG data_error / fault wakeup / terminate PASS (CPL0)\r\n");
    else if (error_case == 2)
        amd64_console_puts("Mach pager: original MIG dirty return / lock completion / refault / private COW PASS (CPL0)\r\n");
    else
        amd64_console_puts("Mach pager: original MIG vm_map / VM fault / init / ready / OOL supply / terminate / invalid request rejection PASS (CPL0)\r\n");
}

/* Deterministic eviction, rather than enabling global pageout before the
 * pager's own code, stack and backing store have been wired. */
void amd64_default_pager_roundtrip(void)
{
    task_t client;
    vm_offset_t va = PAGER_VA;
    require(task_create(TASK_NULL, FALSE, &client) == KERN_SUCCESS &&
        vm_allocate(client->map, &va, 2 * PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        vm_fault(client->map, va, VM_PROT_READ | VM_PROT_WRITE, FALSE, FALSE, 0) == KERN_SUCCESS,
        "default pager anonymous allocation");
    vm_map_entry_t entry;
    require(vm_map_lookup_entry(client->map, va, &entry) && entry->object.vm_object,
        "default pager anonymous object");
    vm_object_t object = entry->object.vm_object;
    vm_offset_t off = entry->offset + va - entry->vme_start;
    vm_object_lock(object);
    vm_page_t page = vm_page_lookup(object, off);
    require(page && !page->busy && !object->pager_created, "default pager resident page");
    unsigned long *words = (void *)amd64_physmem_ops.access(amd64_physmem_ops.arg, page->phys_addr);
    words[0] = ool_pattern;
    words[511] = ~ool_pattern;
    page->dirty = TRUE;
    vm_object_pager_create(object);
    require(object->pager_ready && object->pager_initialized && IP_VALID(object->pager),
        "default pager create");
    pmap_page_protect(page->phys_addr, VM_PROT_NONE);
    vm_page_lock_queues();
    VM_PAGE_QUEUES_REMOVE(page);
    vm_page_unlock_queues();
    page->busy = TRUE;
    vm_pageout_page(page, FALSE, TRUE);
    require(vm_page_lookup(object, off) == VM_PAGE_NULL, "default pager eviction");
    vm_object_unlock(object);
    require(vm_fault(client->map, va, VM_PROT_READ, FALSE, FALSE, 0) == KERN_SUCCESS,
        "default pager page-in");
    vm_object_lock(object);
    page = vm_page_lookup(object, off);
    require(page && !page->busy, "default pager restored page");
    words = (void *)amd64_physmem_ops.access(amd64_physmem_ops.arg, page->phys_addr);
    require(words[0] == ool_pattern && words[511] == ~ool_pattern, "default pager persisted contents");
    vm_object_unlock(object);
    require(vm_fault(client->map, va + PAGE_SIZE, VM_PROT_READ, FALSE, FALSE, 0) == KERN_SUCCESS,
        "default pager unavailable page fault");
    vm_object_lock(object);
    page = vm_page_lookup(object, off + PAGE_SIZE);
    require(page && !page->busy, "default pager zero page");
    words = (void *)amd64_physmem_ops.access(amd64_physmem_ops.arg, page->phys_addr);
    for (unsigned i = 0; i < PAGE_SIZE / sizeof(*words); ++i)
        require(words[i] == 0, "default pager zero fill");
    vm_object_unlock(object);
    require(task_terminate(client) == KERN_SUCCESS, "default pager task termination");
    task_deallocate(client);
}

/* Native fixture: receive the real kernel-generated create, pageout and
 * terminate messages in a separate task. Supply via the original MIG wire
 * ABI (same as the CPL3 server). */
static int dmm_ready, dmm_done;
static mach_port_t dmm_host;
static unsigned long dmm_saved[4096 / sizeof(unsigned long)];

static void dmm_server_worker(void)
{
    prepare_buffer();
    ipc_space_t space = current_task()->itk_space;
    mach_port_t reply;
    ipc_port_t reply_port;
    require(ipc_port_alloc(space, &reply, &reply_port) == KERN_SUCCESS,
        "default pager registration reply");
    struct right_message reg = {0};
    struct { mig_reply_header_t head; mach_msg_type_t type; mach_port_t right; } answer;
    reg.head.msgh_bits = MACH_MSGH_BITS_COMPLEX |
        MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    reg.head.msgh_remote_port = dmm_host;
    reg.head.msgh_local_port = reply;
    reg.head.msgh_id = 2041;
    reg.type = pager_type(MACH_MSG_TYPE_MAKE_SEND, 64);
    reg.right = pager_receive;
    struct amd64_trap_frame f = { .rax = (unsigned long)-25L, .rdi = buffer,
        .rsi = MACH_SEND_MSG | MACH_RCV_MSG | MACH_RCV_TIMEOUT,
        .rdx = sizeof(reg), .r10 = sizeof(answer), .r8 = reply };
    require(!copyout((vm_offset_t)&reg, buffer, sizeof(reg)) &&
        amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&answer, sizeof(answer)) &&
        answer.head.Head.msgh_id == 2141 && answer.head.RetCode == KERN_SUCCESS &&
        answer.right == MACH_PORT_NULL, "default pager original registration RPC");
    reg.right = MACH_PORT_NULL;
    require(!copyout((vm_offset_t)&reg, buffer, sizeof(reg)) &&
        amd64_mach_trap_call(&f) == MACH_MSG_SUCCESS &&
        !copyin(buffer, (vm_offset_t)&answer, sizeof(answer)) &&
        answer.head.RetCode == KERN_SUCCESS && answer.right == pager_receive &&
        mach_port_deallocate(space, answer.right) == KERN_SUCCESS &&
        mach_port_destroy(space, reply) == KERN_SUCCESS, "default pager query and right cleanup");
    dmm_ready = 1;
    thread_wakeup((event_t)&dmm_ready);
    struct {
        mach_msg_header_t head;
        mach_msg_type_t object_type; mach_port_t object;
        mach_msg_type_t size_type; vm_size_t size;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t name_type; mach_port_t name;
        mach_msg_type_t pagesize_type; vm_size_t page_size;
    } create;
    _Static_assert(sizeof(create) == 120, "memory_object_create ABI");
    pager_receive_message(&create, sizeof(create), 2250);
    require(create.object_type.msgt_name == MACH_MSG_TYPE_PORT_RECEIVE &&
        create.control_type.msgt_name == MACH_MSG_TYPE_PORT_SEND &&
        create.name_type.msgt_name == MACH_MSG_TYPE_PORT_SEND &&
        create.size == 2 * PAGE_SIZE && create.page_size == PAGE_SIZE,
        "default pager create message");
    mach_port_t manager = pager_receive;
    pager_receive = create.object;
    struct {
        mach_msg_header_t head;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t offset_type; vm_offset_t offset;
        mach_msg_type_long_t data_type; vm_offset_t data;
    } write;
    _Static_assert(sizeof(write) == 96, "memory_object_data_write ABI");
    pager_receive_message(&write, sizeof(write), 2205);
    require(write.control == create.control && write.offset == 0 &&
        write.data_type.msgtl_number == PAGE_SIZE &&
        !copyin(write.data, (vm_offset_t)dmm_saved, PAGE_SIZE) &&
        dmm_saved[0] == ool_pattern && dmm_saved[511] == ~ool_pattern &&
        vm_deallocate(current_map(), write.data, PAGE_SIZE) == KERN_SUCCESS &&
        mach_port_deallocate(space, write.control) == KERN_SUCCESS,
        "default pager dirty write and laundry release");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t offset_type; vm_offset_t offset;
        mach_msg_type_t size_type; vm_size_t size;
        mach_msg_type_t access_type; vm_prot_t access;
    } request;
    pager_receive_message(&request, sizeof(request), 2203);
    require(request.control == create.control && request.offset == 0 &&
        request.size == PAGE_SIZE, "default pager refault data request");
    vm_offset_t source = buffer + PAGE_SIZE;
    require(vm_allocate(current_map(), &source, PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        !copyout((vm_offset_t)dmm_saved, source, PAGE_SIZE), "default pager backing source");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t offset_type; vm_offset_t offset;
        mach_msg_type_long_t data_type; vm_offset_t data;
        mach_msg_type_t lock_type; vm_prot_t lock;
        mach_msg_type_t precious_type; boolean_t precious;
        mach_msg_type_t reply_type; mach_port_t reply;
    } supply = {0};
    supply.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    supply.head.msgh_remote_port = create.control;
    supply.head.msgh_id = 2093;
    supply.offset_type = pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
    supply.data_type.msgtl_header.msgt_longform = TRUE;
    supply.data_type.msgtl_header.msgt_deallocate = TRUE;
    supply.data_type.msgtl_name = MACH_MSG_TYPE_BYTE;
    supply.data_type.msgtl_size = 8;
    supply.data_type.msgtl_number = PAGE_SIZE;
    supply.data = source;
    supply.lock_type = pager_type(MACH_MSG_TYPE_INTEGER_32, 32);
    supply.precious_type = pager_type(MACH_MSG_TYPE_BOOLEAN, 32);
    supply.reply_type = pager_type(MACH_MSG_TYPE_MAKE_SEND_ONCE, 64);
    require(send_ool_buffer(&supply, sizeof(supply)) == MACH_MSG_SUCCESS &&
        mach_port_deallocate(space, request.control) == KERN_SUCCESS, "default pager supply");
    pager_receive_message(&request, sizeof(request), 2203);
    require(request.control == create.control && request.offset == PAGE_SIZE &&
        request.size == PAGE_SIZE, "default pager unwritten page request");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t offset_type; vm_offset_t offset;
        mach_msg_type_t size_type; vm_size_t size;
    } unavailable = {0};
    unavailable.head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    unavailable.head.msgh_remote_port = create.control;
    unavailable.head.msgh_id = 2039;
    unavailable.offset_type = unavailable.size_type = pager_type(MACH_MSG_TYPE_INTEGER_64, 64);
    unavailable.offset = PAGE_SIZE; unavailable.size = PAGE_SIZE;
    require(send_ool_buffer(&unavailable, sizeof(unavailable)) == MACH_MSG_SUCCESS &&
        mach_port_deallocate(space, request.control) == KERN_SUCCESS, "default pager unavailable RPC");
    struct {
        mach_msg_header_t head;
        mach_msg_type_t control_type; mach_port_t control;
        mach_msg_type_t name_type; mach_port_t name;
    } terminate;
    pager_receive_message(&terminate, sizeof(terminate), 2201);
    require(terminate.control == create.control && terminate.name == create.name &&
        terminate.control_type.msgt_name == MACH_MSG_TYPE_PORT_RECEIVE &&
        terminate.name_type.msgt_name == MACH_MSG_TYPE_PORT_RECEIVE &&
        mach_port_destroy(space, terminate.control) == KERN_SUCCESS &&
        mach_port_destroy(space, terminate.name) == KERN_SUCCESS &&
        mach_port_destroy(space, create.object) == KERN_SUCCESS &&
        mach_port_destroy(space, manager) == KERN_SUCCESS, "default pager terminate rights");
    dmm_done = 1;
    thread_wakeup((event_t)&dmm_done);
    stop_worker();
}

static void default_pager_checks(void)
{
    require(task_create(TASK_NULL, FALSE, &server_task) == KERN_SUCCESS &&
        amd64_bootstrap_ports(server_task, &pager_receive, &dmm_host) == KERN_SUCCESS,
        "default pager native server");
    dmm_ready = dmm_done = 0;
    int laundry = vm_page_laundry_count;
    kernel_thread(server_task, dmm_server_worker, 0);
    while (!dmm_ready) { assert_wait((event_t)&dmm_ready, FALSE); thread_block(0); }
    amd64_default_pager_roundtrip();
    while (!dmm_done) { assert_wait((event_t)&dmm_done, FALSE); thread_block(0); }
    for (unsigned i = 0; i < 64 && server_task->thread_count; ++i) thread_block(0);
    require(!server_task->thread_count && task_terminate(server_task) == KERN_SUCCESS &&
        vm_page_laundry_count == laundry, "default pager native cleanup");
    task_deallocate(server_task);
    amd64_console_puts("Mach default pager: original MIG register / create / dirty pageout / page-in / unavailable zero / terminate PASS (CPL0)\r\n");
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
    pager_checks(0);
    pager_checks(1);
    pager_checks(2);
    default_pager_checks();
#endif
}
