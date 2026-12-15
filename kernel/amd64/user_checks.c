/* Phase 6.2/6.3: CPL3, Mach traps, copies and user AST.
 * The Linux model exercises ordinary trap calls, never executes IRETQ. */
#include <machine/cpu.h>
#include <machine/console.h>
#include <machine/user.h>
#include <machine/mach_pmap.h>
#include <machine/machspl.h>
#include <machine/irq.h>
#include <kern/time_out.h>
#include <mach/message.h>
#include <mach/exception.h>
#include <mach/mig_errors.h>
#include <mach/task_special_ports.h>
#include <mach/thread_special_ports.h>
#include <stddef.h>
#include <ipc/ipc_space.h>
#include <ipc/ipc_port.h>
#include <ipc/ipc_kmsg.h>
extern mach_msg_return_t mach_msg_send_from_kernel(mach_msg_header_t *, mach_msg_size_t);
extern kern_return_t mach_port_type(ipc_space_t, mach_port_t, mach_port_type_t *);
#include <kern/task.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <vm/vm_map.h>
#include <vm/vm_page.h>
#include <vm/vm_object.h>
#include <mach/thread_status.h>
#include <mach/vm_param.h>

extern _Noreturn void amd64_vm_boot_fail(const char *message);
extern boolean_t vm_map_lookup_entry(vm_map_t, vm_offset_t, vm_map_entry_t *);
extern kern_return_t vm_allocate(vm_map_t, vm_offset_t *, vm_size_t, boolean_t);
extern kern_return_t vm_fault(vm_map_t, vm_offset_t, vm_prot_t,
    boolean_t, boolean_t, void (*)(void));
extern kern_return_t vm_protect(vm_map_t, vm_offset_t, vm_size_t, boolean_t, vm_prot_t);
extern void thread_doswapin(thread_t);
extern void thread_start(thread_t, continuation_t);
extern const unsigned char amd64_user_probe_start[], amd64_user_probe_end[];
extern const unsigned char amd64_user_probe_gp[], amd64_user_probe_after_gp[];
extern const unsigned char amd64_user_probe_pf[], amd64_user_probe_after_pf[];

/* Keep the relocatable assembly probe's LP64 header offsets honest. */
_Static_assert(sizeof(mach_msg_header_t) == 40, "probe message size");
_Static_assert(offsetof(mach_msg_header_t, msgh_remote_port) == 8 &&
    offsetof(mach_msg_header_t, msgh_local_port) == 16 &&
    offsetof(mach_msg_header_t, msgh_id) == 32, "probe message offsets");

static task_t user_task, cow_parent;
static vm_offset_t cow_parent_pa;
static thread_t user_thread;
static unsigned int progress;
static vm_offset_t code_va, stack_va, stack_top;
static vm_offset_t stack_pa;
#ifndef AMD64_VM_NATIVE_TEST
static int ast_armed;
static void wake_test(void *arg) { thread_wakeup((event_t)arg); }
static void ast_watchdog(void *arg)
{
    (void)arg;
    amd64_vm_boot_fail("user AST watchdog");
}
static void user_watchdog(void *arg)
{
    (void)arg;
    amd64_vm_boot_fail("user probe / fault watchdog");
}
#endif

static void require(int ok, const char *message)
{
    if (!ok)
        amd64_vm_boot_fail(message);
}

/* Test the original thread-to-task fallback using real IPC queues in both
 * the Linux model and hardware. A synthetic high address checks LP64 in the
 * model; the hardware probe still faults on its actual stack guard. */
static vm_offset_t unresolved_address(void)
{
#ifdef AMD64_VM_NATIVE_TEST
    return 0x123456789000UL;
#else
    return stack_va - PAGE_SIZE;
#endif
}

struct exception_request {
    mach_msg_header_t head;
    mach_msg_type_t thread_type;
    mach_port_t thread;
    mach_msg_type_t task_type;
    mach_port_t task;
    mach_msg_type_t exception_type;
    integer_t exception;
    mach_msg_type_t code_type;
    integer_t code;
    mach_msg_type_t subcode_type;
    integer_t subcode;
};
_Static_assert(sizeof(struct exception_request) == 120, "exc.defs request");

static int exception_scalar(mach_msg_type_t type)
{
    return type.msgt_name == MACH_MSG_TYPE_INTEGER_64 &&
        type.msgt_size == 64 && type.msgt_number == 1 &&
        type.msgt_inline && !type.msgt_longform;
}

