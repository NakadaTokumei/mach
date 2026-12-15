/* Exercise original libmach through real generated MIG clients. */
#include <mach.h>
#include <mach/mig_support.h>

int
libmach_rpc_check(mach_port_t expected_task)
{
    mach_port_urefs_t before, after;
    mach_port_t port;
    mach_msg_header_t msg = {0};
    vm_address_t address = 0;
    vm_statistics_data_t stat;

    if (mach_port_get_refs(expected_task, expected_task, MACH_PORT_RIGHT_SEND,
                           &before)) return 1;
    if (mach_init() || mach_task_self() != expected_task ||
        vm_page_size != 4096 || mach_init()) return 2;
    if (mach_port_get_refs(expected_task, expected_task, MACH_PORT_RIGHT_SEND,
                           &after) || after != before + 1) return 3;
    if (vm_statistics(mach_task_self(), &stat) ||
        (vm_size_t)stat.pagesize != vm_page_size) return 4;
    if (round_page(vm_page_size + 1) != 2 * vm_page_size ||
        trunc_page(vm_page_size + 1) != vm_page_size) return 5;

    mig_allocate(&address, vm_page_size);
    if (!address || vm_protect(mach_task_self(), address, vm_page_size,
                               FALSE, VM_PROT_READ)) return 6;
    vm_address_t fixed = address;
    if (vm_allocate(mach_task_self(), &fixed, vm_page_size, FALSE) != KERN_NO_SPACE)
        return 7;
    mig_deallocate(address, vm_page_size);
    fixed = address;
    if (vm_allocate(mach_task_self(), &fixed, vm_page_size, FALSE) || fixed != address ||
        vm_deallocate(mach_task_self(), fixed, vm_page_size)) return 7;

    if (mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port)) return 8;
    msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    msg.msgh_remote_port = port;
    msg.msgh_size = sizeof(msg);
    msg.msgh_id = 8101;
    if (mach_msg_send(&msg)) return 9;
    msg.msgh_size = sizeof(msg);
    msg.msgh_local_port = port;
    if (mach_msg_receive(&msg) || msg.msgh_id != 8101 ||
        msg.msgh_local_port != port || msg.msgh_remote_port != MACH_PORT_NULL) return 10;
    if (mach_port_destroy(mach_task_self(), port)) return 11;
    return 0;
}
