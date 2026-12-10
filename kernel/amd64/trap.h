#ifndef MACH_AMD64_TRAP_H
#define MACH_AMD64_TRAP_H

#define AMD64_TRAP_BP 3
#define AMD64_TRAP_UD 6
#define AMD64_TRAP_DF 8
#define AMD64_TRAP_GP 13
#define AMD64_TRAP_PF 14
#define AMD64_TRAP_FRAME_QWORDS 22

#ifndef __ASSEMBLER__
#include <stdint.h>

/* Must match trap_entry.S. Long mode pushes SS:RSP even at CPL0. */
struct amd64_trap_frame {
    uint64_t r15, r14, r13, r12, r11, r10, r9, r8;
    uint64_t rdi, rsi, rbp, rdx, rcx, rbx, rax;
    uint64_t vector, error;
    uint64_t rip, cs, rflags, rsp, ss;
};

/* A handler returns nonzero only when the frame can safely resume. */
typedef int (*amd64_trap_handler)(struct amd64_trap_frame *frame);
void amd64_trap_init(void);
void amd64_trap_set_handler(unsigned int vector, amd64_trap_handler handler);
void amd64_trap_dispatch(struct amd64_trap_frame *frame);
#endif
#endif
