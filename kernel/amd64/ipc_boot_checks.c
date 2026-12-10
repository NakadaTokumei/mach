/* Exercise the original IPC subsystem without blocking or user threads. */
#include <machine/console.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <mach/notify.h>
#include <kern/host.h>
#include <kern/processor.h>
#include <kern/ipc_kobject.h>
#include <mach/mig_errors.h>
#include <ipc/ipc_init.h>
#include <ipc/ipc_space.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_pset.h>
#include <stddef.h>
#include <ipc/ipc_kmsg.h>
#include <ipc/ipc_table.h>
#include <vm/vm_object.h>

extern void vm_mem_init(void);
extern vm_map_t ipc_kernel_map;
extern _Noreturn void amd64_vm_boot_fail(const char *message);
/* Original headers contain unprototyped declarations for these APIs. */
extern mach_msg_return_t mach_msg_send_from_kernel(mach_msg_header_t *, mach_msg_size_t);

extern kern_return_t mach_port_type(ipc_space_t, mach_port_t, mach_port_type_t *);
extern kern_return_t mach_port_get_refs(ipc_space_t, mach_port_t, mach_port_right_t, mach_port_urefs_t *);
extern kern_return_t mach_port_deallocate(ipc_space_t, mach_port_t);
extern kern_return_t mach_port_destroy(ipc_space_t, mach_port_t);
extern kern_return_t mach_port_move_member(ipc_space_t, mach_port_t, mach_port_t);

/* The Phase 5.1 ABI is the original Alpha-style LP64 message ABI. */
_Static_assert(sizeof(mach_msg_header_t) == 40, "LP64 message header");
_Static_assert(sizeof(mach_msg_type_t) == 4, "short descriptor");
_Static_assert(sizeof(mig_reply_header_t) == 48, "MIG error reply");
_Static_assert(offsetof(mig_reply_header_t, RetCode) == 44, "MIG return code offset");

static void require(boolean_t condition, const char *message)
{
    if (!condition)
        amd64_vm_boot_fail(message);
}

static ipc_kmsg_t receive_now(ipc_mqueue_t queue, mach_port_seqno_t *seq)
{
    ipc_kmsg_t kmsg = IKM_NULL;
    imq_lock(queue);
    require(ipc_mqueue_receive(queue, MACH_RCV_TIMEOUT, 8192,
        0, FALSE, (void (*)(void))0, &kmsg, seq) == MACH_MSG_SUCCESS,
        "IPC receive");
    require(kmsg != IKM_NULL, "IPC received message");
    return kmsg;
}

