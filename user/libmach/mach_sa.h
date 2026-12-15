#ifndef MACH_STANDALONE_H
#define MACH_STANDALONE_H
#include <stddef.h>
#include <stdarg.h>
#include <mach/mach_types.h>

/* Standalone MK83A runtime, not a complete C/POSIX library. */
size_t strlen(const char *);
char *strcpy(char *, const char *);
char *strncpy(char *, const char *, size_t);
char *strcat(char *, const char *);
int strcmp(const char *, const char *);
void *memcpy(void *, const void *, size_t);
void *memset(void *, int, size_t);
void *memmove(void *, const void *, size_t);
int memcmp(const void *, const void *, size_t);
void bcopy(const void *, void *, size_t);
void bzero(void *, size_t);
void *malloc(size_t);
void *calloc(size_t, size_t);
void *realloc(void *, size_t);
void free(void *);
int snprintf(char *, size_t, const char *, ...);
int vsnprintf(char *, size_t, const char *, va_list);
int sprintf(char *, const char *, ...);
int vsprintf(char *, const char *, va_list);
int printf(const char *, ...);
int vprintf(const char *, va_list);
/* Borrowed open device send right. Caller keeps it alive during output. */
void mach_sa_set_console(mach_port_t);
kern_return_t get_privileged_ports(mach_port_t *, mach_port_t *);
int atexit(void (*)(void));
_Noreturn void exit(int);
_Noreturn void _exit(int);
_Noreturn void panic(const char *, ...);
#endif
