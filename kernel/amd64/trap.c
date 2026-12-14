#include <stddef.h>
#include <machine/console.h>
#include <machine/cpu.h>
#include <machine/descriptor.h>
#include <machine/trap.h>
#include <machine/user.h>

_Static_assert(offsetof(struct amd64_trap_frame, rax) == 112, "trap GPR layout");
_Static_assert(offsetof(struct amd64_trap_frame, vector) == 120, "trap vector");
_Static_assert(offsetof(struct amd64_trap_frame, error) == 128, "trap error");
_Static_assert(offsetof(struct amd64_trap_frame, rip) == 136, "trap RIP");
_Static_assert(offsetof(struct amd64_trap_frame, rsp) == 160, "trap RSP");
_Static_assert(sizeof(struct amd64_trap_frame) == AMD64_TRAP_FRAME_QWORDS * 8, "trap frame size");

extern const uintptr_t amd64_vector_table[AMD64_IDT_COUNT];
static struct amd64_idt_gate idt[AMD64_IDT_COUNT] __attribute__((aligned(16)));
static amd64_trap_handler handlers[AMD64_IDT_COUNT];

void amd64_trap_init(void)
{
    struct amd64_table_ptr idtr;

    for (unsigned int vector = 0; vector < AMD64_IDT_COUNT; ++vector) {
        unsigned int ist = 0;
        if (vector == AMD64_TRAP_DF)
            ist = AMD64_IST_DF;
        else if (vector == 2)
            ist = AMD64_IST_NMI;
        else if (vector == 18)
            ist = AMD64_IST_MC;
        amd64_idt_gate_init(&idt[vector], amd64_vector_table[vector], ist, 0);
    }
    idtr.limit = sizeof(idt) - 1;
    idtr.base = (uintptr_t)idt;
    __asm__ volatile("lidt %0" : : "m"(idtr) : "memory");

    /* Keep hardware IRQs masked until the clock driver is ready. */
    amd64_outb(0x21, 0xff);
    amd64_outb(0xa1, 0xff);
}

/* Bootstrap CPU, interrupts disabled; not a concurrent registration API. */
void amd64_trap_set_handler(unsigned int vector, amd64_trap_handler handler)
{
    if (vector < AMD64_IDT_COUNT)
        handlers[vector] = handler;
}

/* Expose the reserved bring-up gate only while its test handler is
 * installed. INT3 and the Mach trap gate are configured separately. */
void amd64_trap_user_probe_gate(int enabled)
{
    amd64_idt_gate_init(&idt[AMD64_USER_PROBE_VECTOR],
        amd64_vector_table[AMD64_USER_PROBE_VECTOR], 0, enabled ? 3 : 0);
}

#ifdef AMD64_USER_TRAPS
void amd64_trap_mach_gate(void)
{
    /* INT3 is the architectural user breakpoint; other exception gates
     * retain DPL0. Hardware faults are independent of gate DPL. */
    amd64_idt_gate_init(&idt[AMD64_TRAP_BP],
        amd64_vector_table[AMD64_TRAP_BP], 0, 3);
    amd64_trap_set_handler(AMD64_MACH_TRAP_VECTOR, amd64_mach_trap);
    amd64_idt_gate_init(&idt[AMD64_MACH_TRAP_VECTOR],
        amd64_vector_table[AMD64_MACH_TRAP_VECTOR], 0, 3);
}
#endif

void amd64_trap_dispatch(struct amd64_trap_frame *frame)
{
    uint64_t vector = frame->vector;
    uint64_t cr2 = vector == AMD64_TRAP_PF ? amd64_read_cr2() : 0;

    if (vector < AMD64_IDT_COUNT && handlers[vector] && handlers[vector](frame))
        return;

#ifdef AMD64_USER_TRAPS
    if (vector == AMD64_TRAP_PF && amd64_user_page_fault(frame, cr2))
        return;
    if (amd64_user_trap_exception(frame))
        return;
#endif

    amd64_console_puts("Fatal amd64 trap: vector=");
    amd64_console_hex(vector);
    amd64_console_puts(" error=");
    amd64_console_hex(frame->error);
    amd64_console_puts(" rip=");
    amd64_console_hex(frame->rip);
    if (vector == AMD64_TRAP_PF) {
        amd64_console_puts(" cr2=");
        amd64_console_hex(cr2);
    }
    amd64_console_puts("\r\n");
    amd64_outl(0xf4, 0x11); /* optional QEMU debug exit */
    amd64_halt();
}