static void test_space_and_queue(void)
{
    ipc_space_t space;
    ipc_port_t port;
    mach_port_t name;
    mach_port_seqno_t seq;
    ipc_kmsg_t kmsg = IKM_NULL;
    struct {
        mach_msg_header_t header;
        unsigned long payload;
    } msg = {0};

    require(ipc_space_create(ipc_table_entries, &space) == KERN_SUCCESS,
        "IPC space allocation");
    require(space->is_active && space->is_references == 2, "IPC space state");
    require(ipc_port_alloc(space, &name, &port) == KERN_SUCCESS, "receive right");
    require(MACH_PORT_VALID(name) && port->ip_receiver == space, "receive owner");
    ip_unlock(port);
    amd64_console_puts("Mach IPC: space / receive right PASS\r\n");

    require(ipc_port_make_send(port) == port && port->ip_srights == 1, "make send");
    require(ipc_port_copy_send(port) == port && port->ip_srights == 2, "copy send");
    ipc_port_release_send(port);
    require(port->ip_srights == 1, "release send");
    require(ipc_port_make_sonce(port) == port && port->ip_sorights == 1, "make send once");
    ipc_port_release_sonce(port);
    require(port->ip_sorights == 0, "release send once");
    amd64_console_puts("Mach IPC: send / send-once rights PASS\r\n");

    imq_lock(&port->ip_messages);
    require(ipc_mqueue_receive(&port->ip_messages, MACH_RCV_TIMEOUT, 8192, 0,
        FALSE, (void (*)(void))0, &kmsg, &seq) == MACH_RCV_TIMED_OUT, "empty queue timeout");
    msg.header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    msg.header.msgh_remote_port = (mach_port_t)port;
    msg.header.msgh_size = sizeof(msg);
    for (unsigned int i = 0; i < 3; ++i) {
        msg.header.msgh_id = 7000 + i;
        msg.payload = 0x1234567800000000UL + i;
        require(mach_msg_send_from_kernel(&msg.header, sizeof(msg)) == MACH_MSG_SUCCESS,
            "kernel send");
    }
    require(port->ip_msgcount == 3 && port->ip_srights == 4, "queue count and rights");
    for (unsigned int i = 0; i < 3; ++i) {
        kmsg = receive_now(&port->ip_messages, &seq);
        require(seq == i && kmsg->ikm_header.msgh_id == 7000 + i &&
            kmsg->ikm_header.msgh_size == sizeof(msg), "FIFO / sequence / size");
        require(*(unsigned long *)(&kmsg->ikm_header + 1) == 0x1234567800000000UL + i,
            "message payload");
        ipc_kmsg_destroy(kmsg);
    }
    require(port->ip_msgcount == 0 && port->ip_srights == 1, "queue reclamation");
    /* Move a send right into the same namespace and verify urefs. */
    mach_port_type_t type;
    mach_port_urefs_t refs;
    require(ipc_port_copyout_send(ipc_port_copy_send(port), space) == name,
        "merge send and receive name");
    require(mach_port_type(space, name, &type) == KERN_SUCCESS &&
        (type & (MACH_PORT_TYPE_SEND | MACH_PORT_TYPE_RECEIVE)) ==
        (MACH_PORT_TYPE_SEND | MACH_PORT_TYPE_RECEIVE), "namespace port type");
    require(mach_port_get_refs(space, name, MACH_PORT_RIGHT_SEND, &refs) == KERN_SUCCESS && refs == 1,
        "namespace send urefs");
    require(mach_port_deallocate(space, name) == KERN_SUCCESS && port->ip_srights == 1,
        "namespace send deallocation");
    amd64_console_puts("Mach IPC: namespace type / urefs PASS\r\n");

    /* A full queue returns a timeout without touching the scheduler. */
    ip_lock(port);
    ipc_port_set_qlimit(port, 1);
    ip_unlock(port);
    require(mach_msg_send_from_kernel(&msg.header, sizeof(msg)) == MACH_MSG_SUCCESS,
        "fill queue");
    require(ipc_kmsg_get_from_kernel(&msg.header, sizeof(msg), &kmsg) == MACH_MSG_SUCCESS,
        "allocate pending message");
    ipc_kmsg_copyin_from_kernel(kmsg);
    require(ipc_mqueue_send(kmsg, MACH_SEND_TIMEOUT, 0) == MACH_SEND_TIMED_OUT,
        "full queue timeout");
    ipc_kmsg_destroy(kmsg);
    imq_lock(&port->ip_messages);
    require(ipc_mqueue_receive(&port->ip_messages, MACH_RCV_TIMEOUT, sizeof(mach_msg_header_t),
        0, FALSE, (void (*)(void))0, &kmsg, &seq) == MACH_RCV_TOO_LARGE,
        "small receive buffer");
    require(port->ip_msgcount == 1, "oversized message stays queued");
    kmsg = receive_now(&port->ip_messages, &seq);
    require(seq == 3, "sequence after failed receive");
    ipc_kmsg_destroy(kmsg);
    amd64_console_puts("Mach IPC: full queue / oversized receive PASS\r\n");

    ipc_pset_t pset;
    mach_port_t set_name;
    require(ipc_pset_alloc(space, &set_name, &pset) == KERN_SUCCESS, "port set allocation");
    ips_unlock(pset);
    require(mach_port_move_member(space, name, set_name) == KERN_SUCCESS &&
        port->ip_pset == pset, "port set membership");
    require(mach_msg_send_from_kernel(&msg.header, sizeof(msg)) == MACH_MSG_SUCCESS,
        "send to set member");
    kmsg = receive_now(&pset->ips_messages, &seq);
    require(seq == 4 && kmsg->ikm_header.msgh_remote_port == (mach_port_t)port,
        "port set receive");
    ipc_kmsg_destroy(kmsg);
    require(mach_port_move_member(space, name, MACH_PORT_NULL) == KERN_SUCCESS &&
        port->ip_pset == IPS_NULL, "remove from port set");
    require(mach_port_destroy(space, set_name) == KERN_SUCCESS, "port set destruction");
    ipc_port_release_send(port);
    require(mach_port_destroy(space, name) == KERN_SUCCESS, "port destruction");
    require(mach_port_type(space, name, &type) == KERN_INVALID_NAME, "stale name rejection");
    amd64_console_puts("Mach IPC: port set / stale name PASS\r\n");
    ipc_space_destroy(space);
    is_release(space);
    amd64_console_puts("Mach IPC: FIFO / payload / timeout / cleanup PASS\r\n");
}

