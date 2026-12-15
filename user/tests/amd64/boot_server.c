/* Independent CPL3 service fixture. Uses only the public bootstrap right. */
#include <mach.h>
#include <mach/mig_errors.h>
#include <mach/task_special_ports.h>
#include <mach/mig_support.h>
#include <mach/bootstrap.h>
#include <mach/service_registry.h>

static _Noreturn void wait_forever(mach_port_t port)
{
    mach_msg_header_t request;
    for (;;) (void)mach_msg(&request, MACH_RCV_MSG, 0, sizeof(request),
        port, 0, MACH_PORT_NULL);
}

/* MIG-style echo: valid requests get a standard success reply; unknown
 * IDs are rejected through the same common server loop. */
static boolean_t echo_demux(mach_msg_header_t *request, mach_msg_header_t *reply)
{
    mig_reply_header_t *result = (mig_reply_header_t *)reply;
    mig_reply_setup(request, reply);
    if (request->msgh_id != 6810) {
        result->RetCode = MIG_BAD_ID;
        return FALSE;
    }
    if (request->msgh_size != sizeof(*request) ||
        (request->msgh_bits & MACH_MSGH_BITS_COMPLEX) ||
        MACH_MSGH_BITS_REMOTE(request->msgh_bits) != MACH_MSG_TYPE_PORT_SEND_ONCE) {
        result->RetCode = MIG_BAD_ARGUMENTS;
        return TRUE;
    }
    result->RetCode = KERN_SUCCESS;
    return TRUE;
}

_Noreturn void boot_server_main(mach_port_t receive)
{
    mig_init(0);
    if (mach_init()) wait_forever(receive);
    mach_port_t self = mach_task_self(), bootstrap, host, device, service;
    service_name_t name = "test.echo";
    service_name_t missing = "test.absent";
    if (task_get_bootstrap_port(self, &bootstrap) ||
        bootstrap_privileged_ports(bootstrap, &host, &device) != KERN_NO_ACCESS ||
        service_lookup(bootstrap, missing, &service) != KERN_INVALID_NAME ||
        service_lookup(bootstrap, name, &service) || service != receive ||
        mach_port_deallocate(self, service)) wait_forever(receive);
    (void)mach_msg_server(echo_demux, 512, receive);
    wait_forever(receive);
}
