#ifndef MACH_AMD64_TCB_H
#define MACH_AMD64_TCB_H
#include <mach/mach_types.h>

/* Private userspace ABI shared by libmach, CRT and C Threads.
 * Compiler TLS uses negative TP offsets; FS:0 remains the self pointer. */
struct mach_tcb {
    natural_t self;
    mach_port_t reply_port;
    unsigned int reply_cleanup;
    void *cthread;
};
struct mach_tcb *mach_tcb_current(void);
/* Only the initial CRT thread may make this one-way transition. */
void mach_mig_enable_threaded(void);

#endif
