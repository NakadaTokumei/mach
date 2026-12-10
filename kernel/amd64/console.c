#include <machine/cpu.h>
#include <machine/console.h>

#define COM1 0x3f8

void amd64_console_init(void)
{
    amd64_outb(COM1 + 1, 0);
    amd64_outb(COM1 + 3, 0x80);
    amd64_outb(COM1, 1);
    amd64_outb(COM1 + 1, 0);
    amd64_outb(COM1 + 3, 3);
    amd64_outb(COM1 + 2, 0xc7);
    amd64_outb(COM1 + 4, 3);
}

static void console_putc(char ch)
{
    /* Do not hang a fatal trap forever if the UART is unavailable. */
    for (unsigned int tries = 0; tries < 100000; ++tries) {
        if (amd64_inb(COM1 + 5) & 0x20) {
            amd64_outb(COM1, ch);
            return;
        }
        __asm__ volatile("pause");
    }
}

void amd64_console_puts(const char *text)
{
    while (*text)
        console_putc(*text++);
}

void amd64_console_hex(uint64_t value)
{
    static const char digits[] = "0123456789abcdef";
    amd64_console_puts("0x");
    for (int shift = 60; shift >= 0; shift -= 4)
        console_putc(digits[(value >> shift) & 15]);
}
