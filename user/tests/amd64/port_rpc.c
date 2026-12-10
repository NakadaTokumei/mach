/* A real C program linked against original libmach and generated MIG code. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mig_support.h>
#include <mach/mach_interface.h>
#include <mach/mig_errors.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>

static int unsupported_rpc(mach_port_t task, mach_port_t reply, mach_msg_id_t id)
{
    mig_reply_header_t msg = {0};
    msg.Head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    msg.Head.msgh_remote_port = task;
    msg.Head.msgh_local_port = reply;
    msg.Head.msgh_size = sizeof(msg.Head);
    msg.Head.msgh_id = id;
    return mach_msg(&msg.Head, MACH_SEND_MSG | MACH_RCV_MSG, sizeof(msg.Head),
        sizeof(msg), reply, 0, MACH_PORT_NULL) == MACH_MSG_SUCCESS &&
        msg.Head.msgh_id == id + 100 && msg.RetCode == MIG_BAD_ID;
}

/* Verify real p_memsz > p_filesz BSS, independently of MIG cache init. */
static volatile unsigned long elf_bss_probe;
static volatile unsigned long elf_data_probe = 0x6d616368454c4636UL;

int port_rpc_main(void)
{
    if (elf_bss_probe || elf_data_probe != 0x6d616368454c4636UL) return 24;
    elf_bss_probe = elf_data_probe;
    if (elf_bss_probe != elf_data_probe) return 25;
    mach_port_t task = mach_task_self(), name = MACH_PORT_NULL;
    mach_port_t thread = mach_thread_self();
    mach_port_type_t type = 0;
    if (!MACH_PORT_VALID(task) || !MACH_PORT_VALID(thread) ||
        !MACH_PORT_VALID(mach_host_self())) return 1;
    mig_init(0);
    mach_port_t reply = mig_get_reply_port();
    if (!MACH_PORT_VALID(reply)) return 2;
    if (mach_port_type(task, reply, &type) || !(type & MACH_PORT_TYPE_RECEIVE)) return 3;
    if (mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &name) ||
        !MACH_PORT_VALID(name)) return 4;
    if (mach_port_type(task, name, &type) || type != MACH_PORT_TYPE_RECEIVE) return 5;
    mach_port_urefs_t refs = 0;
    if (mach_port_get_refs(task, name, MACH_PORT_RIGHT_RECEIVE, &refs) || refs != 1) return 10;
    if (mach_port_mod_refs(task, name, MACH_PORT_RIGHT_RECEIVE, -1)) return 6;
    if (mach_port_type(task, name, &type) != KERN_INVALID_NAME) return 7;
    if (mig_get_reply_port() != reply) return 8;
    if (mach_port_allocate(task, MACH_PORT_RIGHT_RECEIVE, &name) ||
        mach_port_destroy(task, name) ||
        mach_port_type(task, name, &type) != KERN_INVALID_NAME) return 20;
    mig_dealloc_reply_port(reply);
    if (mach_port_type(task, reply, &type) != KERN_INVALID_NAME) return 9;
    /* Real generated task/thread and VM RPCs, not in-kernel direct calls. */
    task_basic_info_data_t ti = {0};
    mach_msg_type_number_t count = TASK_BASIC_INFO_COUNT;
    if (task_info(task, TASK_BASIC_INFO, (task_info_t)&ti, &count) ||
        count != TASK_BASIC_INFO_COUNT || !ti.virtual_size || !ti.resident_size) return 11;
    thread_basic_info_data_t thi = {0};
    count = THREAD_BASIC_INFO_COUNT;
    if (thread_info(thread, THREAD_BASIC_INFO, (thread_info_t)&thi, &count) ||
        count != THREAD_BASIC_INFO_COUNT || thi.run_state != TH_STATE_RUNNING) return 12;
    vm_address_t addr = 0x40006000;
    if (vm_allocate(task, &addr, 4096, FALSE) || addr != 0x40006000) return 13;
    /* Receive into a nonresident page: the kernel copyout must resolve it. */
    mach_msg_header_t msg = {0};
    reply = mig_get_reply_port();
    msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    msg.msgh_remote_port = reply;
    msg.msgh_size = sizeof(msg);
    msg.msgh_id = 6501;
    if (mach_msg(&msg, MACH_SEND_MSG, sizeof(msg), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL)) return 14;
    if (mach_msg((mach_msg_header_t *)addr, MACH_RCV_MSG, 0, sizeof(msg), reply, 0, MACH_PORT_NULL)) return 15;
    if (((mach_msg_header_t *)addr)->msgh_id != 6501) return 16;
    if (vm_protect(task, addr, 4096, FALSE, VM_PROT_READ)) return 17;
    if (((mach_msg_header_t *)addr)->msgh_id != 6501) return 18;
    if (vm_deallocate(task, addr, 4096)) return 19;
    if (task_info(task, -1, (task_info_t)&ti, &count) != KERN_INVALID_ARGUMENT) return 21;
    if (!unsupported_rpc(task, mig_get_reply_port(), 3200) ||
        !unsupported_rpc(task, mig_get_reply_port(), 2009)) return 23;
    mach_port_t bootstrap, child, child_thread, inherited;
    if (task_get_bootstrap_port(task, &bootstrap) || !MACH_PORT_VALID(bootstrap)) return 30;
    if (task_create(mach_host_self(), TRUE, &child) != MIG_BAD_ID) return 45;
    /* The Linux trap bridge cannot resolve a host SIGSEGV when the C
     * caller's own stack becomes COW. Hardware tests use the real fork. */
