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

/* FXSAVE64 layout, expressed as native Mach words on the MIG wire.
 * The kernel owns mxcsr_mask and clears reserved fields on copyout. */
#define AMD64_FLOAT_STATE 2
struct amd64_float_state {
    unsigned short control, status;
    unsigned char tag, reserved0;
    unsigned short opcode;
    natural_t ip, dp;
    unsigned int mxcsr, mxcsr_mask;
    unsigned char st[8][16];
    unsigned char xmm[16][16];
    unsigned char reserved[96];
};
#define AMD64_FLOAT_STATE_COUNT \
    (sizeof(struct amd64_float_state) / sizeof(natural_t))

/* FS base is the static TLS anchor; GS and FSGSBASE are not exposed. */
#define AMD64_TLS_STATE 3
struct amd64_tls_state {
    natural_t fs_base;
};
#define AMD64_TLS_STATE_COUNT \
    (sizeof(struct amd64_tls_state) / sizeof(natural_t))

#endif
