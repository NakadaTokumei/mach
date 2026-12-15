/* No source-tree include paths or libc. This is a link-only CRT fixture. */
#include <mach.h>
#include <mach_crt.h>
#include <mach_loader.h>
#include <cthreads.h>
#include <mach_error.h>
#include <mach/mig_support.h>
#include <mach/mig_errors.h>
#include <mach/exception.h>
#include <mach/exc.h>
#include <mach/bootstrap.h>
#include <mach/service_registry.h>
#include <mach/pager_callbacks.h>
#include <mach/default_pager_callbacks.h>
#include <device/device.h>
#ifdef SDK_STANDALONE
#include <mach_sa.h>
#include <setjmp.h>
static jmp_buf env;
static volatile unsigned int done;
static void finish(void) { done = 1; }
#endif

_Static_assert(sizeof(natural_t) == 8, "LP64 Mach words");
_Static_assert(sizeof(mach_msg_header_t) == 40, "LP64 Mach message header");
_Static_assert(sizeof(struct amd64_float_state) == 512, "FXSAVE ABI");

static boolean_t demux(mach_msg_header_t *in, mach_msg_header_t *out)
{
    mig_reply_setup(in, out);
    ((mig_reply_header_t *)out)->RetCode = MIG_BAD_ID;
    return FALSE;
}

static _Thread_local volatile unsigned long value = 7;
static _Thread_local volatile unsigned long zero;

static void *worker(void *arg) { return arg; }

int main(int argc, char **argv, char **envp)
{
    if (argc || argv[0] || envp[0] || value != 7 || zero) return 1;
    zero = value;
    struct mach_elf_task child = {0};
    if (mach_elf_launch(0, 0, 0, 0, MACH_PORT_NULL, &child) !=
            KERN_INVALID_ARGUMENT || child.task || child.thread) {
        return 8;
    }
    if (!cthread_init()) return 2;
    cthread_t t = cthread_fork(worker, (void *)1);
    if (!t || cthread_join(t) != (void *)1) return 3;
#ifdef SDK_STANDALONE
    char *s = malloc(32);
    if (!s) return 4;
    int r = setjmp(env);
    if (!r) longjmp(env, 5);
    if (r != 5 || snprintf(s, 32, "%lu", 123UL) != 3 || strcmp(s, "123")) return 5;
    free(s);
    if (atexit(finish)) return 6;
    /* No automatic device lookup: no port means an expected write failure. */
    if (printf("test") != -1) return 7;
#endif
    mach_port_t port;
    if (mach_init() == KERN_SUCCESS && mach_error_string(KERN_SUCCESS) &&
        mach_port_allocate(mach_task_self(), MACH_PORT_RIGHT_RECEIVE, &port) == KERN_SUCCESS)
        (void)mach_msg_server(demux, 4096, port);
    return (int)zero;
}
