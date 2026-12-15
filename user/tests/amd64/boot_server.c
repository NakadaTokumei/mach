/* Independent CPL3 service fixture. Uses only the public bootstrap right. */
#include <mach.h>
#include <mach/mig_errors.h>
#include <mach/task_special_ports.h>
#include <mach/mig_support.h>
#include <mach/bootstrap.h>
#include <mach/service_registry.h>
#include "../../crt/mach_crt.h"
#include "../../threads/amd64/cthreads.h"
#include <mach_sa.h>
extern boolean_t standalone_check(void);

static _Thread_local volatile unsigned long tls_data = 0x123456789abcdef0UL;
static _Thread_local volatile unsigned long tls_zero;
static _Thread_local _Alignas(64) volatile unsigned long tls_aligned = 0x55;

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

struct worker_state {
    mach_port_t reply;
    unsigned long marker;
};
static struct mutex test_mutex = MUTEX_INITIALIZER;
static struct condition test_condition = CONDITION_INITIALIZER;
static unsigned int workers_ready, workers_go;

static void *worker(void *arg)
{
    struct worker_state *state = arg;
    boolean_t valid = cthread_self() && tls_data == 0x123456789abcdef0UL && !tls_zero &&
        tls_aligned == 0x55 && !((natural_t)&tls_aligned & 63);
    tls_zero = state->marker;
    state->reply = mig_get_reply_port();
    mutex_lock(&test_mutex);
    ++workers_ready;
    condition_broadcast(&test_condition);
    while (!workers_go) condition_wait(&test_condition, &test_mutex);
    mutex_unlock(&test_mutex);
    if (!valid) return 0;
    for (unsigned int i = 0; i < 4; ++i) {
        vm_statistics_data_t stat;
        if (vm_statistics(mach_task_self(), &stat) || (vm_size_t)stat.pagesize != vm_page_size ||
            mig_get_reply_port() != state->reply || tls_zero != state->marker) return 0;
        unsigned long *p = malloc(sizeof(*p));
        if (!p) return 0;
        *p = state->marker;
        cthread_yield();
        boolean_t ok = *p == state->marker;
        free(p);
        if (!ok) return 0;
    }
    return arg;
}

static boolean_t check_threads(void)
{
    struct worker_state a = { .marker = 11 }, b = { .marker = 22 };
    if (!cthread_init() || !cthread_self()) return FALSE;
    mach_port_t initial = mig_get_reply_port();
    cthread_t first = cthread_fork(worker, &a);
    cthread_t second = cthread_fork(worker, &b);
    if (!first || !second) return FALSE;
    mutex_lock(&test_mutex);
    while (workers_ready != 2) condition_wait(&test_condition, &test_mutex);
    workers_go = 1;
    condition_broadcast(&test_condition);
    mutex_unlock(&test_mutex);
    return cthread_join(first) == &a && cthread_join(second) == &b &&
        MACH_PORT_VALID(a.reply) && MACH_PORT_VALID(b.reply) &&
        a.reply != b.reply && a.reply != initial && b.reply != initial &&
        mig_get_reply_port() == initial && tls_zero == 0x123456789abcdea5UL;
}

int main(int argc, char **argv, char **envp)
{
    mach_port_t receive = mach_startup_port;
    unsigned long tp;
    __asm__ volatile("movq %%fs:0,%0" : "=r"(tp));
    if (argc || argv[0] || envp[0] || !tp || tls_data != 0x123456789abcdef0UL ||
        tls_zero || tls_aligned != 0x55 || ((natural_t)&tls_aligned & 63))
        return 1;
    tls_zero = tls_data ^ tls_aligned;
    if (tls_zero != 0x123456789abcdea5UL) return 2;
    if (!check_threads()) return 3;
    if (!standalone_check()) return 4;
    mach_port_t self = mach_task_self(), bootstrap, service;
    service_name_t name = "test.echo";
    service_name_t missing = "test.absent";
    if (task_get_bootstrap_port(self, &bootstrap) ||
        service_lookup(bootstrap, missing, &service) != KERN_INVALID_NAME ||
        service_lookup(bootstrap, name, &service) || service != receive ||
        mach_port_deallocate(self, service)) wait_forever(receive);
    (void)mach_msg_server(echo_demux, 512, receive);
    wait_forever(receive);
}
