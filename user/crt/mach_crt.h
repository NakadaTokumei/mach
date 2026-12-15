#ifndef MACH_CRT_H
#define MACH_CRT_H
#include <mach/mach_types.h>

/* Valid after CRT initialization. MACH_PORT_NULL for ordinary applications. */
extern mach_port_t mach_startup_port;
_Noreturn void mach_exit(int status);

#endif
