/* Bounded RAM-backed default memory manager, in its own task. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/memory_object.h>
#include <mach/mig_errors.h>
#include <mach/mig_support.h>
#include "service_startup.h"

#define PAGER_PAGE 4096UL
/* Bounded backing store; do not enable global pressure reclamation until
 * the pager's own working set is wired or otherwise non-recursive. */
static mach_port_t owner, manager, manager_set;
extern boolean_t memory_object_server(mach_msg_header_t *, mach_msg_header_t *);
extern boolean_t memory_object_default_server(mach_msg_header_t *, mach_msg_header_t *);

#define DMM_OBJECTS 8U
#define DMM_SLOTS 32U
struct dmm_object {
    mach_port_t object, control, name;
    vm_size_t size;
};
struct dmm_slot {
    mach_port_t object;
    vm_offset_t offset;
};
static struct dmm_object objects[DMM_OBJECTS];
static struct dmm_slot slots[DMM_SLOTS];
static vm_address_t pool;

static struct dmm_object *find_object(mach_port_t object)
{
    for (unsigned i = 0; i < DMM_OBJECTS; ++i)
        if (objects[i].object == object && MACH_PORT_VALID(object)) return &objects[i];
    return 0;
}

static int find_slot(mach_port_t object, vm_offset_t offset)
{
    for (unsigned i = 0; i < DMM_SLOTS; ++i)
        if (slots[i].object == object && slots[i].offset == offset) return (int)i;
    return -1;
}

static void clear_object(struct dmm_object *o)
{
    for (unsigned i = 0; i < DMM_SLOTS; ++i)
        if (slots[i].object == o->object) slots[i] = (struct dmm_slot){0};
    *o = (struct dmm_object){0};
}

static kern_return_t abort_object(struct dmm_object *o)
{
    mach_port_t object = o->object, request = o->control, name = o->name;
    clear_object(o);
    /* Destroy the transferred receive right; the original kernel
     * vm_object_destroy aborts outstanding requests. This is a fatal
     * backing-store failure, not a successful writeback. */
    (void)mach_port_destroy(owner, object);
    (void)mach_port_deallocate(owner, request);
    (void)mach_port_deallocate(owner, name);
    return KERN_RESOURCE_SHORTAGE;
}

kern_return_t memory_object_create(mach_port_t old, mach_port_t object,
    vm_size_t size, mach_port_t request, mach_port_t name, vm_size_t page_size)
{
    if (old != manager || !size || (size & (PAGER_PAGE - 1)) ||
        page_size != PAGER_PAGE || !MACH_PORT_VALID(object) ||
        !MACH_PORT_VALID(request) || !MACH_PORT_VALID(name) || find_object(object))
        return KERN_FAILURE;
    for (unsigned i = 0; i < DMM_OBJECTS; ++i) {
        if (!objects[i].object) {
            objects[i] = (struct dmm_object){object, request, name, size};
            if (mach_port_move_member(owner, object, manager_set))
                return abort_object(&objects[i]);
            return KERN_SUCCESS;
        }
    }
    /* The create message is one-way. Reject by destroying the new pager
     * receive right rather than silently leaving a fault blocked. */
    (void)mach_port_destroy(owner, object);
    (void)mach_port_deallocate(owner, request);
    (void)mach_port_deallocate(owner, name);
    return KERN_RESOURCE_SHORTAGE;
}

static kern_return_t dmm_write(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count,
    boolean_t initialize)
{
    struct dmm_object *o = find_object(object);
    if (!o || o->control != request || (offset & (PAGER_PAGE - 1)) ||
        offset >= o->size || count != PAGER_PAGE) return KERN_FAILURE;
    int slot = find_slot(object, offset);
    if (slot < 0) {
        for (unsigned i = 0; i < DMM_SLOTS; ++i)
            if (!slots[i].object) { slot = (int)i; break; }
        if (slot >= 0) {
            slots[slot] = (struct dmm_slot){object, offset};
            initialize = FALSE;
        }
    }
    if (slot >= 0 && !initialize) {
        unsigned long *dst = (void *)(pool + (vm_offset_t)slot * PAGER_PAGE);
        for (unsigned i = 0; i < PAGER_PAGE / sizeof(unsigned long); ++i)
            dst[i] = ((volatile unsigned long *)data)[i];
    }
    if (vm_deallocate(owner, data, count) || mach_port_deallocate(owner, request))
        return KERN_FAILURE;
    return slot < 0 ? abort_object(o) : KERN_SUCCESS;
}

kern_return_t memory_object_data_write(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count)
{
    return dmm_write(object, request, offset, data, count, FALSE);
}

kern_return_t memory_object_data_initialize(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count)
{
    return dmm_write(object, request, offset, data, count, TRUE);
}

/* The default manager receives create, write, request and terminate.
 * External-pager-only callbacks are not valid on its object ports. */
kern_return_t memory_object_init(mach_port_t object, mach_port_t request,
    mach_port_t name, vm_size_t page_size)
{
    (void)object; (void)request; (void)name; (void)page_size;
    return KERN_INVALID_ARGUMENT;
}

