/* No source-tree include paths or libc. This is a link-only fixture, not a CRT. */
#include <mach.h>
#include <mach_error.h>
#include <mach/mig_support.h>
#include <mach/mig_errors.h>
#include <mach/exception.h>
#include <mach/exc.h>
#include <mach/bootstrap.h>
#include <mach/service_registry.h>
#include <mach/pager_callbacks.h>
#include <mach/default_pager_callbacks.h>
#include <device/device.h>

_Static_assert(sizeof(natural_t) == 8, "LP64 Mach words");
_Static_assert(sizeof(mach_msg_header_t) == 40, "LP64 Mach message header");
_Static_assert(sizeof(struct amd64_float_state) == 512, "FXSAVE ABI");

static boolean_t demux(mach_msg_header_t *in, mach_msg_header_t *out)
{
    mig_reply_setup(in, out);
    ((mig_reply_header_t *)out)->RetCode = MIG_BAD_ID;
    return FALSE;
}

void _start(void)
{
    mach_port_t port;
    if (mach_init() == KERN_SUCCESS && mach_error_string(KERN_SUCCESS) &&
        mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) == KERN_SUCCESS)
        (void)mach_msg_server(demux, 4096, port);
    for (;;) {}
}
