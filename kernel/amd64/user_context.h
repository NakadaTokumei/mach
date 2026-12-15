#ifndef MACH_AMD64_USER_CONTEXT_H
#define MACH_AMD64_USER_CONTEXT_H

#include <machine/thread.h>
#include <mach/thread_status.h>
#include <mach/kern_return.h>

/* UP only. The scheduler calls save/restore with interrupts masked.
 * Kernel C and trap handlers must not use floating-point or SIMD registers. */
void amd64_user_context_init(void);
void amd64_user_context_reset(pcb_t pcb);
void amd64_user_context_save(pcb_t pcb);
void amd64_user_context_restore(pcb_t pcb);
void amd64_user_tls_save(pcb_t pcb);
void amd64_user_tls_restore(pcb_t pcb);
kern_return_t amd64_user_context_set(pcb_t pcb, int flavor,
    thread_state_t state, natural_t count);
kern_return_t amd64_user_context_get(pcb_t pcb, int flavor,
    thread_state_t state, natural_t *count);

#endif
