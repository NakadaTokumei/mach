#include <stddef.h>
#include <machine/cpu.h>
#include <machine/descriptor.h>

_Static_assert(sizeof(struct amd64_table_ptr) == 10, "GDTR/IDTR size");
_Static_assert(sizeof(struct amd64_tss) == 104, "64-bit TSS size");
_Static_assert(offsetof(struct amd64_tss, rsp) == 4, "TSS RSP offset");
_Static_assert(offsetof(struct amd64_tss, ist) == 36, "TSS IST offset");
_Static_assert(offsetof(struct amd64_tss, iomap_base) == 102, "TSS IOPB offset");
_Static_assert(sizeof(struct amd64_idt_gate) == 16, "64-bit IDT gate size");

/* Pure encoding helpers are also exercised by the native unit test. */
void amd64_gdt_build(uint64_t gdt[AMD64_GDT_COUNT],
                     const struct amd64_tss *tss)
{
    uint64_t base = (uintptr_t)tss;
    uint64_t limit = sizeof(*tss) - 1;

    gdt[0] = 0;
    gdt[1] = 0x00af9a000000ffffUL; /* ring 0, long code */
    gdt[2] = 0x00cf92000000ffffUL; /* ring 0, data */
    gdt[3] = 0x00cff2000000ffffUL; /* ring 3, data */
    gdt[4] = 0x00affa000000ffffUL; /* ring 3, long code */

    /* Available 64-bit TSS: type 9, present, byte granularity. */
    gdt[5] = limit | ((base & 0xffffffUL) << 16) |
             (0x89UL << 40) | (((base >> 24) & 0xffUL) << 56);
    gdt[6] = base >> 32;
}

void amd64_idt_gate_init(struct amd64_idt_gate *gate, uintptr_t entry,
                         unsigned int ist, unsigned int dpl)
{
    gate->offset_low = entry;
    gate->selector = AMD64_KERNEL_CS;
    gate->ist = ist & 7;
    gate->attributes = 0x8e | ((dpl & 3) << 5); /* interrupt gate */
    gate->offset_middle = entry >> 16;
    gate->offset_high = entry >> 32;
    gate->reserved = 0;
}
