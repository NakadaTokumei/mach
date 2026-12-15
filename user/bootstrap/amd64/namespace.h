#ifndef AMD64_BOOTSTRAP_NAMESPACE_H
#define AMD64_BOOTSTRAP_NAMESPACE_H
#include <mach/message.h>
#include <mach/service_registry_types.h>

/* All operations are serialized by the bootstrap receive loop. Registration
 * is local to the supervisor; public clients receive lookup rights only. */
kern_return_t bootstrap_namespace_init(mach_port_t public_port,
    mach_port_t host_priv, mach_port_t device_master);
mach_port_t bootstrap_admin_port(void);
mach_port_t bootstrap_notify_port(void);
kern_return_t bootstrap_register(const char *name, mach_port_t service);
boolean_t bootstrap_namespace_dispatch(mach_msg_header_t *request);
#endif