static void reject_exception(ipc_port_t port)
{
    ipc_kmsg_t request;
    mach_port_seqno_t seq;
    imq_lock(&port->ip_messages);
    require(ipc_mqueue_receive(&port->ip_messages, MACH_MSG_OPTION_NONE,
        sizeof(struct exception_request), 0, FALSE, 0, &request, &seq) ==
        MACH_MSG_SUCCESS, "exception request receive");
    struct exception_request *m = (void *)&request->ikm_header;
    require(m->head.msgh_size == sizeof(*m) && m->head.msgh_id == 2400 &&
        m->head.msgh_bits == (MACH_MSGH_BITS_COMPLEX |
            MACH_MSGH_BITS(MACH_MSG_TYPE_PORT_SEND, MACH_MSG_TYPE_PORT_SEND_ONCE)) &&
        m->head.msgh_remote_port == (mach_port_t)port &&
        MACH_PORT_VALID(m->head.msgh_local_port) &&
        m->thread == (mach_port_t)user_thread->ith_self &&
        m->task == (mach_port_t)user_task->itk_self &&
        m->thread_type.msgt_name == MACH_MSG_TYPE_PORT_SEND &&
        m->task_type.msgt_name == MACH_MSG_TYPE_PORT_SEND &&
        exception_scalar(m->exception_type) && exception_scalar(m->code_type) &&
        exception_scalar(m->subcode_type) && m->exception == EXC_BAD_ACCESS &&
        m->code == KERN_INVALID_ADDRESS && (vm_offset_t)m->subcode == unresolved_address(),
        "exception original request / full subcode / rights");
    struct amd64_thread_state state = {0};
    natural_t count = AMD64_THREAD_STATE_COUNT;
    require(thread_get_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        &count) == KERN_SUCCESS && count == AMD64_THREAD_STATE_COUNT &&
        state.rip == user_thread->pcb->user_state.rip && state.cs == AMD64_USER_CS,
        "exception blocked thread state");
    /* Move the request's reply send-once right into a regular MIG error
     * reply. Destruction of the request consumes the other three rights. */
    mig_reply_header_t reply = {0};
    reply.Head.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MOVE_SEND_ONCE, 0);
    reply.Head.msgh_size = sizeof(reply);
    reply.Head.msgh_remote_port = m->head.msgh_local_port;
    reply.Head.msgh_id = 2500;
    reply.RetCodeType = (mach_msg_type_t){ .msgt_name = MACH_MSG_TYPE_INTEGER_32,
        .msgt_size = 32, .msgt_number = 1, .msgt_inline = 1 };
    reply.RetCode = KERN_FAILURE;
    m->head.msgh_local_port = MACH_PORT_NULL;
    m->head.msgh_bits = MACH_MSGH_BITS_COMPLEX |
        MACH_MSGH_BITS(MACH_MSG_TYPE_PORT_SEND, 0);
    ipc_kmsg_destroy(request);
    require(mach_msg_send_from_kernel(&reply.Head, sizeof(reply)) == MACH_MSG_SUCCESS,
        "exception rejection reply");
}

