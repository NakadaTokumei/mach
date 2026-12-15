#ifndef MACH_AMD64_THREAD_H
#define MACH_AMD64_THREAD_H

#include <machine/context.h>
#include <machine/trap.h>
#include <mach/machine/vm_types.h>
#include <mach/machine/thread_status.h>

/* User trap-frame storage and active kernel context. */
struct pcb {
    struct amd64_trap_frame user_state;
    struct amd64_context kernel_context;
    /* Zones guarantee word alignment, not the 16-byte FXSAVE alignment. */
    unsigned char fp_storage[sizeof(struct amd64_float_state) + 15];
    natural_t fs_base;
    unsigned int user_state_valid;
    unsigned long user_ast_requests;
    unsigned long user_page_faults;
    vm_offset_t user_fault_address;
    unsigned int user_fault_result;
    unsigned int preemptible; /* explicitly safe kernel region */
    unsigned int preempt_active; /* suspended IRQ-return scheduling */
    volatile unsigned long preemptions; /* actual switches, not merely AST requests */
};
typedef struct pcb *pcb_t;

/* Legacy MI stack allocation must not infer an int return on LP64. */
struct thread;
extern vm_offset_t stack_detach(struct thread *thread);
extern void stack_attach(struct thread *thread, vm_offset_t stack,
    void (*resume)(struct thread *));
extern void pcb_init(struct thread *thread);
extern void pcb_terminate(struct thread *thread);
extern void pcb_collect(struct thread *thread);

#define USER_REGS(thread) (&(thread)->pcb->user_state)

#endif
