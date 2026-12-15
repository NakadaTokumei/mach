#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/machine/bootstrap_layout.h>
#include "launcher.h"
#include "service_startup.h"

/* Only the supervisor has host privilege. The pager receives its own
 * endpoint and a temporary status capability, not the host/device ports. */
unsigned int default_pager_launch(mach_port_t task, mach_port_t host_priv,
    struct service_startup *startup)
{
    if (service_startup_prepare(task, startup)) return 1;
    if (bootstrap_launch_task(task, DEFAULT_PAGER_ENTRY, DEFAULT_PAGER_TOP,
        startup->receive, &startup->thread) || service_startup_wait(startup, SERVICE_READY)) {
        service_startup_abort(startup);
        return 2;
    }
    /* The service owns the receive right; the generated AMD64 client
     * copies our send right into the original default-manager RPC. */
    mach_port_t public_host = mach_host_self();
    mach_port_t old = startup->endpoint;
    kern_return_t denied = vm_set_default_memory_manager(public_host, &old);
    kern_return_t release = mach_port_deallocate(mach_task_self(), public_host);
    if (denied != KERN_INVALID_HOST || old != startup->endpoint || release) {
        service_startup_abort(startup);
        return 3;
    }
    old = startup->endpoint;
    if (vm_set_default_memory_manager(host_priv, &old) || old != MACH_PORT_NULL) {
        service_startup_abort(startup);
        return 4;
    }
    old = MACH_PORT_NULL;
    if (vm_set_default_memory_manager(host_priv, &old) || old != startup->endpoint ||
        mach_port_deallocate(mach_task_self(), old)) return 5;
    return 0;
}
