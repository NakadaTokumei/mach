/* CPL3 ABI regression. Each worker has an independent task and TLS anchor.
 * This fixture and libmach use integer-only C; explicit assembly keeps the
 * tested x87/XMM values live across the blocking Mach message call. */
#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/mig_support.h>
#include <mach/task_special_ports.h>
#include <mach/thread_status.h>
#include <mach/machine/bootstrap_layout.h>

#define ABI_READY 6850
#define ABI_RELEASE 6852
#define ABI_DONE 6854
#define ABI_FAILED 6856
#define ABI_TIMEOUT 5000
#define ABI_WORKERS 2

static const natural_t tls_cookie[ABI_WORKERS] = { 0x12345678, 0x76543210 };
static const unsigned int fp_control[ABI_WORKERS] = { 0x077f, 0x0b7f };
static const unsigned int fp_mxcsr[ABI_WORKERS] = { 0x3f80, 0x5f80 };

extern void abi_worker_start(void);
extern int abi_math_check(natural_t cookie);
extern int abi_initial_state(natural_t cookie, natural_t marker);
extern void abi_seed_state(natural_t cookie, unsigned int control, unsigned int mxcsr);
extern int abi_check_state(natural_t cookie, unsigned int control, unsigned int mxcsr);

static kern_return_t send_status(mach_port_t port, mach_msg_id_t id)
{
    mach_msg_header_t message = {0};
    message.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_COPY_SEND, 0);
    message.msgh_remote_port = port;
    message.msgh_id = id;
    return mach_msg(&message, MACH_SEND_MSG, sizeof(message), 0,
        MACH_PORT_NULL, 0, MACH_PORT_NULL);
}

static int receive_status(mach_port_t port, mach_msg_id_t expected)
{
    mach_msg_header_t message = {0};
    return mach_msg(&message, MACH_RCV_MSG | MACH_RCV_TIMEOUT, 0,
        sizeof(message), port, ABI_TIMEOUT, MACH_PORT_NULL) == KERN_SUCCESS &&
        message.msgh_id == expected;
}

_Noreturn void abi_worker_main(mach_port_t receive, natural_t index)
{
    mig_init(0);
    mach_port_t bootstrap = MACH_PORT_NULL;
    if (index < ABI_WORKERS && !task_get_bootstrap_port(mach_task_self(), &bootstrap)) {
        natural_t cookie = tls_cookie[index];
        int ok = abi_initial_state(cookie, 0xa0 + index);
        /* A real CRT must also be able to install its own TLS anchor. */
        mach_port_t self_thread = mach_thread_self();
        struct amd64_tls_state tls = { (natural_t)&tls_cookie[1 - index] };
        if (ok && !thread_set_state(self_thread, AMD64_TLS_STATE,
                (thread_state_t)&tls, AMD64_TLS_STATE_COUNT)) {
            natural_t count = AMD64_TLS_STATE_COUNT;
            ok = abi_initial_state(tls_cookie[1 - index], 0xa0 + index) &&
                !thread_get_state(self_thread, AMD64_TLS_STATE, (thread_state_t)&tls, &count) &&
                count == AMD64_TLS_STATE_COUNT && tls.fs_base == (natural_t)&tls_cookie[1 - index];
            tls.fs_base = (natural_t)&tls_cookie[index];
            ok = ok && !thread_set_state(self_thread, AMD64_TLS_STATE,
                (thread_state_t)&tls, AMD64_TLS_STATE_COUNT);
        } else {
            ok = 0;
        }
        if (mach_port_deallocate(mach_task_self(), self_thread)) ok = 0;
        if (ok) {
            abi_seed_state(cookie, fp_control[index], fp_mxcsr[index]);
            ok = !send_status(bootstrap, ABI_READY + index) &&
                receive_status(receive, ABI_RELEASE + index) &&
                abi_check_state(cookie, fp_control[index], fp_mxcsr[index]) &&
                abi_math_check(cookie);
        }
        (void)send_status(bootstrap, (ok ? ABI_DONE : ABI_FAILED) + index);
    }
    mach_msg_header_t message;
    for (;;) (void)mach_msg(&message, MACH_RCV_MSG, 0, sizeof(message),
        receive, 0, MACH_PORT_NULL);
}

struct abi_worker {
    mach_port_t task, thread, command;
};

