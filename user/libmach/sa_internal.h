#ifndef MACH_SA_INTERNAL_H
#define MACH_SA_INTERNAL_H
#include <stdarg.h>
typedef int (*sa_putc_t)(void *, char);
int _doprnt(const char *, va_list, sa_putc_t, void *);
void _run_atexits(void);
#endif
