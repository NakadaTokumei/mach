#ifndef MACH_AMD64_CONTEXT_H
#define MACH_AMD64_CONTEXT_H

/* Shared C/assembly offsets; the C implementation checks every field. */
#define AMD64_CTX_RBX 0
#define AMD64_CTX_RBP 8
#define AMD64_CTX_R12 16
#define AMD64_CTX_R13 24
#define AMD64_CTX_R14 32
#define AMD64_CTX_R15 40
#define AMD64_CTX_RSP 48
#define AMD64_CTX_RIP 56
#define AMD64_CTX_SIZE 64

#ifndef __ASSEMBLER__
#include <stddef.h>
#include <stdint.h>

/* Cooperative kernel context, not a user PCB or complete CPU state. */
struct amd64_context {
    uint64_t rbx, rbp, r12, r13, r14, r15, rsp, rip;
};

typedef void (*amd64_context_entry)(void *arg);
typedef void (*amd64_context_finish)(void);

int amd64_context_init(struct amd64_context *ctx, void *stack, size_t size,
                       amd64_context_entry entry, void *arg,
                       amd64_context_finish finish);
/* Reset a live kernel stack and run a non-returning continuation. */
void amd64_context_restart(void *stack_top, amd64_context_finish entry,
                           amd64_context_finish finish) __attribute__((noreturn));
/* Same address space; caller controls interrupts and owns both stacks. */
void amd64_context_switch(struct amd64_context *old,
                          const struct amd64_context *next);
#endif
#endif