static void test_bad_id(void)
{
    ipc_port_t dest = realhost.host_self;
    ipc_port_t reply = ipc_port_alloc_reply();
    mach_port_seqno_t seq;
    mach_msg_header_t msg = {0};
    require(IP_VALID(reply), "reply port");
    ipc_port_make_send(dest);
    ipc_port_make_sonce(reply);
    msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MOVE_SEND_ONCE);
    msg.msgh_remote_port = (mach_port_t)dest;
    msg.msgh_local_port = (mach_port_t)reply;
    msg.msgh_size = sizeof(msg);
    msg.msgh_id = 123456;
    require(mach_msg_send_from_kernel(&msg, sizeof(msg)) == MACH_MSG_SUCCESS, "kernel RPC send");
    ipc_kmsg_t kmsg = receive_now(&reply->ip_messages, &seq);
    mig_reply_header_t *response = (mig_reply_header_t *)&kmsg->ikm_header;
    require(seq == 0 && response->Head.msgh_id == msg.msgh_id + 100 &&
        response->Head.msgh_size == sizeof(*response) && response->RetCode == MIG_BAD_ID,
        "MIG bad-ID reply");
    /* Real receive-side destination conversion consumes the send-once right. */
    ipc_kmsg_copyout_dest(kmsg, ipc_space_reply);
    require(reply->ip_sorights == 0, "reply send-once consumed");
    mig_reply_header_t received;
    ipc_kmsg_put_to_kernel(&received.Head, kmsg, sizeof(received));
    require(received.Head.msgh_remote_port == MACH_PORT_NULL &&
        received.Head.msgh_local_port == reply->ip_receiver_name, "reply destination copyout");
    ipc_port_release_send(dest);
    ipc_port_dealloc_special(reply, ipc_space_reply);
    amd64_console_puts("Mach IPC: kernel RPC / MIG_BAD_ID reply PASS\r\n");
}

#ifdef AMD64_IPC_BOOT_PORT_MIG
/* A fixture for the original convert_port_to_space() translation, not a
 * scheduled or globally registered Mach task. Only itk_space is accessed. */
