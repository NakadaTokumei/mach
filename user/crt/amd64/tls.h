#ifndef MACH_CRT_TLS_H
#define MACH_CRT_TLS_H
#include <mach/mach_types.h>

#include "../../libmach/amd64/tcb.h"

struct mach_tls_block {
    vm_offset_t base;
    vm_size_t size;
    struct mach_tcb *tcb;
};

kern_return_t mach_tls_init(vm_offset_t image, vm_size_t filesz,
    vm_size_t memsz, vm_size_t align);
kern_return_t mach_tls_create(struct mach_tls_block *block);
kern_return_t mach_tls_destroy(struct mach_tls_block *block);
boolean_t mach_tls_ready(void);

#endif