static void reserve_page(task_t task, vm_offset_t va)
{
    vm_offset_t addr = va;
    require(vm_allocate(task->map, &addr, PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        addr == va, "user probe vm_allocate");
    require(vm_protect(task->map, va, PAGE_SIZE, TRUE,
        VM_PROT_READ | VM_PROT_WRITE) == KERN_SUCCESS, "data page RW maximum");
}

static vm_offset_t allocate_page(vm_offset_t va)
{
    vm_offset_t addr = va;
    require(vm_allocate(user_task->map, &addr, PAGE_SIZE, FALSE) == KERN_SUCCESS &&
        addr == va, "user probe vm_allocate");
    require(vm_fault(user_task->map, va, VM_PROT_READ | VM_PROT_WRITE,
        FALSE, FALSE, 0) == KERN_SUCCESS, "user probe vm_fault");
    vm_offset_t pa = pmap_extract(vm_map_pmap(user_task->map), va);
    require(pa != 0, "user probe physical page");
    return pa;
}

/* The coordinator owns both maps and no worker can modify them now. */
static vm_page_t resident_data_page(vm_map_t map, vm_offset_t va, vm_offset_t pa)
{
    vm_map_entry_t entry;
    vm_map_lock_read(map);
    require(vm_map_lookup_entry(map, va, &entry) && !entry->is_sub_map &&
        entry->object.vm_object, "fault data map entry");
    vm_object_t object = entry->object.vm_object;
    vm_object_lock(object);
    vm_page_t page = vm_page_lookup(object, entry->offset + va - entry->vme_start);
    require(page && !page->free && page->phys_addr == pa, "fault data descriptor");
    vm_object_unlock(object);
    vm_map_unlock_read(map);
    return page;
}

static void check_leaf(vm_offset_t va, unsigned int expected)
{
    unsigned int prot;
    require(amd64_pmap_extract(vm_map_pmap(user_task->map), va, 0, &prot) &&
        prot == expected, "user probe leaf permissions");
}

#ifdef AMD64_VM_NATIVE_TEST
static _Noreturn void finish_worker(void)
{
    progress = 4;
    thread_wakeup((event_t)&progress);
    /* Exercise the real unresolved-fault policy without executing CPL3. */
    struct amd64_trap_frame fault = current_thread()->pcb->user_state;
    fault.vector = AMD64_TRAP_PF;
    fault.error = 4; /* user read, not present */
    (void)amd64_user_page_fault(&fault, unresolved_address());
    amd64_vm_boot_fail("terminated user fault returned");
}

static unsigned long call_trap(unsigned int number, struct amd64_trap_frame *f)
{
    f->rax = 0UL - number;
    return amd64_mach_trap_call(f);
}

static void model_traps(void)
{
    struct amd64_trap_frame f = {0};
    uint64_t value = 0x123456789abcdef0UL, readback = 0;
    require(!copyout((vm_offset_t)&value, stack_va, sizeof(value)) &&
        !copyin(stack_va, (vm_offset_t)&readback, sizeof(readback)) &&
        value == readback, "resident user copy");
    require(copyout((vm_offset_t)&value, code_va, sizeof(value)) &&
        copyin(stack_va - 4, (vm_offset_t)&readback, sizeof(readback)) &&
        copyin(0x100000, (vm_offset_t)&readback, sizeof(readback)) &&
        copyin(VM_MAX_ADDRESS - 4, (vm_offset_t)&readback, sizeof(readback)) &&
        copyin(stack_va, (vm_offset_t)&readback, (vm_size_t)-1), "reject invalid user copies");
    uint32_t edge = 0xabcdef01, edge_after = 0;
    require(!copyout((vm_offset_t)&edge, stack_top - sizeof(edge), sizeof(edge)) &&
        copyout((vm_offset_t)&value, stack_top - sizeof(edge), sizeof(value)) &&
        !copyin(stack_top - sizeof(edge), (vm_offset_t)&edge_after, sizeof(edge_after)) &&
        edge == edge_after, "cross-page rejection must not partially write");
    require(!copyout(0, 0, 0), "empty user copy");
    amd64_console_puts("Mach trap: resident user copy / range / permission PASS\r\n");
    mach_port_t task = call_trap(28, &f), thread = call_trap(27, &f);
    mach_port_t host = call_trap(29, &f), port = call_trap(26, &f);
    require(MACH_PORT_VALID(task) && MACH_PORT_VALID(thread) &&
        MACH_PORT_VALID(host) && MACH_PORT_VALID(port), "Mach self / reply port");
    mach_port_type_t type;
    require(mach_port_type(user_task->itk_space, port, &type) == KERN_SUCCESS &&
        (type & MACH_PORT_TYPE_RECEIVE), "reply port receive right");
    f.rax = 28;
    require(amd64_mach_trap_call(&f) == KERN_INVALID_ARGUMENT &&
        call_trap(130, &f) == KERN_INVALID_ARGUMENT &&
        call_trap(65, &f) == KERN_INVALID_ARGUMENT, "invalid / deferred trap");
    amd64_console_puts("Mach trap: self / reply ports / invalid dispatch PASS\r\n");
    mach_msg_header_t header = {0};
    header.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    header.msgh_remote_port = port;
    header.msgh_size = sizeof(header);
    header.msgh_id = 6300;
    require(!copyout((vm_offset_t)&header, stack_va, sizeof(header)), "copy user message");
    f = (struct amd64_trap_frame){ .rdi = stack_va, .rsi = MACH_SEND_MSG,
        .rdx = sizeof(header) };
    require(call_trap(25, &f) == MACH_MSG_SUCCESS, "user mach_msg send");
    f.rsi = MACH_RCV_MSG; f.r10 = sizeof(header); f.r8 = port;
    require(call_trap(25, &f) == MACH_MSG_SUCCESS &&
        !copyin(stack_va, (vm_offset_t)&header, sizeof(header)) &&
        header.msgh_id == 6300 && header.msgh_local_port == port, "user mach_msg receive");
    f.rsi = MACH_RCV_MSG | MACH_RCV_TIMEOUT;
    require(call_trap(25, &f) == MACH_RCV_TIMED_OUT, "empty user queue poll");
    header.msgh_bits |= MACH_MSGH_BITS_COMPLEX;
    require(!copyout((vm_offset_t)&header, stack_va, sizeof(header)), "complex test header");
    f.rsi = MACH_SEND_MSG;
    require(call_trap(25, &f) == MACH_SEND_INVALID_DATA, "reject complex user message");
    f.rdi = 0x100000;
    require(call_trap(25, &f) == MACH_SEND_INVALID_DATA, "bad user message address");
    amd64_console_puts("Mach trap: original mach_msg simple send / receive PASS (model)\r\n");
}

static void model_worker(void)
{
    require(current_thread() == user_thread && current_task() == user_task &&
        amd64_mach_pmap_current() == vm_map_pmap(user_task->map), "user model task context");
    const struct amd64_trap_frame *f = &user_thread->pcb->user_state;
    require(f->rip == code_va && f->rsp == stack_top && f->cs == AMD64_USER_CS &&
        f->ss == AMD64_USER_DS && f->rflags == 0x202 && f->r12 == AMD64_USER_PROBE_COOKIE,
        "user model PCB frame");
    require(*(const unsigned char *)code_va == *amd64_user_probe_start,
        "user model copied text");
    model_traps();
    uint64_t value = 1, result = AMD64_USER_COW_RESULT;
    require(!pmap_access(vm_map_pmap(user_task->map), AMD64_USER_ZERO_VA) &&
        !copyin(AMD64_USER_ZERO_VA, (vm_offset_t)&value, sizeof(value)) &&
        value == 0, "demand zero via copyin");
    require(!copyin(AMD64_USER_COW_VA, (vm_offset_t)&value, sizeof(value)) &&
        value == AMD64_USER_COW_INITIAL &&
        pmap_extract(vm_map_pmap(user_task->map), AMD64_USER_COW_VA) == cow_parent_pa,
        "COW shared read");
    require(!copyout((vm_offset_t)&result, AMD64_USER_COW_VA, sizeof(result)) &&
        pmap_extract(vm_map_pmap(user_task->map), AMD64_USER_COW_VA) != cow_parent_pa &&
        *(volatile uint64_t *)AMD64_USER_COW_VA == result, "COW via copyout");
    result = AMD64_USER_ZERO_RESULT;
    require(!copyout((vm_offset_t)&result, AMD64_USER_ZERO_VA, sizeof(result)) &&
        !copyout((vm_offset_t)&result, AMD64_USER_COPY_VA, sizeof(result)),
        "demand write via copyout");
    require(amd64_user_fault_resolve(stack_va - PAGE_SIZE, VM_PROT_READ) ==
        KERN_INVALID_ADDRESS && amd64_user_fault_resolve(code_va, VM_PROT_WRITE) ==
        KERN_PROTECTION_FAILURE && amd64_user_fault_resolve(stack_va, VM_PROT_EXECUTE) ==
        KERN_PROTECTION_FAILURE, "invalid guard / RX / NX access");
    amd64_console_puts("Mach user fault: demand copy / COW / protection PASS (model)\r\n");
    finish_worker();
}
#else
static vm_offset_t probe_va(const unsigned char *label)
{
    return code_va + (uintptr_t)label - (uintptr_t)amd64_user_probe_start;
}

/* Handler runs with IF clear, on this thread's TSS.RSP0 stack. Only the
 * exact expected probe faults are recoverable; all other faults are fatal. */
static int user_probe_trap(struct amd64_trap_frame *f)
{
    /* Only claim the two legacy probe exceptions at their exact PCs.
     * General user page faults fall through to the real VM resolver. */
    if ((f->vector == AMD64_TRAP_PF && f->rip != probe_va(amd64_user_probe_pf)) ||
        (f->vector == AMD64_TRAP_GP && f->rip != probe_va(amd64_user_probe_gp)))
        return 0;
    require(current_thread() == user_thread && current_task() == user_task &&
        amd64_mach_pmap_current() == vm_map_pmap(user_task->map), "user trap task context");
    uintptr_t root;
    __asm__ volatile("mov %%cr3,%0" : "=r"(root));
    require(root == vm_map_pmap(user_task->map)->root &&
        (uintptr_t)f == user_thread->kernel_stack + KERNEL_STACK_SIZE - sizeof(*f),
        "user trap CR3 / TSS.RSP0 frame");
    require(f->cs == AMD64_USER_CS && f->ss == AMD64_USER_DS &&
        (f->rflags & 0x3200) == 0x200 && f->rsp == stack_top &&
        f->r12 == AMD64_USER_PROBE_COOKIE && f->r13 == AMD64_USER_PROBE_COOKIE,
        "user trap selectors / flags / stack / registers");
    if (f->vector == AMD64_USER_PROBE_VECTOR && f->rax == 1 && progress == 0) {
        require(*(const uint64_t *)(stack_pa + PAGE_SIZE - 8) == AMD64_USER_PROBE_COOKIE,
            "user stack push/pop");
        progress = 1;
        f->rax = AMD64_USER_PROBE_REPLY;
        user_thread->pcb->user_state = *f;
        return 1;
    }
    if (f->vector == AMD64_TRAP_GP && progress == 1 &&
        f->rip == probe_va(amd64_user_probe_gp) && f->error == 0) {
        progress = 2;
        f->rip = probe_va(amd64_user_probe_after_gp);
        user_thread->pcb->user_state = *f;
        return 1;
    }
    if (f->vector == AMD64_TRAP_PF && progress == 2 &&
        f->rip == probe_va(amd64_user_probe_pf) && amd64_read_cr2() == 0x100000 &&
        (f->error & 7) == 5) {
        progress = 3;
        f->rip = probe_va(amd64_user_probe_after_pf);
        user_thread->pcb->user_state = *f;
        return 1;
    }
    if (f->vector == AMD64_USER_PROBE_VECTOR && f->rax == 3 && progress == 3 && !ast_armed) {
        ast_armed = 1;
        timeout(wake_test, (void *)&progress, 4);
        timeout(ast_watchdog, 0, 300);
        return 1;
    }
    if (f->vector == AMD64_USER_PROBE_VECTOR && f->rax == 2 && progress == 3) {
        require(ast_armed && *(volatile unsigned long *)(stack_pa + 0x100) == 1 &&
            user_thread->pcb->user_ast_requests, "user AST did not preempt");
        require(untimeout(ast_watchdog, 0), "user AST watchdog cancel");
        user_thread->pcb->user_state = *f;
        require(user_thread->pcb->user_page_faults >= 3, "CPL3 demand / COW fault count");
        progress = 4;
        thread_wakeup((event_t)&progress);
        return 1; /* The probe now deliberately faults on its guard page. */
    }
    return 0;
}
#endif

void amd64_user_checks(void)
{
    require(task_create(kernel_task, FALSE, &cow_parent) == KERN_SUCCESS,
        "COW parent task_create");
    reserve_page(cow_parent, AMD64_USER_COW_VA);
    require(vm_fault(cow_parent->map, AMD64_USER_COW_VA,
        VM_PROT_READ | VM_PROT_WRITE, FALSE, FALSE, 0) == KERN_SUCCESS,
        "COW parent fault");
    cow_parent_pa = pmap_extract(vm_map_pmap(cow_parent->map), AMD64_USER_COW_VA);
    require(cow_parent_pa != 0, "COW parent resident");
    *(uint64_t *)cow_parent_pa = AMD64_USER_COW_INITIAL;
    require(task_create(cow_parent, TRUE, &user_task) == KERN_SUCCESS,
        "user probe task_create / inherited VM");
    unsigned int parent_prot;
    require(amd64_pmap_extract(vm_map_pmap(cow_parent->map), AMD64_USER_COW_VA,
        0, &parent_prot) && !(parent_prot & AMD64_PMAP_WRITE), "fork write protection");
    reserve_page(user_task, AMD64_USER_ZERO_VA);
    reserve_page(user_task, AMD64_USER_COPY_VA);
    code_va = VM_MIN_ADDRESS;
    stack_va = code_va + 3 * PAGE_SIZE; /* unmapped gap below the stack */
    stack_top = stack_va + PAGE_SIZE;
    vm_offset_t code_pa = allocate_page(code_va);
    stack_pa = allocate_page(stack_va);
    size_t size = (uintptr_t)amd64_user_probe_end - (uintptr_t)amd64_user_probe_start;
    require(size && size <= PAGE_SIZE, "user probe code size");
    for (size_t i = 0; i < size; ++i)
        ((unsigned char *)code_pa)[i] = amd64_user_probe_start[i];
    /* Never leave a user page writable and executable. Re-fault to grant
     * execute permission (pmap_protect only removes permissions). */
    require(vm_protect(user_task->map, code_va, PAGE_SIZE, FALSE,
        VM_PROT_READ | VM_PROT_EXECUTE) == KERN_SUCCESS, "user probe RX protection");
    require(vm_protect(user_task->map, code_va, PAGE_SIZE, TRUE,
        VM_PROT_READ | VM_PROT_EXECUTE) == KERN_SUCCESS, "user probe RX maximum");
    require(vm_fault(user_task->map, code_va, VM_PROT_READ | VM_PROT_EXECUTE,
        FALSE, FALSE, 0) == KERN_SUCCESS, "user probe executable fault");
    check_leaf(code_va, AMD64_PMAP_READ | AMD64_PMAP_USER | AMD64_PMAP_EXEC);
    require(vm_protect(user_task->map, stack_va, PAGE_SIZE, TRUE,
        VM_PROT_READ | VM_PROT_WRITE) == KERN_SUCCESS, "user stack RW maximum");
    check_leaf(stack_va, AMD64_PMAP_READ | AMD64_PMAP_USER | AMD64_PMAP_WRITE);
    require(!pmap_access(vm_map_pmap(user_task->map), stack_va - PAGE_SIZE),
        "user probe unmapped stack guard");
    require(thread_create(user_task, &user_thread) == KERN_SUCCESS, "user probe thread_create");
    struct amd64_thread_state state = {
        .rip = code_va, .rsp = stack_top, .cs = AMD64_USER_CS, .ss = AMD64_USER_DS,
        .rflags = 0x202, .r12 = AMD64_USER_PROBE_COOKIE
    };
    /* Public MI thread state APIs must reject privileged flags/selectors,
     * out-of-range PC/SP and truncated input before updating the PCB. */
    state.rflags |= 0x3000;
    require(thread_set_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_INVALID_ARGUMENT, "reject user IOPL");
    state.rflags = 0x202;
    state.cs = AMD64_KERNEL_CS;
    require(thread_set_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_INVALID_ARGUMENT, "reject kernel CS");
    state.cs = AMD64_USER_CS;
    state.rip = 0x100000;
    require(thread_set_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_INVALID_ARGUMENT, "reject supervisor RIP");
    state.rip = code_va;
    state.rsp = VM_MAX_ADDRESS;
    require(thread_set_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_INVALID_ARGUMENT, "reject noncanonical RSP");
    state.rsp = stack_top;
    require(thread_set_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT - 1) == KERN_INVALID_ARGUMENT, "reject short user state");
    require(thread_set_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&state,
        AMD64_THREAD_STATE_COUNT) == KERN_SUCCESS, "set user state");
    natural_t count = 3, flavors[3];
    require(thread_get_state(user_thread, THREAD_STATE_FLAVOR_LIST, flavors,
        &count) == KERN_SUCCESS && count == 3 && flavors[0] == AMD64_THREAD_STATE &&
        flavors[1] == AMD64_FLOAT_STATE && flavors[2] == AMD64_TLS_STATE,
        "user state flavor list");
    struct amd64_float_state fp = {0};
    count = AMD64_FLOAT_STATE_COUNT;
    require(thread_get_state(user_thread, AMD64_FLOAT_STATE, (natural_t *)&fp,
        &count) == KERN_SUCCESS && count == AMD64_FLOAT_STATE_COUNT &&
        fp.control == 0x037f && fp.mxcsr == 0x1f80 && fp.tag == 0,
        "initial floating-point state");
    fp.mxcsr |= 0x80000000U;
    require(thread_set_state(user_thread, AMD64_FLOAT_STATE, (natural_t *)&fp,
        AMD64_FLOAT_STATE_COUNT) == KERN_INVALID_ARGUMENT, "reject reserved MXCSR bits");
    fp.mxcsr = 0x1f80;
    fp.xmm[15][0] = 0x5a;
    fp.reserved[0] = 0xff;
    require(thread_set_state(user_thread, AMD64_FLOAT_STATE, (natural_t *)&fp,
        AMD64_FLOAT_STATE_COUNT - 1) == KERN_INVALID_ARGUMENT &&
        thread_set_state(user_thread, AMD64_FLOAT_STATE, (natural_t *)&fp,
            AMD64_FLOAT_STATE_COUNT) == KERN_SUCCESS, "set floating-point state");
    require(thread_get_state(user_thread, AMD64_FLOAT_STATE, (natural_t *)&fp,
        &count) == KERN_SUCCESS && fp.xmm[15][0] == 0x5a && fp.reserved[0] == 0,
        "floating-point state roundtrip and reserved bytes");
    struct amd64_tls_state tls = { VM_MAX_ADDRESS };
    require(thread_set_state(user_thread, AMD64_TLS_STATE, (natural_t *)&tls,
        AMD64_TLS_STATE_COUNT) == KERN_INVALID_ARGUMENT, "reject invalid TLS base");
    tls.fs_base = stack_va;
    require(thread_set_state(user_thread, AMD64_TLS_STATE, (natural_t *)&tls,
        AMD64_TLS_STATE_COUNT) == KERN_SUCCESS, "set TLS base");
    count = AMD64_TLS_STATE_COUNT;
    tls.fs_base = 0;
    require(thread_get_state(user_thread, AMD64_TLS_STATE, (natural_t *)&tls,
        &count) == KERN_SUCCESS && count == AMD64_TLS_STATE_COUNT &&
        tls.fs_base == stack_va, "TLS base roundtrip");
    amd64_console_puts("Mach amd64: float / TLS state validation PASS\r\n");
    count = AMD64_THREAD_STATE_COUNT;
    struct amd64_thread_state readback = {0};
    require(thread_get_state(user_thread, AMD64_THREAD_STATE, (natural_t *)&readback,
        &count) == KERN_SUCCESS && count == AMD64_THREAD_STATE_COUNT &&
        readback.rip == state.rip && readback.rsp == state.rsp &&
        readback.r12 == state.r12 && readback.cs == state.cs && readback.ss == state.ss &&
        readback.rflags == state.rflags, "get user state");
    amd64_console_puts("Mach user: thread state / privilege validation / RX text / NX stack PASS\r\n");
