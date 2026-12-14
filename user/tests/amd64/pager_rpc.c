/* Bounded RAM-backed pager fixture, using original MIG callbacks.
 * No global memory-pressure daemon or historical disk pager yet. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/memory_object.h>
#include <mach/mig_errors.h>
#include <mach/mig_support.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>

#define PAGER_PAGE 4096UL
#define PAGER_ADDRESS 0x50000000UL
#define PAGER_PATTERN 0x123456789abcdef0UL
#define PAGER_CHANGED 0xfedcba9876543210UL
#define PRIVATE_ADDRESS (PAGER_ADDRESS + PAGER_PAGE)

extern boolean_t memory_object_server(mach_msg_header_t *, mach_msg_header_t *);
extern boolean_t memory_object_default_server(mach_msg_header_t *, mach_msg_header_t *);
extern void _start(void);
static mach_port_t owner, pager, control, object_name;
static unsigned int stage;
static boolean_t internal;
static vm_address_t backing;
static mach_port_t manager, manager_set;
/* Fixed storage budget; this is a RAM pager, not a swap device. No global
 * pressure daemon is started until a non-recursive backing store exists. */
#define DMM_OBJECTS 8U
#define DMM_SLOTS 32U
struct dmm_object {
    mach_port_t object, control, name;
    vm_size_t size;
};
struct dmm_slot { mach_port_t object; vm_offset_t offset; };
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


kern_return_t memory_object_init(mach_port_t object, mach_port_t request,
    mach_port_t name, vm_size_t page_size)
{
    if (stage != 0 || object != pager || page_size != PAGER_PAGE ||
        !MACH_PORT_VALID(request) || !MACH_PORT_VALID(name)) return KERN_FAILURE;
    control = request;
    object_name = name;
    if (memory_object_ready(control, FALSE, MEMORY_OBJECT_COPY_DELAY)) return KERN_FAILURE;
    boolean_t ready = FALSE, cache = TRUE;
    memory_object_copy_strategy_t strategy;
    if (memory_object_get_attributes(control, &ready, &cache, &strategy) ||
        !ready || cache || strategy != MEMORY_OBJECT_COPY_DELAY) return KERN_FAILURE;
    ++stage;
    return KERN_SUCCESS;
}

/* Backing is allocated and touched before we accept a default object.
 * The incoming page may be laundry/wired: copy it, then release the OOL
 * mapping promptly rather than retaining a kernel pageout page. */
static kern_return_t save_page(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count)
{
    if (object != pager || request != control || offset != 0 ||
        count != PAGER_PAGE || !backing) return KERN_FAILURE;
    for (unsigned i = 0; i < PAGER_PAGE / sizeof(unsigned long); ++i)
        ((unsigned long *)backing)[i] = ((volatile unsigned long *)data)[i];
    if (vm_deallocate(owner, data, count) || mach_port_deallocate(owner, request))
        return KERN_FAILURE;
    return KERN_SUCCESS;
}

