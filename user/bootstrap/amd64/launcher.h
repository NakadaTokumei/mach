#ifndef AMD64_BOOTSTRAP_LAUNCHER_H
#define AMD64_BOOTSTRAP_LAUNCHER_H
#include <mach/mach_types.h>

/* Start an already populated task using the static AMD64 startup ABI.
 * The caller owns the task right and receives one thread send uref. */
kern_return_t bootstrap_launch_task(mach_port_t task, natural_t entry,
    natural_t stack_top, natural_t argument, mach_port_t *thread);
struct amd64_thread_state;
kern_return_t bootstrap_launch_state(mach_port_t task,
    struct amd64_thread_state *state, mach_port_t *thread);
#endif
