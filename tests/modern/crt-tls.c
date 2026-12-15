/* Link the real libcrt.a TLS object. RPC mocks observe but never install FS. */
#include <mach.h>
#include <mach/thread_status.h>
#include <mach/machine/startup.h>
#include "../../user/crt/amd64/tls.h"

mach_port_t mach_task_self_ = 11;
static _Alignas(4096) unsigned char storage[4096];
static _Alignas(64) unsigned char template[64] = {1, 2, 3, 4, 5};
static vm_size_t allocated;
static vm_offset_t tp;
static unsigned allocations, frees, drops, sets;
static kern_return_t failure;

kern_return_t vm_allocate(mach_port_t task, vm_offset_t *addr, vm_size_t size, boolean_t anywhere)
{
    if (task != 11 || !anywhere || size > sizeof(storage)) return KERN_INVALID_ARGUMENT;
    ++allocations;
    allocated = size;
    for (unsigned i = 0; i < sizeof(storage); ++i) storage[i] = 0xff;
    *addr = (vm_offset_t)storage;
    return KERN_SUCCESS;
}

kern_return_t vm_deallocate(mach_port_t task, vm_offset_t addr, vm_size_t size)
{
    if (task != 11 || addr != (vm_offset_t)storage || size != allocated)
        return KERN_INVALID_ARGUMENT;
    ++frees;
    return KERN_SUCCESS;
}

mach_port_t mach_thread_self(void) { return 22; }

kern_return_t mach_port_deallocate(mach_port_t task, mach_port_t name)
{
    if (task != 11 || name != 22) return KERN_INVALID_ARGUMENT;
    ++drops;
    return KERN_SUCCESS;
}

kern_return_t thread_set_state(mach_port_t thread, int flavor, thread_state_t state,
    mach_msg_type_number_t count)
{
    if (thread != 22 || flavor != AMD64_TLS_STATE || count != AMD64_TLS_STATE_COUNT)
        return KERN_INVALID_ARGUMENT;
    ++sets;
    tp = ((struct amd64_tls_state *)state)->fs_base;
    return failure;
}

int main(void)
{
    if (mach_tls_init((vm_offset_t)template, 5, 72, 64) ||
        tp != (vm_offset_t)storage + 128 || *(natural_t *)tp != tp ||
        allocated != 128 + sizeof(struct mach_tcb) || allocations != 1 || sets != 1 || drops != 1 || frees)
        return 1;
    for (unsigned i = 0; i < 128; ++i)
        if (storage[i] != (i < 5 ? template[i] : 0)) return 2;
    /* Byte alignment must preserve the compiler's negative TP displacement. */
    if (mach_tls_init((vm_offset_t)template, 3, 5, 1) ||
        tp != (vm_offset_t)storage + 8 || *(natural_t *)tp != tp ||
        storage[3] != 1 || storage[4] != 2 || storage[5] != 3 || storage[6] || storage[7])
        return 3;
    if (mach_tls_init(0, 0, 0, 0) || tp != (vm_offset_t)storage || *(natural_t *)tp != tp)
        return 4;
    if (mach_tls_init((vm_offset_t)template, 8, 4, 8) != KERN_INVALID_ARGUMENT ||
        mach_tls_init((vm_offset_t)template, 0, 8, 3) != KERN_INVALID_ARGUMENT ||
        allocations != 3) return 5;
    struct mach_tls_block clone;
    if (mach_tls_create(&clone) || clone.tcb->self != (natural_t)clone.tcb ||
        clone.tcb->reply_port || clone.tcb->cthread || clone.tcb->reply_cleanup ||
        mach_tls_destroy(&clone) || clone.size) return 8;
    failure = KERN_FAILURE;
    if (mach_tls_init((vm_offset_t)template, 0, 64, 64) != KERN_FAILURE ||
        allocations != 5 || sets != 4 || drops != 4 || frees != 2)
        return 6;
    for (unsigned i = 0; i < 64; ++i) if (storage[i]) return 7;
    return 0;
}
