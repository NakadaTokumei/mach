#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/notify.h>
#include <mach/mig_errors.h>
#include <mach/bootstrap.h>
#include <mach/service_registry.h>
#include "namespace.h"

#define SERVICE_LIMIT 8

struct service_entry {
    service_name_t name;
    mach_port_t port;
};

static struct service_entry services[SERVICE_LIMIT];
static mach_port_t owner, public_endpoint, admin_endpoint, notify_endpoint;
static mach_port_t privileged_host, privileged_device;

extern boolean_t bootstrap_server(mach_msg_header_t *, mach_msg_header_t *);
extern boolean_t service_registry_server(mach_msg_header_t *, mach_msg_header_t *);
extern void mach_msg_destroy(mach_msg_header_t *);

static boolean_t valid_name(const char *name)
{
    if (!name[0]) return FALSE;
    for (unsigned i = 1; i < SERVICE_NAME_LENGTH; ++i)
        if (!name[i]) return TRUE;
    return FALSE;
}

static boolean_t same_name(const char *a, const char *b)
{
    for (unsigned i = 0; i < SERVICE_NAME_LENGTH; ++i) {
        if (a[i] != b[i]) return FALSE;
        if (!a[i]) return TRUE;
    }
    return FALSE;
}

kern_return_t bootstrap_namespace_init(mach_port_t public_port,
    mach_port_t host_priv, mach_port_t device_master)
{
    owner = mach_task_self();
    public_endpoint = public_port;
    privileged_host = host_priv;
    privileged_device = device_master;
    kern_return_t kr = mach_port_allocate(owner, MACH_PORT_RIGHT_RECEIVE,
        &admin_endpoint);
    if (kr != KERN_SUCCESS) return kr;
    kr = mach_port_allocate(owner, MACH_PORT_RIGHT_RECEIVE, &notify_endpoint);
    if (kr != KERN_SUCCESS) {
        (void)mach_port_destroy(owner, admin_endpoint);
        admin_endpoint = MACH_PORT_NULL;
        return kr;
    }
    kr = mach_port_insert_right(owner, admin_endpoint, admin_endpoint,
        MACH_MSG_TYPE_MAKE_SEND);
    if (kr != KERN_SUCCESS) {
        (void)mach_port_destroy(owner, notify_endpoint);
        (void)mach_port_destroy(owner, admin_endpoint);
        admin_endpoint = notify_endpoint = MACH_PORT_NULL;
    }
    return kr;
}

mach_port_t bootstrap_admin_port(void) { return admin_endpoint; }
mach_port_t bootstrap_notify_port(void) { return notify_endpoint; }

/* The caller transfers one existing send uref on success. Each entry owns
 * exactly one such reference and one outstanding dead-name request. */
kern_return_t bootstrap_register(const char *name, mach_port_t service)
{
    struct service_entry *free_entry = 0;
    mach_port_type_t type;
    mach_port_t previous;
    if (!valid_name(name) || !MACH_PORT_VALID(service) ||
        mach_port_type(owner, service, &type) != KERN_SUCCESS ||
        !(type & MACH_PORT_TYPE_SEND) || service == public_endpoint ||
        service == admin_endpoint || service == notify_endpoint ||
        service == privileged_host || service == privileged_device)
        return KERN_INVALID_ARGUMENT;
    for (unsigned i = 0; i < SERVICE_LIMIT; ++i) {
        struct service_entry *entry = &services[i];
        if (!entry->port) {
            if (!free_entry) free_entry = entry;
        } else if (same_name(entry->name, name) || entry->port == service) {
            return KERN_NAME_EXISTS;
        }
    }
    if (!free_entry) return KERN_NO_SPACE;
    kern_return_t kr = mach_port_request_notification(owner, service,
        MACH_NOTIFY_DEAD_NAME, 0, notify_endpoint, MACH_MSG_TYPE_MAKE_SEND_ONCE,
        &previous);
    if (kr != KERN_SUCCESS) return kr;
    /* Do not silently displace a pre-existing notification owner. Restore
     * the previous send-once right before refusing this registration. */
    if (MACH_PORT_VALID(previous)) {
        mach_port_t displaced = MACH_PORT_NULL;
        kr = mach_port_request_notification(owner, service, MACH_NOTIFY_DEAD_NAME,
            0, previous, MACH_MSG_TYPE_MOVE_SEND_ONCE, &displaced);
        if (MACH_PORT_VALID(displaced)) (void)mach_port_deallocate(owner, displaced);
        return kr == KERN_SUCCESS ? KERN_NAME_EXISTS : kr;
    }
    for (unsigned i = 0; i < SERVICE_NAME_LENGTH; ++i) {
        free_entry->name[i] = name[i];
        if (!name[i]) break;
    }
    free_entry->port = service;
    return KERN_SUCCESS;
}

