/* Exercise the archive's actual destroy implementation using mocked RPCs. */
#include <mach.h>
#undef mach_task_self

extern void abort(void);
#define CHECK(x) do { if (!(x)) abort(); } while (0)

mach_port_t mach_task_self_;
static unsigned borrowed, released, send_rights, receive_rights, memory;
static boolean_t fail_make;

mach_port_t mach_task_self(void) { ++borrowed; return 77; }

kern_return_t mach_port_deallocate(mach_port_t task, mach_port_t name)
{
    CHECK(task == 77);
    if (name == 77) ++released;
    else { CHECK(name == 42 || name == 43); ++send_rights; }
    return KERN_SUCCESS;
}

kern_return_t mach_port_mod_refs(mach_port_t task, mach_port_t name,
    mach_port_right_t right, mach_port_delta_t delta)
{
    CHECK(task == 77 && name == 44 && right == MACH_PORT_RIGHT_RECEIVE && delta == -1);
    ++receive_rights;
    return KERN_SUCCESS;
}

kern_return_t mach_port_insert_right(mach_port_t task, mach_port_t name,
    mach_port_t port, mach_msg_type_name_t type)
{
    CHECK(task == 77 && name == 42 && port == 42 && type == MACH_MSG_TYPE_MAKE_SEND);
    return fail_make ? KERN_INVALID_RIGHT : KERN_SUCCESS;
}

kern_return_t mach_port_extract_right(mach_port_t task, mach_port_t name,
    mach_msg_type_name_t type, mach_port_t *out, mach_msg_type_name_t *out_type)
{
    CHECK(task == 77 && name == 42 && type == MACH_MSG_TYPE_MAKE_SEND_ONCE);
    if (fail_make) return KERN_INVALID_RIGHT;
    *out = 43;
    *out_type = MACH_MSG_TYPE_MOVE_SEND_ONCE;
    return KERN_SUCCESS;
}

kern_return_t vm_deallocate(vm_task_t task, vm_address_t addr, vm_size_t size)
{
    CHECK(task == 77 && addr && size == sizeof(mach_port_t));
    ++memory;
    return KERN_SUCCESS;
}

int main(void)
{
    mach_msg_header_t header = { .msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND, 0),
        .msgh_remote_port = 42, .msgh_size = sizeof(header) };
    mach_msg_destroy(&header);
    CHECK(borrowed == 1 && released == 1 && send_rights == 1);
    mach_task_self_ = 77;
    mach_msg_destroy(&header);
    CHECK(borrowed == 1 && released == 1 && send_rights == 2);

    struct {
        mach_msg_header_t head;
        mach_msg_type_t type;
        vm_address_t address;
    } ool = { .head = { .msgh_bits = MACH_MSGH_BITS_COMPLEX, .msgh_size = sizeof(ool) },
        .type = { .msgt_name = MACH_MSG_TYPE_MOVE_RECEIVE, .msgt_number = 1,
                  .msgt_deallocate = TRUE } };
    /* Partial copyout can leave a port descriptor with size/address zero. */
    mach_msg_destroy(&ool.head);
    CHECK(memory == 0 && receive_rights == 0);
    mach_port_t right = 44;
    ool.type.msgt_size = 8 * sizeof(right);
    ool.address = (vm_address_t)&right;
    mach_msg_destroy(&ool.head);
    CHECK(memory == 1 && receive_rights == 1 && borrowed == 1);

    fail_make = TRUE;
    header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    mach_msg_destroy(&header);
    header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND_ONCE, 0);
    mach_msg_destroy(&header);
    CHECK(send_rights == 2);
    fail_make = FALSE;
    mach_msg_destroy(&header);
    CHECK(send_rights == 3 && borrowed == 1 && released == 1);
    return 0;
}
