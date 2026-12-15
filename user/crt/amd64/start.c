#include <mach.h>
#include <mach/mig_support.h>
#include <mach/machine/startup.h>
#include "../mach_crt.h"
#include "tls.h"

extern int main(int, char **, char **);
/* The standalone archive provides this hook if atexit/exit is linked. */
extern void _run_atexits(void) __attribute__((weak));
mach_port_t mach_startup_port;

_Noreturn void mach_exit(int status)
{
    /* No process parent or wait status ABI exists yet. */
    (void)status;
    /* On initialization failure the cached right may not exist. */
#undef mach_task_self
    mach_port_t task = MACH_PORT_VALID(mach_task_self_) ?
        mach_task_self_ : mach_task_self();
    if (MACH_PORT_VALID(task)) (void)task_terminate(task);
    __builtin_trap();
}

_Noreturn void mach_crt_start(const natural_t *stack, mach_port_t startup_port)
{
    int argc = (int)*stack++;
    char **argv = (char **)stack;
    char **envp = argv + argc + 1;
    char **end = envp;
    while (*end) ++end;
    const natural_t *aux = (const natural_t *)(end + 1);
    vm_offset_t image = 0;
    vm_size_t filesz = 0, memsz = 0, align = 0, pagesz = 0;
    for (; aux[0] != MACH_AT_NULL; aux += 2) {
        switch (aux[0]) {
        case MACH_AT_PAGESZ: pagesz = aux[1]; break;
        case MACH_AT_TLS_IMAGE: image = aux[1]; break;
        case MACH_AT_TLS_FILESZ: filesz = aux[1]; break;
        case MACH_AT_TLS_MEMSZ: memsz = aux[1]; break;
        case MACH_AT_TLS_ALIGN: align = aux[1]; break;
        }
    }
    mach_startup_port = startup_port;
    mig_init(0);
    if (mach_init() != KERN_SUCCESS || pagesz != vm_page_size ||
        mach_tls_init(image, filesz, memsz, align) != KERN_SUCCESS)
        mach_exit(1);
    mach_mig_enable_threaded();
    int status = main(argc, argv, envp);
    if (_run_atexits) _run_atexits();
    mach_exit(status);
}