static void test_port_mig(void)
{
    enum { PORT_TYPE_REQUEST = 3201 };
    struct task fixture = {0};
    ipc_port_t endpoint, member, reply;
    mach_port_t name;
    mach_port_seqno_t seq;
    struct {
        mach_msg_header_t header;
        mach_msg_type_t name_type;
        mach_port_t name;
    } request = {0};
    struct {
        mig_reply_header_t header;
        mach_msg_type_t type_descriptor;
        mach_port_type_t type;
    } response;

    _Static_assert(sizeof(request) == 56 && sizeof(response) == 64,
        "mach_port_type LP64 layout");
    require(ipc_space_create(ipc_table_entries, &fixture.itk_space) == KERN_SUCCESS,
        "MIG fixture space");
    require(ipc_port_alloc(fixture.itk_space, &name, &member) == KERN_SUCCESS,
        "MIG fixture member");
    ip_unlock(member);
    endpoint = ipc_port_alloc_kernel();
    reply = ipc_port_alloc_reply();
    require(IP_VALID(endpoint) && IP_VALID(reply), "MIG fixture endpoints");
    ipc_kobject_set(endpoint, (ipc_kobject_t)&fixture, IKOT_TASK);
    ipc_port_make_send(endpoint);
    ipc_port_make_sonce(reply);
    request.header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MOVE_SEND_ONCE);
    request.header.msgh_remote_port = (mach_port_t)endpoint;
    request.header.msgh_local_port = (mach_port_t)reply;
    request.header.msgh_size = sizeof(request);
    request.header.msgh_id = PORT_TYPE_REQUEST;
    request.name_type = (mach_msg_type_t){
        .msgt_name = MACH_MSG_TYPE_PORT_NAME,
        .msgt_size = 64, .msgt_number = 1, .msgt_inline = TRUE
    };
    request.name = name;
    require(mach_msg_send_from_kernel(&request.header, sizeof(request)) == MACH_MSG_SUCCESS,
        "generated mach_port_type send");
    ipc_kmsg_t kmsg = receive_now(&reply->ip_messages, &seq);
    mig_reply_header_t *head = (mig_reply_header_t *)&kmsg->ikm_header;
    if (head->RetCode != KERN_SUCCESS || head->Head.msgh_size != sizeof(response)) {
        extern void printf(const char *, ...);
        printf("mach_port_type reply: code=%d size=%u\n", head->RetCode, head->Head.msgh_size);
        amd64_vm_boot_fail("generated mach_port_type reply layout");
    }
    ipc_kmsg_copyout_dest(kmsg, ipc_space_reply);
    ipc_kmsg_put_to_kernel(&response.header.Head, kmsg, sizeof(response));
    require(seq == 0 && response.header.Head.msgh_id == PORT_TYPE_REQUEST + 100 &&
        response.header.RetCode == KERN_SUCCESS && response.type == MACH_PORT_TYPE_RECEIVE &&
        response.type_descriptor.msgt_name == MACH_MSG_TYPE_INTEGER_64 &&
        response.type_descriptor.msgt_size == 64 && response.type_descriptor.msgt_number == 1 &&
        response.type_descriptor.msgt_inline && fixture.itk_space->is_references == 2 &&
        reply->ip_sorights == 0, "generated mach_port_type contents / refs");
    /* Malformed request size must be rejected by the generated type check. */
    ipc_port_make_sonce(reply);
    request.header.msgh_size = sizeof(request.header);
    require(mach_msg_send_from_kernel(&request.header, sizeof(request.header)) == MACH_MSG_SUCCESS,
        "malformed generated RPC send");
    kmsg = receive_now(&reply->ip_messages, &seq);
    head = (mig_reply_header_t *)&kmsg->ikm_header;
    require(head->RetCode == MIG_BAD_ARGUMENTS && head->Head.msgh_size == sizeof(*head),
        "generated RPC type check");
    ipc_kmsg_copyout_dest(kmsg, ipc_space_reply);
    ipc_kmsg_put_to_kernel(&response.header.Head, kmsg, sizeof(*head));
    ipc_port_release_send(endpoint);
    ipc_kobject_set(endpoint, IKO_NULL, IKOT_NONE);
    ipc_port_dealloc_special(endpoint, ipc_space_kernel);
    ipc_port_dealloc_special(reply, ipc_space_reply);
    ipc_space_destroy(fixture.itk_space);
    is_release(fixture.itk_space);
    amd64_console_puts("Mach IPC: generated mach_port_type RPC / type check PASS\r\n");
}
#endif

void amd64_ipc_boot_checks(void)
{
    /* sched_init already initialized processor sets. No idle thread yet. */
    ipc_kmsg_queue_init(&current_thread()->ith_messages);
    ipc_bootstrap();
    require(ipc_space_kernel != IS_NULL && ipc_space_reply != IS_NULL, "special spaces");
    amd64_console_puts("Mach IPC: ipc_bootstrap complete\r\n");
    vm_mem_init();
    require(IP_VALID(kernel_object->pager_name) &&
        ip_kotype(kernel_object->pager_name) == IKOT_PAGING_NAME, "kernel object pager name");
    amd64_console_puts("Mach VM: vm_mem_init complete\r\n");
    ipc_init();
    require(ipc_kernel_map != VM_MAP_NULL && IP_VALID(realhost.host_self) &&
        IP_VALID(master_processor->processor_self) && IP_VALID(default_pset.pset_self), "host IPC init");
    amd64_console_puts("Mach IPC: ipc_init complete\r\n");
    test_space_and_queue();
    test_bad_id();
#ifdef AMD64_IPC_BOOT_PORT_MIG
    test_port_mig();
#else
    amd64_console_puts("Mach IPC: generated port MIG SKIPPED (diagnostic build)\r\n");
#endif
}