kern_return_t memory_object_data_return(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count,
    boolean_t dirty, boolean_t kernel_copy)
{
    (void)object; (void)request; (void)offset; (void)data; (void)count;
    (void)dirty; (void)kernel_copy;
    return KERN_INVALID_ARGUMENT;
}

kern_return_t memory_object_lock_completed(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_size_t size)
{
    (void)object; (void)request; (void)offset; (void)size;
    return KERN_INVALID_ARGUMENT;
}

kern_return_t memory_object_data_request(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_size_t length, vm_prot_t access)
{
    (void)access;
    struct dmm_object *o = find_object(object);
    if (!o || o->control != request || (offset & (PAGER_PAGE - 1)) ||
        offset >= o->size || length != PAGER_PAGE) return KERN_FAILURE;
    int slot = find_slot(object, offset);
    kern_return_t kr;
    if (slot < 0) {
        kr = memory_object_data_unavailable(request, offset, length);
    } else {
        vm_address_t source = 0;
        kr = vm_allocate(owner, &source, PAGER_PAGE, TRUE);
        if (kr != KERN_SUCCESS) return abort_object(o);
        const unsigned long *saved = (void *)(pool + (vm_offset_t)slot * PAGER_PAGE);
        for (unsigned i = 0; i < PAGER_PAGE / sizeof(unsigned long); ++i)
            ((unsigned long *)source)[i] = saved[i];
        kr = memory_object_data_supply(request, offset, source, PAGER_PAGE,
            TRUE, VM_PROT_NONE, FALSE, MACH_PORT_NULL);
        if (kr != KERN_SUCCESS) {
            (void)vm_deallocate(owner, source, PAGER_PAGE);
        }
    }
    kern_return_t release = mach_port_deallocate(owner, request);
    if (kr != KERN_SUCCESS) return abort_object(o);
    return release;
}

kern_return_t memory_object_terminate(mach_port_t object, mach_port_t request,
    mach_port_t name)
{
    struct dmm_object *o = find_object(object);
    mach_port_type_t type;
    if (!o || request != o->control || name != o->name) return KERN_FAILURE;
    if (mach_port_type(owner, request, &type) || !(type & MACH_PORT_TYPE_RECEIVE) ||
        mach_port_type(owner, name, &type) || !(type & MACH_PORT_TYPE_RECEIVE) ||
        mach_port_destroy(owner, request) || mach_port_destroy(owner, name) ||
        mach_port_destroy(owner, object)) return KERN_FAILURE;
    clear_object(o);
    return KERN_SUCCESS;
}

static kern_return_t prepare(mach_port_t receive)
{
    owner = mach_task_self();
    manager = receive;
    if (!MACH_PORT_VALID(manager) ||
        vm_allocate(owner, &pool, DMM_SLOTS * PAGER_PAGE, TRUE) ||
        mach_port_allocate(owner, MACH_PORT_RIGHT_PORT_SET, &manager_set) ||
        mach_port_move_member(owner, manager, manager_set)) return KERN_FAILURE;
    for (unsigned i = 0; i < DMM_SLOTS; ++i)
        *(volatile unsigned long *)(pool + i * PAGER_PAGE) = 0;
    return KERN_SUCCESS;
}

static kern_return_t dmm_dispatch(mach_msg_header_t *in)
{
    mig_reply_header_t out = {0};
    boolean_t handled = in->msgh_id >= 2250 && in->msgh_id < 2253 ?
        memory_object_default_server(in, &out.Head) : memory_object_server(in, &out.Head);
    if (!handled || out.RetCode == MIG_BAD_ARGUMENTS) {
        extern void mach_msg_destroy(mach_msg_header_t *);
        mach_msg_destroy(in);
    }
    return handled ? out.RetCode : KERN_FAILURE;
}

static unsigned int default_pager_check(void)
{
    const mach_msg_id_t expected[] = {2250, 2205, 2203, 2203, 2201};
    for (unsigned i = 0; i < sizeof(expected) / sizeof(*expected); ++i) {
        union { mach_msg_header_t head; natural_t words[32]; } in = {0};
        if (mach_msg(&in.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(in), manager_set,
            5000, MACH_PORT_NULL) || in.head.msgh_id != expected[i] || dmm_dispatch(&in.head))
            return 5 + i;
    }
    for (unsigned i = 0; i < DMM_OBJECTS; ++i) if (objects[i].object) return 10;
    for (unsigned i = 0; i < DMM_SLOTS; ++i) if (slots[i].object) return 11;
    return 0;
}

_Noreturn void service_main(mach_port_t receive)
{
    mig_init(0);
    mach_port_t report = service_startup_report();
    if (prepare(receive) || service_send_status(report, SERVICE_READY))
        service_park();
    unsigned int result = default_pager_check();
    if (service_send_status(report, result ? SERVICE_FAILED + result : SERVICE_COMPLETE) || result)
        service_park();
    (void)mach_port_deallocate(owner, report);
    for (;;) {
        union { mach_msg_header_t head; natural_t words[32]; } in = {0};
        if (mach_msg(&in.head, MACH_RCV_MSG, 0, sizeof(in), manager_set, 0, MACH_PORT_NULL))
            continue;
        (void)dmm_dispatch(&in.head);
    }
}