kern_return_t do_bootstrap_privileged_ports(mach_port_t bootstrap,
    mach_port_t *host, mach_port_t *device)
{
    /* The original RPC is capability-gated. Never hand privileged rights
     * to a child merely because it inherited the public bootstrap port. */
    if (bootstrap != admin_endpoint) return KERN_NO_ACCESS;
    *host = privileged_host;
    *device = privileged_device;
    return KERN_SUCCESS;
}

kern_return_t do_service_lookup(mach_port_t bootstrap, service_name_t name,
    mach_port_t *service)
{
    if (bootstrap != public_endpoint || !valid_name(name))
        return KERN_INVALID_ARGUMENT;
    for (unsigned i = 0; i < SERVICE_LIMIT; ++i) {
        struct service_entry *entry = &services[i];
        mach_port_type_t type;
        if (entry->port && same_name(entry->name, name) &&
            mach_port_type(owner, entry->port, &type) == KERN_SUCCESS &&
            (type & MACH_PORT_TYPE_SEND)) {
            *service = entry->port;
            return KERN_SUCCESS;
        }
    }
    return KERN_INVALID_NAME;
}

static void reap_service(const mach_dead_name_notification_t *event)
{
    if (event->not_header.msgh_id != MACH_NOTIFY_DEAD_NAME ||
        event->not_header.msgh_size != sizeof(*event)) return;
    for (unsigned i = 0; i < SERVICE_LIMIT; ++i) {
        struct service_entry *entry = &services[i];
        if (entry->port == event->not_port) {
            /* Kernel adds one dead-name uref to the entry's existing uref. */
            (void)mach_port_mod_refs(owner, entry->port,
                MACH_PORT_RIGHT_DEAD_NAME, -2);
            *entry = (struct service_entry){0};
            return;
        }
    }
}

boolean_t bootstrap_namespace_dispatch(mach_msg_header_t *request)
{
    union { mach_msg_header_t head; mig_reply_header_t error; natural_t words[32]; } reply = {0};
    if (request->msgh_local_port == notify_endpoint) {
        reap_service((const mach_dead_name_notification_t *)request);
        return TRUE;
    }
    if (request->msgh_local_port != public_endpoint &&
        request->msgh_local_port != admin_endpoint) return FALSE;
    if (request->msgh_id == 1000000)
        (void)bootstrap_server(request, &reply.head);
    else
        (void)service_registry_server(request, &reply.head);
    /* Generated MIG replies copy send rights from the registry; malformed
     * requests must not retain received body rights or OOL allocations. */
    if (!(reply.head.msgh_bits & MACH_MSGH_BITS_COMPLEX) &&
        reply.error.RetCode != KERN_SUCCESS) {
        request->msgh_remote_port = MACH_PORT_NULL;
        mach_msg_destroy(request);
    }
    if (MACH_PORT_VALID(reply.head.msgh_remote_port)) {
        mach_msg_return_t mr = mach_msg(&reply.head, MACH_SEND_MSG | MACH_SEND_TIMEOUT,
            reply.head.msgh_size, 0, MACH_PORT_NULL, 0, MACH_PORT_NULL);
        if (mr != MACH_MSG_SUCCESS) mach_msg_destroy(&reply.head);
    }
    return TRUE;
}
