/* Run the actual target cthreads, TLS allocator and MIG slot logic with
 * Linux pthreads standing in for Mach thread RPCs. Do not modify host FS. */
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <mach.h>
#include <mach/thread_status.h>
#include <mach/mig_support.h>
#include "../../user/crt/amd64/tls.h"
#include "../../user/threads/amd64/cthreads.h"
#undef mach_task_self
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "line %d: %s\n", __LINE__, #x); abort(); } } while (0)

mach_port_t mach_task_self_ = 11;
vm_size_t vm_page_size = 4096;
static _Thread_local struct mach_tcb *current_tcb;
static _Thread_local unsigned int current_worker;
static unsigned int allocations, frees, guards, next_worker, drops, destroys;
static unsigned int fail_tls, fail_terminate, cleanup_failure;
static unsigned long next_port = 100;
static unsigned char destroyed[256];
static struct worker {
    pthread_t host;
    struct amd64_thread_state state;
    struct mach_tcb *tcb;
    unsigned int started, stop;
} workers[8];

struct mach_tcb *mach_tcb_current(void) { return current_tcb; }
mach_port_t mach_task_self(void) { return 11; }
mach_port_t mach_thread_self(void) { return current_worker ? current_worker : 99; }
mach_port_t mach_reply_port(void) { return __atomic_fetch_add(&next_port, 1, __ATOMIC_RELAXED); }
_Noreturn void mach_exit(int status) { (void)status; abort(); }

kern_return_t vm_allocate(mach_port_t task, vm_offset_t *addr, vm_size_t size, boolean_t anywhere)
{
    CHECK(task == 11 && size && anywhere);
    void *p = aligned_alloc(4096, (size + 4095) & ~4095UL);
    CHECK(p);
    memset(p, 0xa5, (size + 4095) & ~4095UL);
    *addr = (vm_offset_t)p;
    ++allocations;
    return KERN_SUCCESS;
}
kern_return_t vm_deallocate(mach_port_t task, vm_offset_t addr, vm_size_t size)
{
    CHECK(task == 11 && addr && size);
    free((void *)addr);
    ++frees;
    return KERN_SUCCESS;
}
kern_return_t vm_protect(mach_port_t task, vm_offset_t addr, vm_size_t size, boolean_t max, vm_prot_t prot)
{
    CHECK(task == 11 && addr && size == 4096 && !max && prot == VM_PROT_NONE);
    ++guards;
    return KERN_SUCCESS;
}
kern_return_t thread_create(mach_port_t task, mach_port_t *thread)
{
    CHECK(task == 11 && next_worker < 7);
    *thread = ++next_worker;
    return KERN_SUCCESS;
}
kern_return_t thread_set_state(mach_port_t thread, int flavor, thread_state_t state, mach_msg_type_number_t count)
{
    if (flavor == AMD64_TLS_STATE) {
        CHECK(count == AMD64_TLS_STATE_COUNT);
        struct mach_tcb *tcb = (void *)((struct amd64_tls_state *)state)->fs_base;
        CHECK(tcb && tcb->self == (natural_t)tcb && !tcb->reply_port);
        if (thread == 99) current_tcb = tcb;
        else {
            CHECK(thread && thread <= next_worker);
            if (fail_tls) return KERN_FAILURE;
            workers[thread].tcb = tcb;
        }
    } else {
        CHECK(flavor == AMD64_THREAD_STATE && count == AMD64_THREAD_STATE_COUNT);
        CHECK(thread && thread <= next_worker);
        workers[thread].state = *(struct amd64_thread_state *)state;
        CHECK((workers[thread].state.rsp & 15) == 8 && workers[thread].state.rip &&
            workers[thread].state.cs == 0x23 && workers[thread].state.ss == 0x1b);
    }
    return KERN_SUCCESS;
}
static void *start_worker(void *arg)
{
    current_worker = (unsigned int)(natural_t)arg;
    struct worker *w = &workers[current_worker];
    current_tcb = w->tcb;
    ((void (*)(void *))w->state.rip)((void *)w->state.rdi);
    abort();
}
kern_return_t thread_resume(mach_port_t thread)
{
    struct worker *w = &workers[thread];
    CHECK(w->tcb && !w->started);
    w->started = 1;
    CHECK(!pthread_create(&w->host, 0, start_worker, (void *)thread));
    return KERN_SUCCESS;
}
kern_return_t thread_terminate(mach_port_t thread)
{
    CHECK(thread && thread <= next_worker);
    struct worker *w = &workers[thread];
    if (fail_terminate) return KERN_FAILURE;
    if (w->started) {
        __atomic_store_n(&w->stop, 1, __ATOMIC_RELEASE);
        CHECK(!pthread_join(w->host, 0));
        w->started = 0;
    }
    return KERN_SUCCESS;
}
void cthread_yield(void)
{
    if (current_worker && __atomic_load_n(&workers[current_worker].stop, __ATOMIC_ACQUIRE))
        pthread_exit(0);
    sched_yield();
}
kern_return_t mach_port_deallocate(mach_port_t task, mach_port_t name)
{
    CHECK(task == 11 && (name == 99 || (name > 0 && name <= next_worker)));
    ++drops;
    return KERN_SUCCESS;
}
kern_return_t mach_port_destroy(mach_port_t task, mach_port_t name)
{
    CHECK(task == 11 && name >= 100 && name < 256 && !destroyed[name]);
    destroyed[name] = 1;
    ++destroys;
    return KERN_SUCCESS;
}
kern_return_t mach_port_mod_refs(mach_port_t task, mach_port_t name, mach_port_right_t right, mach_port_delta_t delta)
{
    CHECK(task == 11 && right == MACH_PORT_RIGHT_RECEIVE && delta == -1);
    mach_port_t cleanup = mig_get_reply_port();
    CHECK(cleanup != name);
    if (cleanup_failure) {
        mig_dealloc_reply_port(cleanup); /* nested error must terminate recursion */
        return KERN_FAILURE;
    }
    return mach_port_destroy(task, name);
}

