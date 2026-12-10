#ifndef MACH_AMD64_IRQ_H
#define MACH_AMD64_IRQ_H

/* Single CPU, PIC IRQ0 only. Opt-in kernel IRQ-return scheduling. */
void amd64_irq_start(void);
void amd64_irq_stop(void);
int amd64_irq_enabled(void);
unsigned long amd64_irq_ticks(void);
void amd64_irq_idle(void); /* called with IF clear, returns with IF clear */
void amd64_clock_checks(void);
void amd64_preempt_enter(void);
void amd64_preempt_leave(void);
void amd64_preempt_irq_return(int interrupted_if);
void amd64_preempt_checks(void);
#ifdef AMD64_VM_NATIVE_TEST
void amd64_irq_model_tick(void);
#endif

#endif
