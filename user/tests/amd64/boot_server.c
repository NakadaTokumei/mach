/* Independent CPL3 service fixture. Uses only the public bootstrap right. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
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

_Noreturn void boot_server_main(mach_port_t receive)
{
    mig_init(0);
    mach_port_t self = mach_task_self(), bootstrap, host, device, service;
    service_name_t name = "test.echo";
    service_name_t missing = "test.absent";
    if (task_get_bootstrap_port(self, &bootstrap) ||
        bootstrap_privileged_ports(bootstrap, &host, &device) != KERN_NO_ACCESS ||
        service_lookup(bootstrap, missing, &service) != KERN_INVALID_NAME ||
        service_lookup(bootstrap, name, &service) || service != receive ||
        mach_port_deallocate(self, service)) wait_forever(receive);
    mach_msg_header_t request = {0};
    if (mach_msg(&request, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(request),
        receive, 5000, MACH_PORT_NULL) || request.msgh_id != 6810 ||
        MACH_MSGH_BITS_REMOTE(request.msgh_bits) != MACH_MSG_TYPE_PORT_SEND_ONCE)
        wait_forever(receive);
    mach_msg_header_t reply = {0};
    reply.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    reply.msgh_remote_port = request.msgh_remote_port;
    reply.msgh_id = 6811;
    (void)mach_msg(&reply, MACH_SEND_MSG, sizeof(reply), 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
    wait_forever(receive);
}
