#ifndef MACH_AMD64_THREAD_STATUS_H
#define MACH_AMD64_THREAD_STATUS_H

#include <mach/machine/vm_types.h>

/* Native integer register state, in natural_t-sized Mach ABI words. */
#define AMD64_THREAD_STATE 1
struct amd64_thread_state {
    natural_t rax, rbx, rcx, rdx, rsi, rdi, rbp, rsp;
    natural_t r8, r9, r10, r11, r12, r13, r14, r15;
    natural_t rip, rflags, cs, ss;
};

#define AMD64_THREAD_STATE_COUNT \
    (sizeof(struct amd64_thread_state) / sizeof(natural_t))

#endif