#ifdef AMD64_VM_NATIVE_TEST
    thread_start(user_thread, model_worker);
#else
    amd64_trap_set_handler(AMD64_USER_PROBE_VECTOR, user_probe_trap);
    amd64_trap_set_handler(AMD64_TRAP_GP, user_probe_trap);
    amd64_trap_set_handler(AMD64_TRAP_PF, user_probe_trap);
    amd64_trap_user_probe_gate(1);
    amd64_trap_mach_gate();
    amd64_irq_start();
    timeout(user_watchdog, 0, 500);
    /* Default thread_create continuation is original thread_bootstrap_return. */
#endif
    ipc_port_t thread_exc = ipc_port_alloc_reply();
    ipc_port_t task_exc = ipc_port_alloc_reply();
    require(IP_VALID(thread_exc) && IP_VALID(task_exc) &&
        thread_set_special_port(user_thread, THREAD_EXCEPTION_PORT,
            ipc_port_make_send(thread_exc)) == KERN_SUCCESS &&
        task_set_special_port(user_task, TASK_EXCEPTION_PORT,
            ipc_port_make_send(task_exc)) == KERN_SUCCESS,
        "exception special port setup");
    thread_doswapin(user_thread);
    require(thread_resume(user_thread) == KERN_SUCCESS, "user probe resume");
    while (progress != 4) {
        assert_wait((event_t)&progress, FALSE);
        thread_block(0);
#ifndef AMD64_VM_NATIVE_TEST
        if (progress == 3 && ast_armed) {
            require(user_thread->pcb->user_ast_requests != 0, "timer did not schedule user AST");
            *(volatile unsigned long *)(stack_pa + 0x100) = 1;
        }
#endif
    }
    reject_exception(thread_exc);
    reject_exception(task_exc);
    amd64_console_puts("Mach exception: original thread -> task fallback / LP64 message / blocked thread state PASS\r\n");
    for (unsigned int i = 0; i < 64 && user_thread->active; ++i) {
#ifndef AMD64_VM_NATIVE_TEST
        /* The final probe gate can wake us before the guard access. Let
         * the user run even if its scheduling priority is lower. */
        spl_t s = splsched();
        assert_wait((event_t)&progress, FALSE);
        thread_set_timeout(1);
        thread_block(0);
        splx(s);
#else
        thread_block(0);
#endif
    }
    require(!user_thread->active && user_thread->pcb->user_fault_address == unresolved_address() &&
        user_thread->pcb->user_fault_result == KERN_INVALID_ADDRESS,
        "unrecoverable user guard fault terminates task");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach user fault: synthetic guard fault / task termination PASS (model)\r\n");
