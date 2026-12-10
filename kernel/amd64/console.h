#ifndef MACH_AMD64_CONSOLE_H
#define MACH_AMD64_CONSOLE_H
#include <stdint.h>
void amd64_console_init(void);
void amd64_console_puts(const char *text);
void amd64_console_hex(uint64_t value);
#endif
