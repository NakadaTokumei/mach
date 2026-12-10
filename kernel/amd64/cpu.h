#ifndef MACH_AMD64_CPU_H
#define MACH_AMD64_CPU_H

/* Shared selector values for the bootstrap GDT and the permanent GDT. */
#define AMD64_KERNEL_CS 0x08
#define AMD64_KERNEL_DS 0x10
#define AMD64_USER_DS   0x1b
#define AMD64_USER_CS   0x23
#define AMD64_TSS_SEL   0x28

#ifndef __ASSEMBLER__
#include <stdint.h>

static inline void amd64_outb(uint16_t port, uint8_t value)
{
    __asm__ volatile("outb %0,%1" : : "a"(value), "Nd"(port));
}

/* isa-debug-exit is configured as a 32-bit I/O register. */
static inline void amd64_outl(uint16_t port, uint32_t value)
{
    __asm__ volatile("outl %0,%1" : : "a"(value), "Nd"(port) : "memory");
}

static inline uint8_t amd64_inb(uint16_t port)
{
    uint8_t value;
    __asm__ volatile("inb %1,%0" : "=a"(value) : "Nd"(port));
    return value;
}

static inline uint64_t amd64_read_cr2(void)
{
    uint64_t value;
    __asm__ volatile("mov %%cr2,%0" : "=r"(value));
    return value;
}

static inline void amd64_halt(void)
{
    __asm__ volatile("cli" ::: "memory");
    for (;;)
        __asm__ volatile("hlt");
}
#endif
#endif
