/* User copies: fault-in pages at base SPL, then revalidate the complete
 * interval with IRQs masked. No scheduling or faulting in the copy itself.
 * UP bring-up only; a future SMP implementation needs pinning/locking. */
#include <machine/user.h>
#include <machine/mach_pmap.h>
#include <machine/machspl.h>
#include <kern/thread.h>
#include <kern/task.h>
#include <vm/vm_map.h>
#include <vm/vm_kern.h>
#include <mach/vm_param.h>

static int user_copy(vm_offset_t user, vm_offset_t kernel, vm_size_t size,
    unsigned int writing, unsigned int transfer)
{
    if (!size)
        return 0;
    if (user < VM_MIN_ADDRESS || user >= VM_MAX_ADDRESS ||
        size > VM_MAX_ADDRESS - user)
        return 1;
    spl_t s = splhigh();
    vm_map_t map = current_map();
    pmap_t pmap = map ? vm_map_pmap(map) : PMAP_NULL;
    unsigned int required = AMD64_PMAP_USER | AMD64_PMAP_READ |
        (writing ? AMD64_PMAP_WRITE : 0);
    if (!pmap || pmap == kernel_pmap || pmap != amd64_mach_pmap_current())
        goto fail;
    /* The resident fast path must not call the potentially blocking VM
     * resolver while an elevated SPL is held. Resolve missing or COW
     * pages first, then validate every translation again before copying. */
    for (vm_offset_t page = trunc_page(user); page < user + size; page += PAGE_SIZE) {
        unsigned int prot;
        if (amd64_pmap_extract(pmap, page, 0, &prot) &&
            (prot & required) == required)
            continue;
        splx(s);
        kern_return_t result = amd64_user_fault_resolve(page,
            writing ? VM_PROT_WRITE : VM_PROT_READ);
        s = splhigh();
        if (result != KERN_SUCCESS || current_map() != map ||
            amd64_mach_pmap_current() != pmap)
            goto fail;
    }
    /* In particular a later fault may have revoked a prior COW mapping.
     * No partial data write is allowed if any leaf now fails validation. */
    for (vm_offset_t page = trunc_page(user); page < user + size; page += PAGE_SIZE) {
        unsigned int prot;
        if (!amd64_pmap_extract(pmap, page, 0, &prot) ||
            (prot & required) != required)
            goto fail;
    }
    if (transfer) {
        unsigned char *dst = (void *)(writing ? user : kernel);
        const unsigned char *src = (const void *)(writing ? kernel : user);
        for (vm_size_t i = 0; i < size; ++i)
            dst[i] = src[i];
    }
    splx(s);
    return 0;
fail:
    splx(s);
    return 1;
}

int copyin(vm_offset_t from, vm_offset_t to, vm_size_t size)
{
    return user_copy(from, to, size, 0, 1);
}
int copyout(vm_offset_t from, vm_offset_t to, vm_size_t size)
{
    return user_copy(to, from, size, 1, 1);
}
int copyinmsg(vm_offset_t from, vm_offset_t to, vm_size_t size)
{
    return copyin(from, to, size);
}
int copyoutmsg(vm_offset_t from, vm_offset_t to, vm_size_t size)
{
    return copyout(from, to, size);
}

/* Check/fault writable pages before IPC publishes rights into a namespace. */
int amd64_user_write_check(vm_offset_t address, vm_size_t size)
{
    return user_copy(address, 0, size, 1, 0);
}
