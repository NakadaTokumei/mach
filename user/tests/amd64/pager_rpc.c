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
#include <mach/machine/bootstrap_layout.h>

#define PAGER_PAGE 4096UL
#define PAGER_ADDRESS 0x50000000UL
#define PAGER_PATTERN 0x123456789abcdef0UL
#define PAGER_CHANGED 0xfedcba9876543210UL
#define PRIVATE_ADDRESS (PAGER_ADDRESS + PAGER_PAGE)

extern boolean_t memory_object_server(mach_msg_header_t *, mach_msg_header_t *);
extern void _start(void);
static mach_port_t owner, pager, control, object_name;
static unsigned int stage;
static vm_address_t backing;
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

/* These callbacks are only implemented by the independent default pager. */
kern_return_t memory_object_data_write(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count)
{
    (void)object; (void)request; (void)offset; (void)data; (void)count;
    return KERN_INVALID_ARGUMENT;
}

kern_return_t memory_object_data_return(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_offset_t data, mach_msg_type_number_t count,
    boolean_t dirty, boolean_t kernel_copy)
{
    if (stage != 2 || !dirty || kernel_copy ||
        save_page(object, request, offset, data, count)) return KERN_FAILURE;
    if (*(unsigned long *)backing != PAGER_CHANGED) return KERN_FAILURE;
    stage = 3;
    return KERN_SUCCESS;
}

kern_return_t memory_object_lock_completed(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_size_t size)
{
    if (stage != 3 || object != pager || request != control ||
        offset || size != PAGER_PAGE || mach_port_deallocate(owner, request))
        return KERN_FAILURE;
    stage = 4;
    return KERN_SUCCESS;
}

kern_return_t memory_object_data_request(mach_port_t object, mach_port_t request,
    vm_offset_t offset, vm_size_t length, vm_prot_t access)
{
    if (object != pager || request != control || offset != 0 ||
        length != PAGER_PAGE || !(access & VM_PROT_READ) ||
        (stage != 1 && stage != 4)) return KERN_FAILURE;
    vm_address_t source = 0;
    if (vm_allocate(owner, &source, PAGER_PAGE, TRUE)) return KERN_FAILURE;
    for (unsigned i = 0; i < PAGER_PAGE / sizeof(unsigned long); ++i)
        ((unsigned long *)source)[i] = ((unsigned long *)backing)[i];
    if (memory_object_data_supply(request, offset, source, PAGER_PAGE,
        TRUE, VM_PROT_NONE, FALSE, MACH_PORT_NULL) ||
        mach_port_deallocate(owner, request)) return KERN_FAILURE;
    ++stage;
    return KERN_SUCCESS;
}

kern_return_t memory_object_terminate(mach_port_t object, mach_port_t request,
    mach_port_t name)
{
    mach_port_type_t type;
    if (stage != 5 || object != pager || request != control || name != object_name)
        return KERN_FAILURE;
    if (mach_port_type(owner, request, &type) || !(type & MACH_PORT_TYPE_RECEIVE) ||
        mach_port_type(owner, name, &type) || !(type & MACH_PORT_TYPE_RECEIVE) ||
        mach_port_destroy(owner, request) || mach_port_destroy(owner, name)) return KERN_FAILURE;
    ++stage;
    return KERN_SUCCESS;
}

static kern_return_t dispatch(mach_port_t endpoint)
{
    union { mach_msg_header_t head; natural_t words[32]; } in = {0};
    mig_reply_header_t out = {0};
    if (mach_msg(&in.head, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(in), endpoint,
        5000, MACH_PORT_NULL)) return KERN_FAILURE;
    if (!memory_object_server(&in.head, &out.Head)) return KERN_FAILURE;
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
    stage = 0;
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
    if (dispatch(pager) || stage != 1) return 3;
    struct amd64_thread_state state = { .rip = (natural_t)_start,
        .rsp = BOOTSTRAP_STACK_TOP, .cs = 0x23, .ss = 0x1b, .rflags = 0x202, .rdi = 2 };
    if (thread_set_state(thread, AMD64_THREAD_STATE, (thread_state_t)&state,
        AMD64_THREAD_STATE_COUNT) || thread_resume(thread)) return 4;
    if (dispatch(pager) || stage != 2) return 5;
    mach_msg_header_t result = {0};
    if (mach_msg(&result, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(result),
        receive, 3000, MACH_PORT_NULL) || result.msgh_id != 6720) return 6;
    if (memory_object_lock_request(control, 0, PAGER_PAGE, MEMORY_OBJECT_RETURN_DIRTY,
        TRUE, VM_PROT_NONE, pager) || dispatch(pager) || stage != 3 ||
        dispatch(pager) || stage != 4) return 9;
    /* Copy-delay maps a shadow, so no synchronous pager RPC is needed. */
    address = PRIVATE_ADDRESS;
    if (vm_map(child, &address, PAGER_PAGE, 0, FALSE, pager, 0, TRUE,
        VM_PROT_READ | VM_PROT_WRITE, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE)) return 10;
    mach_msg_header_t ack = {0};
    ack.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    ack.msgh_remote_port = result.msgh_remote_port; ack.msgh_id = 6723;
    if (mach_msg(&ack, MACH_SEND_MSG, sizeof(ack), 0, 0, 0, 0) ||
        dispatch(pager) || stage != 5 ||
        mach_msg(&result, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0, sizeof(result),
        receive, 3000, MACH_PORT_NULL) || result.msgh_id != 6724) return 11;
    if (task_terminate(child) || mach_port_deallocate(owner, thread) ||
        mach_port_deallocate(owner, child)) return 7;
    if (dispatch(pager) || stage != 6 || mach_port_destroy(owner, pager) ||
        vm_deallocate(owner, backing, PAGER_PAGE)) return 8;
    return 0;
}