#ifdef AMD64_RPC_NATIVE
    const boolean_t inherit_memory = FALSE;
#else
    const boolean_t inherit_memory = TRUE;
#endif
    if (task_create(task, inherit_memory, &child) || !MACH_PORT_VALID(child)) return 31;
    if (task_get_bootstrap_port(child, &inherited) || inherited != bootstrap) return 32;
    kern_return_t set_result = task_set_bootstrap_port(child, MACH_PORT_NULL);
    if (set_result) return 0x33000000 | ((unsigned)set_result & 0xffffff);
    set_result = task_get_bootstrap_port(child, &inherited);
    if (set_result) return 0x34000000 | ((unsigned)set_result & 0xffffff);
    if (inherited != MACH_PORT_NULL) return 0x35000000 | (unsigned)inherited;
    if (task_set_bootstrap_port(child, bootstrap) ||
        task_get_bootstrap_port(child, &inherited) || inherited != bootstrap) return 34;
    if (thread_create(child, &child_thread) || !MACH_PORT_VALID(child_thread)) return 35;
    if (thread_resume(child_thread) != KERN_INVALID_ARGUMENT) return 36;
    struct amd64_thread_state state = { .rip = 0x40000000, .rsp = 0x4000c000,
        .cs = 0x23, .ss = 0x1b, .rflags = 0x202 }, readback = {0};
    if (thread_set_state(child_thread, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT)) return 37;
    count = AMD64_THREAD_STATE_COUNT;
    if (thread_get_state(child_thread, AMD64_THREAD_STATE, (thread_state_t)&readback, &count) ||
        count != AMD64_THREAD_STATE_COUNT || readback.rip != state.rip || readback.rsp != state.rsp) return 38;
    if (thread_terminate(child_thread) || task_terminate(child)) return 39;
    if (mach_port_deallocate(task, child_thread) || mach_port_deallocate(task, child)) return 40;
    /* Real descriptor translation through the original IPC queue. Reject
     * malformed or out-of-line bodies before consuming header/body rights. */
    struct { mach_msg_header_t head; mach_msg_type_t type; mach_port_t right; } cm = {0};
    mach_port_t channel = mach_reply_port();
    cm.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    cm.head.msgh_remote_port = channel;
    cm.head.msgh_id = 6800;
    cm.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_COPY_SEND, .msgt_size = 64,
        .msgt_number = 1, .msgt_inline = 0 };
    cm.right = bootstrap;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 41;
    cm.type.msgt_inline = 1;
    cm.type.msgt_number = 2;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 42;
    cm.type.msgt_number = 1;
    cm.type.msgt_name = MACH_MSG_TYPE_MOVE_RECEIVE;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 43;
    cm.type.msgt_name = MACH_MSG_TYPE_COPY_SEND;
    cm.head.msgh_bits |= MACH_MSGH_BITS_COMPLEX_DATA;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) != MACH_SEND_INVALID_DATA) return 46;
    cm.head.msgh_bits &= ~MACH_MSGH_BITS_COMPLEX_DATA;
    if (mach_msg(&cm.head, MACH_SEND_MSG, sizeof(cm), 0, 0, 0, 0) ||
        mach_msg(&cm.head, MACH_RCV_MSG, 0, sizeof(cm), channel, 0, 0) ||
        cm.head.msgh_id != 6800 || cm.right != bootstrap ||
        cm.type.msgt_name != MACH_MSG_TYPE_PORT_SEND ||
        mach_port_deallocate(task, cm.right) || mach_port_destroy(task, channel)) return 44;
    if (mach_port_deallocate(task, thread)) return 22;
    mig_dealloc_reply_port(mig_get_reply_port());
    return 0;
}
