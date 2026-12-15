#include <mach/mach_traps.h>
#include <mach/mach_port.h>
#include <mach/mach_interface.h>
#include <mach/thread_status.h>
#include "launcher.h"

kern_return_t bootstrap_launch_state(mach_port_t task,
    struct amd64_thread_state *state, mach_port_t *thread)
{
    *thread = MACH_PORT_NULL;
    kern_return_t kr = thread_create(task, thread);
    if (kr != KERN_SUCCESS) return kr;
    kr = thread_set_state(*thread, AMD64_THREAD_STATE, (thread_state_t)state,
        AMD64_THREAD_STATE_COUNT);
    if (kr == KERN_SUCCESS) kr = thread_resume(*thread);
    if (kr != KERN_SUCCESS) {
        (void)thread_terminate(*thread);
        (void)mach_port_deallocate(mach_task_self(), *thread);
        *thread = MACH_PORT_NULL;
    }
    return kr;
}

kern_return_t bootstrap_launch_task(mach_port_t task, natural_t entry,
    natural_t stack_top, natural_t argument, mach_port_t *thread)
{
    struct amd64_thread_state state = {
        .rip = entry, .rsp = stack_top, .rdi = argument,
        .cs = 0x23, .ss = 0x1b, .rflags = 0x202
    };
    return bootstrap_launch_state(task, &state, thread);
}