kern_return_t memory_object_create(mach_port_t old, mach_port_t object,
    vm_size_t size, mach_port_t request, mach_port_t name, vm_size_t page_size)
{
    if (!internal || old != manager || !size || (size & (PAGER_PAGE - 1)) ||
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
    if (!internal || !o || o->control != request || (offset & (PAGER_PAGE - 1)) ||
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

kern_return_t memory_object_data_return(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count,
    boolean_t dirty, boolean_t kernel_copy)
{
    if (internal || stage != 2 || !dirty || kernel_copy ||
        save_page(object, request, offset, data, count)) return KERN_FAILURE;
    if (*(unsigned long *)backing != PAGER_CHANGED) return KERN_FAILURE;
    stage = 3;
    return KERN_SUCCESS;
}

kern_return_t memory_object_lock_completed(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_size_t size)
{
    if (internal || stage != 3 || object != pager || request != control ||
        offset || size != PAGER_PAGE || mach_port_deallocate(owner, request))
        return KERN_FAILURE;
    stage = 4;
    return KERN_SUCCESS;
}

kern_return_t memory_object_data_request(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_size_t length, vm_prot_t access)
{
    vm_address_t saved = backing;
    if (internal) {
        struct dmm_object *o = find_object(object);
        if (!o || o->control != request || (offset & (PAGER_PAGE - 1)) ||
            offset >= o->size || length != PAGER_PAGE) return KERN_FAILURE;
        int slot = find_slot(object, offset);
        if (slot < 0) {
            kern_return_t kr = memory_object_data_unavailable(request, offset, length);
            kern_return_t release = mach_port_deallocate(owner, request);
            return kr ? kr : release;
        }
        saved = pool + (vm_offset_t)slot * PAGER_PAGE;
    } else if (object != pager || request != control || offset != 0 ||
        length != PAGER_PAGE || !(access & VM_PROT_READ) ||
        (stage != 1 && stage != 4)) return KERN_FAILURE;
    vm_address_t source = 0;
    if (vm_allocate(owner, &source, PAGER_PAGE, TRUE)) return KERN_FAILURE;
    for (unsigned i = 0; i < PAGER_PAGE / sizeof(unsigned long); ++i)
        ((unsigned long *)source)[i] = ((unsigned long *)saved)[i];
    if (memory_object_data_supply(request, offset, source, PAGER_PAGE,
        TRUE, VM_PROT_NONE, FALSE, MACH_PORT_NULL) ||
        mach_port_deallocate(owner, request)) return KERN_FAILURE;
    if (!internal) ++stage;
    return KERN_SUCCESS;
}

kern_return_t memory_object_terminate(mach_port_t object, mach_port_t request,
    mach_port_t name)
{
    mach_port_type_t type;
    struct dmm_object *o = internal ? find_object(object) : 0;
    if (internal ? (!o || request != o->control || name != o->name) :
        (stage != 5 || object != pager || request != control || name != object_name))
        return KERN_FAILURE;
    if (mach_port_type(owner, request, &type) || !(type & MACH_PORT_TYPE_RECEIVE) ||
        mach_port_type(owner, name, &type) || !(type & MACH_PORT_TYPE_RECEIVE) ||
        mach_port_destroy(owner, request) || mach_port_destroy(owner, name)) return KERN_FAILURE;
    if (internal) {
        if (mach_port_destroy(owner, object)) return KERN_FAILURE;
        clear_object(o);
    } else ++stage;
    return KERN_SUCCESS;
}

static kern_return_t dispatch(mach_port_t endpoint, boolean_t is_default)
{
    union { mach_msg_header_t head; natural_t words[32]; } in = {0};
    mig_reply_header_t out = {0};
    if (mach_msg(&in.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(in), endpoint,
        5000, MACH_PORT_NULL)) return KERN_FAILURE;
    if (!(is_default ? memory_object_default_server(&in.head, &out.Head) :
        memory_object_server(&in.head, &out.Head))) return KERN_FAILURE;
    return out.RetCode;
}

static kern_return_t allocate_backing(void)
{
    backing = 0;
    if (vm_allocate(owner, &backing, PAGER_PAGE, TRUE)) return KERN_FAILURE;
    for (unsigned i = 0; i < PAGER_PAGE / sizeof(unsigned long); ++i)
        ((volatile unsigned long *)backing)[i] = 0;
    return KERN_SUCCESS;
}

/* The boot supervisor triggers explicit pageout after this registration.
 * Both the manager endpoint and per-object ports live in an original port set. */
unsigned int default_pager_start(mach_port_t host_priv)
{
    internal = TRUE; stage = 0; owner = mach_task_self();
    manager = mach_reply_port();
    pool = 0;
    if (!MACH_PORT_VALID(manager) ||
        vm_allocate(owner, &pool, DMM_SLOTS * PAGER_PAGE, TRUE) ||
        mach_port_allocate(owner, MACH_PORT_RIGHT_PORT_SET, &manager_set) ||
        mach_port_move_member(owner, manager, manager_set)) return 1;
    for (unsigned i = 0; i < DMM_SLOTS; ++i)
        *(volatile unsigned long *)(pool + i * PAGER_PAGE) = 0;
    mach_port_t old = manager;
    if (vm_set_default_memory_manager(mach_host_self(), &old) != KERN_INVALID_HOST) return 2;
    old = manager;
    if (vm_set_default_memory_manager(host_priv, &old) || old != MACH_PORT_NULL) return 3;
    old = MACH_PORT_NULL;
    if (vm_set_default_memory_manager(host_priv, &old) || old != manager ||
        mach_port_deallocate(owner, old)) return 4;
    return 0;
}

static kern_return_t dmm_dispatch(mach_msg_header_t *in)
{
    mig_reply_header_t out = {0};
    boolean_t handled = in->msgh_id >= 2250 && in->msgh_id < 2253 ?
        memory_object_default_server(in, &out.Head) : memory_object_server(in, &out.Head);
    return handled ? out.RetCode : KERN_FAILURE;
}

unsigned int default_pager_check(void)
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

kern_return_t default_pager_join(mach_port_t bootstrap)
{
    return mach_port_move_member(owner, bootstrap, manager_set);
}

_Noreturn void default_pager_serve(mach_port_t bootstrap)
{
    for (;;) {
        union { mach_msg_header_t head; natural_t words[32]; } in = {0};
        if (mach_msg(&in.head, MACH_RCV_MSG, 0, sizeof(in), manager_set, 0, MACH_PORT_NULL)) continue;
        if (in.head.msgh_local_port == bootstrap) {
            if (in.head.msgh_size == sizeof(in.head) &&
                MACH_MSGH_BITS_REMOTE(in.head.msgh_bits) == MACH_MSG_TYPE_PORT_SEND_ONCE) {
                mach_msg_header_t reply = {0};
                reply.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
                reply.msgh_remote_port = in.head.msgh_remote_port;
                reply.msgh_id = in.head.msgh_id + 100;
                (void)mach_msg(&reply, MACH_SEND_MSG, sizeof(reply), 0, 0, 0, 0);
            }
        } else (void)dmm_dispatch(&in.head);
    }
}

/* Called in the child after a real CPL3 demand fault. */
_Noreturn void pager_child_main(void)
{
    mach_port_t bootstrap;
    mach_port_t self = mach_task_self();
    if (task_get_bootstrap_port(self, &bootstrap)) bootstrap = MACH_PORT_NULL;
    volatile unsigned long *page = (void *)PAGER_ADDRESS;
    mach_msg_header_t msg = {0};
    mach_port_t wait = mach_reply_port();
    boolean_t initial = page[0] == PAGER_PATTERN && page[511] == ~PAGER_PATTERN;
    page[0] = PAGER_CHANGED;
    msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, MACH_MSG_TYPE_MAKE_SEND_ONCE);
    msg.msgh_remote_port = bootstrap; msg.msgh_local_port = wait;
    msg.msgh_id = initial ? 6720 : 6721;
    if (!mach_msg(&msg, MACH_SEND_MSG | MACH_RCV_MSG, sizeof(msg), sizeof(msg), wait, 0, 0) &&
        msg.msgh_id == 6723) {
        volatile unsigned long *priv = (void *)PRIVATE_ADDRESS;
        boolean_t ok = page[0] == PAGER_CHANGED && page[511] == ~PAGER_PATTERN &&
            priv[0] == PAGER_CHANGED;
        priv[0] = PAGER_PATTERN;
        ok = ok && page[0] == PAGER_CHANGED && priv[0] == PAGER_PATTERN;
        msg = (mach_msg_header_t){0};
        msg.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
        msg.msgh_remote_port = bootstrap; msg.msgh_id = ok ? 6724 : 6725;
        (void)mach_msg(&msg, MACH_SEND_MSG, sizeof(msg), 0, 0, 0, 0);
    }
    for (;;) (void)mach_msg(&msg, MACH_RCV_MSG, 0, sizeof(msg), wait, 0, 0);
}

unsigned int pager_rpc_check(mach_port_t receive)
{
    owner = mach_task_self();
    stage = 0; internal = FALSE;
    if (allocate_backing()) return 1;
    ((unsigned long *)backing)[0] = PAGER_PATTERN;
    ((unsigned long *)backing)[511] = ~PAGER_PATTERN;
    pager = mach_reply_port();
    /* Create a send uref on our receive name using the original inline
     * MAKE_SEND disposition (no new port RPC is necessary). */
    struct { mach_msg_header_t head; mach_msg_type_t type; mach_port_t right; } m = {0};
    m.head.msgh_bits = MACH_MSGH_BITS_COMPLEX | MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    m.head.msgh_remote_port = pager;
    m.head.msgh_id = 6722;
    m.type = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_MAKE_SEND,
        .msgt_size = 64, .msgt_number = 1, .msgt_inline = 1 };
    m.right = pager;
    if (mach_msg(&m.head, MACH_SEND_MSG, sizeof(m), 0, 0, 0, 0) ||
        mach_msg(&m.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(m), pager, 3000, 0) ||
        m.right != pager || m.type.msgt_name != MACH_MSG_TYPE_PORT_SEND) return 1;
    mach_port_t child, thread;
    vm_address_t address = PAGER_ADDRESS;
    if (task_create(owner, TRUE, &child) || thread_create(child, &thread) ||
        vm_map(child, &address, PAGER_PAGE, 0, FALSE, pager, 0, FALSE,
            VM_PROT_READ | VM_PROT_WRITE, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE) || address != PAGER_ADDRESS) return 2;
    if (dispatch(pager, FALSE) || stage != 1) return 3;
    struct amd64_thread_state state = { .rip = (natural_t)_start,
        .rsp = 0x4000c000UL, .cs = 0x23, .ss = 0x1b, .rflags = 0x202, .rdi = 2 };
    if (thread_set_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT) || thread_resume(thread)) return 4;
    if (dispatch(pager, FALSE) || stage != 2) return 5;
    mach_msg_header_t result = {0};
    if (mach_msg(&result, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(result),
        receive, 3000, MACH_PORT_NULL) || result.msgh_id != 6720) return 6;
    if (memory_object_lock_request(control, 0, PAGER_PAGE, MEMORY_OBJECT_RETURN_DIRTY,
        TRUE, VM_PROT_NONE, pager) || dispatch(pager, FALSE) || stage != 3 ||
        dispatch(pager, FALSE) || stage != 4) return 9;
    /* Copy-delay maps a shadow, so no synchronous pager RPC is needed. */
    address = PRIVATE_ADDRESS;
    if (vm_map(child, &address, PAGER_PAGE, 0, FALSE, pager, 0, TRUE,
        VM_PROT_READ | VM_PROT_WRITE, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE)) return 10;
    mach_msg_header_t ack = {0};
    ack.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    ack.msgh_remote_port = result.msgh_remote_port; ack.msgh_id = 6723;
    if (mach_msg(&ack, MACH_SEND_MSG, sizeof(ack), 0, 0, 0, 0) ||
        dispatch(pager, FALSE) || stage != 5 ||
        mach_msg(&result, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(result),
        receive, 3000, MACH_PORT_NULL) || result.msgh_id != 6724) return 11;
    if (task_terminate(child) || mach_port_deallocate(owner, thread) ||
        mach_port_deallocate(owner, child)) return 7;
    if (dispatch(pager, FALSE) || stage != 6 || mach_port_destroy(owner, pager) ||
        vm_deallocate(owner, backing, PAGER_PAGE)) return 8;
    return 0;
}
