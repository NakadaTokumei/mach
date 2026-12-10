#ifndef MACH_AMD64_DESCRIPTOR_H
#define MACH_AMD64_DESCRIPTOR_H

#include <stdint.h>

#define AMD64_IDT_COUNT 256
#define AMD64_GDT_COUNT 7
#define AMD64_IST_DF    1
#define AMD64_IST_NMI   2
#define AMD64_IST_MC    3

/* Hardware formats, not compiler-native pointer layouts. */
struct amd64_table_ptr {
    uint16_t limit;
    uint64_t base;
} __attribute__((packed));

struct amd64_tss {
    uint32_t reserved0;
    uint64_t rsp[3];
    uint64_t reserved1;
    uint64_t ist[7];
    uint64_t reserved2;
    uint16_t reserved3;
    uint16_t iomap_base;
} __attribute__((packed));

struct amd64_idt_gate {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t ist;
    uint8_t attributes;
    uint16_t offset_middle;
    uint32_t offset_high;
    uint32_t reserved;
} __attribute__((packed));

void amd64_gdt_build(uint64_t gdt[AMD64_GDT_COUNT],
                     const struct amd64_tss *tss);
void amd64_idt_gate_init(struct amd64_idt_gate *gate, uintptr_t entry,
                         unsigned int ist, unsigned int dpl);
void amd64_descriptor_init(uintptr_t kernel_stack_top);
void amd64_tss_set_rsp0(uintptr_t kernel_stack_top);

#endif
