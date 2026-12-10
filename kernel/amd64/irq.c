/* PC-compatible interrupt controller and periodic clock for UP Mach.
 * All elevated SPL levels disable maskable interrupts. IRQ callbacks run
 * with IF clear; AST_BLOCK is consumed only at an opted-in safe boundary.
 */
#include <machine/cpu.h>
#include <machine/irq.h>
#include <machine/machspl.h>
#include <machine/trap.h>
#include <machine/user.h>
#include <machine/mach_param.h>
#include <mach/boolean.h>
#include <kern/time_out.h>

#define RFLAGS_IF (1U << 9)
#define PIC_MASTER_CMD  0x20
#define PIC_MASTER_DATA 0x21
#define PIC_SLAVE_CMD   0xa0
#define PIC_SLAVE_DATA  0xa1
#define PIC_MASTER_BASE 0x20
#define PIC_SLAVE_BASE  0x28
#define PIC_EOI         0x20
#define PIT_CHANNEL0    0x40
#define PIT_COMMAND     0x43
#define PIT_INPUT_HZ    1193182U

extern void clock_interrupt(int usec, boolean_t usermode, boolean_t basepri);
extern void softclock(void);
extern _Noreturn void amd64_vm_boot_fail(const char *message);

static int clock_enabled;
static volatile unsigned long clock_irqs;
static int softclock_pending;
#ifdef AMD64_VM_NATIVE_TEST
static spl_t model_if;
#endif

static spl_t mask_interrupts(void)
{
#ifdef AMD64_VM_NATIVE_TEST
    spl_t old = model_if;
    model_if = 0;
    return old;
#else
    unsigned long flags;
    __asm__ volatile("pushfq; popq %0; cli" : "=r"(flags) :: "memory");
    return (spl_t)(flags & RFLAGS_IF);
#endif
}

void splx(spl_t old)
{
    if (old && !clock_enabled)
        amd64_vm_boot_fail("interrupt restore before clock initialization");
#ifdef AMD64_VM_NATIVE_TEST
    model_if = old & RFLAGS_IF;
#else
    if (old & RFLAGS_IF)
        __asm__ volatile("sti" ::: "memory");
    else
        __asm__ volatile("cli" ::: "memory");
#endif
}

spl_t splhigh(void) { return mask_interrupts(); }
spl_t splsched(void) { return mask_interrupts(); }
spl_t splvm(void) { return mask_interrupts(); }
spl_t splimp(void) { return mask_interrupts(); }
spl_t splbio(void) { return mask_interrupts(); }
spl_t spltty(void) { return mask_interrupts(); }
spl_t splclock(void) { return mask_interrupts(); }
spl_t splsoftclock(void) { return mask_interrupts(); }
spl_t spl0(void)
{
    spl_t old = mask_interrupts();
    splx(clock_enabled ? RFLAGS_IF : 0);
    return old;
}

/* Original clock_interrupt can request a deferred softclock at elevated
 * priority. Our IRQ boundary drains it with IF clear before returning. */
void setsoftclock(void)
{
    softclock_pending = 1;
}

static void clock_tick(boolean_t usermode, boolean_t basepri)
{
    ++clock_irqs;
    clock_interrupt(tick, usermode, basepri);
    if (softclock_pending) {
        softclock_pending = 0;
        softclock();
    }
}

#ifndef AMD64_VM_NATIVE_TEST
static void pic_write(uint16_t port, uint8_t value)
{
    amd64_outb(port, value);
    amd64_outb(0x80, 0); /* I/O delay for legacy PIC initialization */
}

static void pic_init(void)
{
    pic_write(PIC_MASTER_DATA, 0xff);
    pic_write(PIC_SLAVE_DATA, 0xff);
    pic_write(PIC_MASTER_CMD, 0x11); /* ICW1: edge triggered, ICW4 follows */
    pic_write(PIC_SLAVE_CMD, 0x11);
    pic_write(PIC_MASTER_DATA, PIC_MASTER_BASE);
    pic_write(PIC_SLAVE_DATA, PIC_SLAVE_BASE);
    pic_write(PIC_MASTER_DATA, 1U << 2); /* slave is on IRQ2 */
    pic_write(PIC_SLAVE_DATA, 2);
    pic_write(PIC_MASTER_DATA, 0x01); /* ICW4: 8086 mode */
    pic_write(PIC_SLAVE_DATA, 0x01);
    pic_write(PIC_MASTER_DATA, 0xff);
    pic_write(PIC_SLAVE_DATA, 0xff);
}

static void pit_init(void)
{
    const unsigned int divisor = (PIT_INPUT_HZ + HZ / 2) / HZ;
    _Static_assert((PIT_INPUT_HZ + HZ / 2) / HZ <= 65535,
        "PIT divisor fits 16 bits");
    amd64_outb(PIT_COMMAND, 0x34); /* channel 0, lo/hi, mode 2, binary */
    amd64_outb(PIT_CHANNEL0, (uint8_t)divisor);
    amd64_outb(PIT_CHANNEL0, (uint8_t)(divisor >> 8));
}

static int timer_interrupt(struct amd64_trap_frame *frame)
{
    clock_tick((frame->cs & 3) != 0, (frame->rflags & RFLAGS_IF) != 0);
    amd64_outb(PIC_MASTER_CMD, PIC_EOI);
    if ((frame->cs & 3) == 0)
        amd64_preempt_irq_return((frame->rflags & RFLAGS_IF) != 0);
    else
        amd64_user_ast(frame);
    return 1;
}
#endif

void amd64_irq_start(void)
{
    (void)mask_interrupts();
    if (clock_enabled)
        amd64_vm_boot_fail("clock already started");
#ifndef AMD64_VM_NATIVE_TEST
    pic_init();
    amd64_trap_set_handler(PIC_MASTER_BASE, timer_interrupt);
    pit_init();
    amd64_outb(PIC_MASTER_DATA, 0xfe); /* IRQ0 only; slave stays masked */
#endif
    clock_enabled = 1;
    (void)spl0();
}

void amd64_irq_stop(void)
{
    (void)mask_interrupts();
#ifndef AMD64_VM_NATIVE_TEST
    amd64_outb(PIC_MASTER_DATA, 0xff);
    amd64_outb(PIC_SLAVE_DATA, 0xff);
#endif
    clock_enabled = 0;
}

int amd64_irq_enabled(void) { return clock_enabled; }
unsigned long amd64_irq_ticks(void) { return clock_irqs; }

void amd64_irq_idle(void)
{
#ifdef AMD64_VM_NATIVE_TEST
    /* Deterministic tick injection only; no claim of actual IRQ delivery. */
    clock_tick(FALSE, TRUE);
#else
    /* STI's interrupt shadow makes enabling and halting atomic to IRQs. */
    __asm__ volatile("sti; hlt; cli" ::: "memory");
#endif
}

#ifdef AMD64_VM_NATIVE_TEST
/* Explicit test injection; no asynchronous host signal or hardware IRQ. */
void amd64_irq_model_tick(void)
{
    spl_t s = mask_interrupts();
    if (clock_enabled && s) {
        clock_tick(FALSE, TRUE);
        amd64_preempt_irq_return(1);
    }
    splx(s);
}
#endif
