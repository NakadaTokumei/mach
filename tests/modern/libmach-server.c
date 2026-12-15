/* Link the real server loop and reply helper from libmach.a, but mock the
 * transport and VM operations to deterministically exercise ownership paths. */
#include <mach.h>
#include <mach/mig_errors.h>
#include <mach/mig_support.h>

extern int printf(const char *, ...);
extern void abort(void);
#define CHECK(x) do { if (!(x)) { printf("server check failed at %d\n", __LINE__); abort(); } } while (0)

static union { mig_reply_header_t reply; unsigned char bytes[512]; } buffers[2];
static unsigned allocs, frees, fail_alloc, step, destroyed, dispatched;
static kern_return_t init_error;
vm_size_t vm_page_size = 4096;

int mach_init(void) { return init_error; }

void mig_allocate(vm_address_t *addr, vm_size_t size)
{
    CHECK(size == sizeof(buffers[0]) && allocs < 2);
    ++allocs;
    *addr = allocs == fail_alloc ? 0 : (vm_address_t)&buffers[allocs - 1];
}

void mig_deallocate(vm_address_t addr, vm_size_t size)
{
    CHECK(size == sizeof(buffers[0]));
    CHECK(addr == (vm_address_t)&buffers[0] || addr == (vm_address_t)&buffers[1]);
    if (addr == (vm_address_t)&buffers[1]) CHECK(frees == 0);
    ++frees;
}

void mach_msg_destroy(mach_msg_header_t *msg)
{
    ++destroyed;
    switch (step) {
    case 2: /* partially copied-out request */
    case 6: /* MIG_DESTROY_REQUEST */
        CHECK(msg == &buffers[0].reply.Head && msg->msgh_remote_port == 42);
        break;
    case 3: /* error reply: request resources, but not reply right */
        CHECK(msg == &buffers[0].reply.Head && msg->msgh_remote_port == MACH_PORT_NULL);
        break;
    case 7: /* no destination: complex reply */
        CHECK(msg == &buffers[1].reply.Head && msg->msgh_remote_port == MACH_PORT_NULL);
        break;
    case 9: case 11: /* undeliverable replies */
        CHECK(msg == &buffers[1].reply.Head && msg->msgh_remote_port == 42);
        break;
    default: CHECK(0);
    }
}

mach_msg_return_t mach_msg(mach_msg_header_t *msg, mach_msg_option_t options,
    mach_msg_size_t send_size, mach_msg_size_t rcv_size, mach_port_t rcv_name,
    mach_msg_timeout_t timeout, mach_port_t notify)
{
    CHECK(timeout == 0 && notify == MACH_PORT_NULL);
    ++step;
    if (step == 4 || step == 9 || step == 11 || step == 13) {
        CHECK(msg == &buffers[1].reply.Head && send_size == sizeof(mig_reply_header_t));
        CHECK(rcv_size == 0 && rcv_name == MACH_PORT_NULL && msg->msgh_remote_port == 42);
        CHECK(options == (step == 4 ? MACH_SEND_MSG : MACH_SEND_MSG | MACH_SEND_TIMEOUT));
        if (step == 4) {
            CHECK(((mig_reply_header_t *)msg)->RetCode == MIG_BAD_ID);
            return MACH_MSG_SUCCESS;
        }
        if (step == 9) return MACH_SEND_TIMED_OUT;
        if (step == 11) return MACH_SEND_INVALID_DEST;
        return MACH_MSG_SUCCESS;
    }
    CHECK(msg == &buffers[0].reply.Head && options == MACH_RCV_MSG);
    CHECK(send_size == 0 && rcv_size == sizeof(buffers[0]) && rcv_name == 7);
    *msg = (mach_msg_header_t){ .msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND, 0),
        .msgh_size = sizeof(*msg), .msgh_remote_port = 42, .msgh_local_port = 7,
        .msgh_id = step };
    if (step == 1) return MACH_RCV_TOO_LARGE;
    if (step == 2) return MACH_RCV_BODY_ERROR | MACH_MSG_VM_SPACE;
    if (step == 3) msg->msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    if (step == 14) return MACH_RCV_PORT_DIED;
    return MACH_MSG_SUCCESS;
}

static boolean_t demux(mach_msg_header_t *in, mach_msg_header_t *out)
{
    mig_reply_header_t *reply = (mig_reply_header_t *)out;
    CHECK(out->msgh_id == in->msgh_id + 100);
    ++dispatched;
    switch (in->msgh_id) {
    case 3: return FALSE; /* fallback MIG_BAD_ID */
    case 5: reply->RetCode = MIG_NO_REPLY; break;
    case 6: reply->RetCode = MIG_DESTROY_REQUEST; break;
    case 7:
        reply->Head.msgh_remote_port = MACH_PORT_NULL;
        reply->Head.msgh_bits = MACH_MSGH_BITS_COMPLEX;
        reply->RetCode = KERN_SUCCESS;
        break;
    case 8: case 10: case 12: reply->RetCode = KERN_SUCCESS; break;
    default: CHECK(0);
    }
    return TRUE;
}

int main(void)
{
    CHECK(mach_msg_server(0, 512, 7) == KERN_INVALID_ARGUMENT);
    CHECK(mach_msg_server(demux, 1, 7) == KERN_INVALID_ARGUMENT);
    CHECK(mach_msg_server(demux, 512, MACH_PORT_NULL) == KERN_INVALID_ARGUMENT);
    init_error = KERN_FAILURE;
    CHECK(mach_msg_server(demux, 512, 7) == KERN_FAILURE && allocs == 0);
    init_error = KERN_SUCCESS;
    fail_alloc = 1;
    CHECK(mach_msg_server(demux, 512, 7) == KERN_RESOURCE_SHORTAGE && frees == 0);
    allocs = 0;
    fail_alloc = 2;
    CHECK(mach_msg_server(demux, 512, 7) == KERN_RESOURCE_SHORTAGE && frees == 1);
    allocs = frees = fail_alloc = 0;
    CHECK(mach_msg_server(demux, 512, 7) == MACH_RCV_PORT_DIED);
    CHECK(allocs == 2 && frees == 2 && step == 14 && destroyed == 6 && dispatched == 7);
    return 0;
}
