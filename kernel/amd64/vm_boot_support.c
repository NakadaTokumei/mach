/* UP bootstrap support and freestanding console/memory routines. */
#include <machine/cpu.h>
#include <machine/console.h>
#include <machine/machspl.h>
#include <kern/thread.h>
#include <kern/sched_prim.h>
#include <stdarg.h>
#include <stddef.h>

static struct thread bootstrap_thread;
extern thread_t active_threads[NCPUS];

void amd64_vm_boot_thread_init(void)
{
    bootstrap_thread.vm_privilege = FALSE;
    active_threads[0] = &bootstrap_thread;
}

_Noreturn void amd64_vm_boot_fail(const char *message)
{
    amd64_console_puts("Mach bootstrap: FAIL: ");
    amd64_console_puts(message);
    amd64_console_puts("\r\n");
#ifdef AMD64_VM_NATIVE_TEST
    extern _Noreturn void amd64_vm_native_exit(int status);
    amd64_vm_native_exit(1);
#else
    amd64_outl(0xf4, 0x11);
    amd64_halt();
#endif
    __builtin_unreachable();
}

/* Freestanding byte primitives, including overlapping bcopy. */
void *memset(void *dst, int value, size_t size)
{
    unsigned char *p = dst;
    for (size_t i = 0; i < size; ++i) p[i] = (unsigned char)value;
    return dst;
}
void *memcpy(void *dst, const void *src, size_t size)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    for (size_t i = 0; i < size; ++i) d[i] = s[i];
    return dst;
}
void *memmove(void *dst, const void *src, size_t size)
{
    unsigned char *d = dst;
    const unsigned char *s = src;
    if ((uintptr_t)d > (uintptr_t)s && (uintptr_t)d - (uintptr_t)s < size) {
        for (size_t i = size; i != 0; --i) d[i - 1] = s[i - 1];
    } else {
        memcpy(d, s, size);
    }
    return dst;
}
void bzero(void *dst, size_t size) { memset(dst, 0, size); }
void bcopy(const void *src, void *dst, size_t size) { memmove(dst, src, size); }

/* Console formatting is deliberately limited to the bootstrap diagnostics. */
static void put_char(char c)
{
    char text[2] = {c, 0};
    if (c == '\n') amd64_console_puts("\r");
    amd64_console_puts(text);
}
static void put_number(unsigned long value, unsigned int base)
{
    static const char digits[] = "0123456789abcdef";
    char buf[32];
    unsigned int n = 0;
    do { buf[n++] = digits[value % base]; value /= base; } while (value);
    while (n) put_char(buf[--n]);
}
static void boot_vprintf(const char *fmt, va_list args)
{
    while (*fmt) {
        if (*fmt != '%') { put_char(*fmt++); continue; }
        ++fmt;
        int wide = *fmt == 'l';
        if (wide) ++fmt;
        if (!*fmt) break;
        switch (*fmt++) {
        case '%': put_char('%'); break;
        case 's': {
            const char *s = va_arg(args, const char *);
            amd64_console_puts(s ? s : "(null)"); break;
        }
        case 'c': put_char((char)va_arg(args, int)); break;
        case 'd': {
            long n = wide ? va_arg(args, long) : va_arg(args, int);
            if (n < 0) put_char('-');
            put_number(n < 0 ? 0UL - (unsigned long)n : (unsigned long)n, 10);
            break;
        }
        case 'u': put_number(wide ? va_arg(args, unsigned long) : va_arg(args, unsigned int), 10); break;
        case 'x': put_number(wide ? va_arg(args, unsigned long) : va_arg(args, unsigned int), 16); break;
        case 'p': amd64_console_hex((uintptr_t)va_arg(args, void *)); break;
        default: amd64_console_puts("<unsupported format>"); return;
        }
    }
}
void printf(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    boot_vprintf(fmt, args);
    va_end(args);
}
_Noreturn void panic(const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    amd64_console_puts("panic: ");
    boot_vprintf(fmt, args);
    va_end(args);
    amd64_vm_boot_fail("panic");
}
void Assert(const char *file, int line)
{
    printf("assert: %s:%d\n", file, line);
    amd64_vm_boot_fail("assertion");
}