#else
    require(untimeout(user_watchdog, 0), "user fault watchdog cancel");
    amd64_irq_stop();
    amd64_trap_user_probe_gate(0);
    amd64_trap_set_handler(AMD64_USER_PROBE_VECTOR, 0);
    amd64_trap_set_handler(AMD64_TRAP_GP, 0);
    amd64_trap_set_handler(AMD64_TRAP_PF, 0);
    amd64_console_puts("Mach user: IRETQ CPL3 / TSS stack / trap round trip PASS\r\n");
    amd64_console_puts("Mach user: ring-3 CLI #GP / supervisor read #PF PASS\r\n");
    amd64_console_puts("Mach trap: CPL3 self / reply / mach_msg / timeout continuation PASS\r\n");
    amd64_console_puts("Mach trap: PIT user AST / IRETQ resume PASS\r\n");
    amd64_console_puts("Mach user fault: CPL3 demand / COW / guard termination PASS\r\n");
#endif
    vm_offset_t child_pa = pmap_extract(vm_map_pmap(user_task->map), AMD64_USER_COW_VA);
    vm_offset_t zero_pa = pmap_extract(vm_map_pmap(user_task->map), AMD64_USER_ZERO_VA);
    vm_offset_t copy_pa = pmap_extract(vm_map_pmap(user_task->map), AMD64_USER_COPY_VA);
    require(child_pa && zero_pa && copy_pa && child_pa != cow_parent_pa &&
        *(uint64_t *)child_pa == AMD64_USER_COW_RESULT &&
        *(uint64_t *)cow_parent_pa == AMD64_USER_COW_INITIAL &&
        *(uint64_t *)zero_pa == AMD64_USER_ZERO_RESULT, "COW parent isolation / demand data");
    amd64_console_puts("Mach user fault: fork / private physical page / parent isolation PASS\r\n");
    vm_page_t child_pages[] = {
        resident_data_page(user_task->map, AMD64_USER_COW_VA, child_pa),
        resident_data_page(user_task->map, AMD64_USER_ZERO_VA, zero_pa),
        resident_data_page(user_task->map, AMD64_USER_COPY_VA, copy_pa)
    };
    vm_page_t parent_page = resident_data_page(cow_parent->map,
        AMD64_USER_COW_VA, cow_parent_pa);
    pmap_t child_root = vm_map_pmap(user_task->map);
    pmap_t parent_root = vm_map_pmap(cow_parent->map);
    thread_deallocate(user_thread);
    for (unsigned int i = 0; i < 64 && user_task->thread_count; ++i)
        thread_block(0);
    require(!user_task->thread_count && !user_task->active,
        "unhandled exception task termination / reaper");
    task_deallocate(user_task);
    require(thread_exc->ip_srights == 0 && task_exc->ip_srights == 0 &&
        !thread_exc->ip_msgcount && !task_exc->ip_msgcount, "exception right cleanup");
    ipc_port_dealloc_reply(thread_exc);
    ipc_port_dealloc_reply(task_exc);
    amd64_console_puts("Mach exception: unhandled task termination / right cleanup PASS\r\n");
    require(!child_root->root && !parent_page->free, "child root release / parent page retained");
    for (unsigned int i = 0; i < sizeof(child_pages) / sizeof(child_pages[0]); ++i)
        require(child_pages[i]->free, "demand / private COW page released");
    require(task_terminate(cow_parent) == KERN_SUCCESS, "COW parent terminate");
    task_deallocate(cow_parent);
    require(!parent_root->root && parent_page->free, "parent root / COW source released");
    amd64_console_puts("Mach user fault: private / shared page and root reclamation PASS\r\n");
    require(current_task() == kernel_task && amd64_mach_pmap_current() == kernel_pmap,
        "user probe return to kernel map");
    amd64_console_puts("Mach user: task / thread teardown PASS\r\n");
#ifdef AMD64_VM_NATIVE_TEST
    amd64_console_puts("Mach user: setup / lifecycle PASS (Linux model, no CPL3 entry)\r\n");
#endif
}