static unsigned int launch_worker(struct abi_worker *worker, unsigned int index)
{
    mach_port_t receive;
    mach_msg_type_name_t disposition;
    if (task_create(mach_task_self(), TRUE, &worker->task) ||
        mach_port_allocate(worker->task, MACH_PORT_RIGHT_RECEIVE, &receive) ||
        mach_port_extract_right(worker->task, receive, MACH_MSG_TYPE_MAKE_SEND,
            &worker->command, &disposition) || disposition != MACH_MSG_TYPE_PORT_SEND ||
        thread_create(worker->task, &worker->thread)) return 1;

    struct amd64_thread_state state = { .rip = (natural_t)abi_worker_start,
        .rsp = BOOTSTRAP_STACK_TOP, .rdi = receive, .rsi = index,
        .cs = 0x23, .ss = 0x1b, .rflags = 0x202 };
    struct amd64_float_state fp;
    natural_t count = AMD64_FLOAT_STATE_COUNT;
    if (thread_get_state(worker->thread, AMD64_FLOAT_STATE, (thread_state_t)&fp, &count) ||
        count != AMD64_FLOAT_STATE_COUNT || fp.control != 0x037f ||
        fp.mxcsr != 0x1f80 || fp.tag != 0 || fp.xmm[15][0] != 0) return 2;
    fp.xmm[15][0] = 0xa0 + index;
    struct amd64_tls_state tls = { (natural_t)&tls_cookie[index] };
    if (thread_set_state(worker->thread, AMD64_THREAD_STATE, (thread_state_t)&state,
            AMD64_THREAD_STATE_COUNT) ||
        thread_set_state(worker->thread, AMD64_FLOAT_STATE, (thread_state_t)&fp,
            AMD64_FLOAT_STATE_COUNT) ||
        thread_set_state(worker->thread, AMD64_TLS_STATE, (thread_state_t)&tls,
            AMD64_TLS_STATE_COUNT) || thread_resume(worker->thread)) return 3;
    return 0;
}

static int saved_state_matches(const struct abi_worker *worker, unsigned int index)
{
    struct amd64_float_state fp;
    struct amd64_tls_state tls;
    natural_t count = AMD64_FLOAT_STATE_COUNT;
    if (thread_get_state(worker->thread, AMD64_FLOAT_STATE, (thread_state_t)&fp, &count) ||
        count != AMD64_FLOAT_STATE_COUNT || fp.control != fp_control[index] ||
        fp.mxcsr != fp_mxcsr[index] || !fp.tag) return 0;
    natural_t xmm = 0;
    for (unsigned int i = 0; i < sizeof(xmm); ++i)
        xmm |= (natural_t)fp.xmm[15][i] << (8 * i);
    count = AMD64_TLS_STATE_COUNT;
    return xmm == tls_cookie[index] &&
        !thread_get_state(worker->thread, AMD64_TLS_STATE, (thread_state_t)&tls, &count) &&
        count == AMD64_TLS_STATE_COUNT && tls.fs_base == (natural_t)&tls_cookie[index];
}

unsigned int abi_rpc_check(mach_port_t report)
{
    struct abi_worker workers[ABI_WORKERS] = {0};
    unsigned int result = 0;
    for (unsigned int i = 0; i < ABI_WORKERS; ++i) {
        unsigned int step = launch_worker(&workers[i], i);
        if (step || !receive_status(report, ABI_READY + i)) {
            result = 1 + i * 4 + (step ? step - 1 : 3);
            goto cleanup;
        }
    }
    /* Both workers have now run, with distinct FP registers and FS bases.
     * Inspect the blocked states through the original MIG interface. */
    for (unsigned int i = 0; i < ABI_WORKERS; ++i) {
        if (!saved_state_matches(&workers[i], i) ||
            send_status(workers[i].command, ABI_RELEASE + i) ||
            !receive_status(report, ABI_DONE + i)) {
            result = 9 + i;
            goto cleanup;
        }
    }
cleanup:
    for (unsigned int i = 0; i < ABI_WORKERS; ++i) {
        mach_port_t self = mach_task_self();
        struct abi_worker *worker = &workers[i];
        if (MACH_PORT_VALID(worker->task)) (void)task_terminate(worker->task);
        if (MACH_PORT_VALID(worker->thread)) (void)mach_port_deallocate(self, worker->thread);
        if (MACH_PORT_VALID(worker->command)) (void)mach_port_deallocate(self, worker->command);
        if (MACH_PORT_VALID(worker->task)) (void)mach_port_deallocate(self, worker->task);
    }
    return result;
}
