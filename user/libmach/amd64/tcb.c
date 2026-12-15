#include "tcb.h"

struct mach_tcb *mach_tcb_current(void)
{
    struct mach_tcb *tcb;
    __asm__ volatile("movq %%fs:0,%0" : "=r"(tcb));
    return tcb;
}
