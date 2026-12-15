/* The same freestanding objects linked into a Linux test executable. */
#include <mach.h>
#include <mach/mig_errors.h>
#include <mach/mig_support.h>
#include <mach_error.h>

static int equal(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

int main(void)
{
    mach_msg_header_t request = {0};
    mig_reply_header_t reply = {0};

    if (!equal(mach_error_string(KERN_INVALID_ARGUMENT), "(os/kern) invalid argument") ||
        !equal(mach_error_string(MACH_SEND_INVALID_DEST), "(ipc/send) invalid destination port") ||
        !equal(mach_error_string(MIG_BAD_ID), "(ipc/mig) bad request message ID") ||
        !equal(mach_error_type(MIG_BAD_ID), "(ipc/mig)") ||
        !mach_error_string((mach_error_t)err_local)) return 1;

    request.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, MACH_MSG_TYPE_MOVE_RECEIVE);
    request.msgh_remote_port = 0x100000001UL;
    request.msgh_local_port = 0x200000002UL;
    request.msgh_id = 0x100001fa5L;
    reply.RetCode = KERN_FAILURE;
    mig_reply_setup(&request, &reply.Head);
    if (reply.Head.msgh_bits != MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0) ||
        reply.Head.msgh_remote_port != request.msgh_remote_port ||
        reply.Head.msgh_local_port != MACH_PORT_NULL ||
        reply.Head.msgh_size != sizeof(reply) || reply.Head.msgh_id != request.msgh_id + 100 ||
        reply.RetCode != KERN_FAILURE || reply.RetCodeType.msgt_name != MACH_MSG_TYPE_INTEGER_32 ||
        reply.RetCodeType.msgt_size != 32 || reply.RetCodeType.msgt_number != 1 ||
        !reply.RetCodeType.msgt_inline || reply.RetCodeType.msgt_longform ||
        reply.RetCodeType.msgt_deallocate) return 2;
    return 0;
}
