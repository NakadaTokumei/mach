#ifndef MACH_AMD64_BOOTSTRAP_SERVICE_H
#define MACH_AMD64_BOOTSTRAP_SERVICE_H
#include <mach/mach_types.h>
kern_return_t amd64_bootstrap_ports(task_t, mach_port_t *, mach_port_t *);
void amd64_bootstrap_ipc_checks(void);
void amd64_default_pager_roundtrip(void);
_Noreturn void amd64_bootstrap_start(void);
#endif