static struct mutex mutex = MUTEX_INITIALIZER;
static struct condition ready = CONDITION_INITIALIZER;
static struct condition release = CONDITION_INITIALIZER;
static unsigned int arrived, tokens, departed;
static unsigned char image[64] __attribute__((aligned(64))) = { 9, 8, 7 };
struct result { mach_port_t port; unsigned char byte; };
static void *run(void *arg)
{
    struct result *r = arg;
    CHECK(cthread_self() && current_tcb->cthread == cthread_self());
    unsigned char *tls = (unsigned char *)current_tcb - 128;
    CHECK(tls[0] == 9 && tls[1] == 8 && tls[2] == 7 && tls[3] == 0 && tls[127] == 0);
    tls[0] = r->byte;
    r->port = mig_get_reply_port();
    mutex_lock(&mutex);
    ++arrived;
    condition_signal(&ready);
    while (!tokens) condition_wait(&release, &mutex);
    --tokens;
    ++departed;
    condition_signal(&ready);
    mutex_unlock(&mutex);
    CHECK(tls[0] == r->byte && mig_get_reply_port() == r->port);
    return arg;
}
int main(void)
{
    CHECK(mach_tls_init((vm_offset_t)image, 3, 72, 64) == KERN_SUCCESS);
    mig_init(0);
    mach_port_t startup = mig_get_reply_port();
    mach_mig_enable_threaded();
    CHECK(mig_get_reply_port() == startup);
    CHECK(cthread_init() && cthread_self());
    /* Invalid launch must release all three allocations and the thread right. */
    fail_tls = 1;
    CHECK(!cthread_fork(run, 0) && allocations == 4 && frees == 3 && drops == 2);
    fail_tls = 0;
    struct result a = { .byte = 41 }, b = { .byte = 42 };
    cthread_t first = cthread_fork(run, &a), second = cthread_fork(run, &b);
    CHECK(first && second && first != second);
    mutex_lock(&mutex);
    while (arrived != 2) condition_wait(&ready, &mutex);
    tokens = 1;
    condition_signal(&release);
    while (departed != 1) condition_wait(&ready, &mutex);
    tokens = 1;
    condition_broadcast(&release);
    mutex_unlock(&mutex);
    void *value;
    fail_terminate = 1;
    CHECK(cthread_join_result(first, &value) == KERN_FAILURE && frees == 3);
    fail_terminate = 0;
    CHECK(cthread_join(first) == &a && cthread_join(second) == &b);
    CHECK(a.port != b.port && a.port != startup && b.port != startup);
    CHECK(destroyed[a.port] && destroyed[b.port] && destroys == 2);
    CHECK(allocations == frees + 1 && guards == 3 && drops == 4);
    CHECK(*((unsigned char *)current_tcb - 128) == 9 && mig_get_reply_port() == startup);
    mig_dealloc_reply_port(a.port); /* stale/foreign name must not clear caller */
    CHECK(mig_get_reply_port() == startup);
    mig_dealloc_reply_port(startup);
    CHECK(destroyed[startup] && mig_get_reply_port() != startup);
    cleanup_failure = 1;
    mig_dealloc_reply_port(mig_get_reply_port());
    CHECK(current_tcb->reply_cleanup == 0 && current_tcb->reply_port == MACH_PORT_NULL);
    CHECK(mig_get_reply_port() != MACH_PORT_NULL);
    return 0;
}
