#include <mach.h>
#include <mach/thread_status.h>
#include <mach/machine/startup.h>
#include "tls.h"

/* Set once by the CRT, before any additional thread is created. */
static vm_offset_t template_image;
static vm_size_t template_filesz, template_memsz, template_align;
static boolean_t template_ready;

static kern_return_t tls_allocate(vm_offset_t image, vm_size_t filesz,
    vm_size_t memsz, vm_size_t align, struct mach_tls_block *block)
{
    if (!memsz) {
        if (image || filesz || align) return KERN_INVALID_ARGUMENT;
        align = sizeof(natural_t);
    }
    if (memsz > MACH_TLS_MAX_SIZE || filesz > memsz ||
        (filesz && (!image || filesz > (vm_offset_t)-1 - image)) ||
        !align || align > MACH_TLS_MAX_ALIGN || (align & (align - 1)) ||
        (image & (align - 1))) return KERN_INVALID_ARGUMENT;

    vm_size_t span = (memsz + align - 1) & ~(align - 1);
    vm_size_t offset = (span + sizeof(natural_t) - 1) & ~(sizeof(natural_t) - 1);
    vm_size_t size = offset + sizeof(struct mach_tcb);
    vm_offset_t base = 0;
    kern_return_t kr = vm_allocate(mach_task_self(), &base, size, TRUE);
    if (kr != KERN_SUCCESS) return kr;

    unsigned char *data = (unsigned char *)(base + offset - span);
    const unsigned char *src = (const unsigned char *)image;
    for (vm_size_t i = 0; i < span; ++i)
        data[i] = i < filesz ? src[i] : 0;
    struct mach_tcb *tcb = (void *)(base + offset);
    *tcb = (struct mach_tcb){ .self = (natural_t)tcb };
    *block = (struct mach_tls_block){ base, size, tcb };
    return KERN_SUCCESS;
}

boolean_t mach_tls_ready(void) { return template_ready; }

kern_return_t mach_tls_create(struct mach_tls_block *block)
{
    if (!template_ready || !block) return KERN_INVALID_ARGUMENT;
    return tls_allocate(template_image, template_filesz, template_memsz,
        template_align, block);
}

kern_return_t mach_tls_destroy(struct mach_tls_block *block)
{
    if (!block || !block->size) return KERN_INVALID_ARGUMENT;
    kern_return_t kr = vm_deallocate(mach_task_self(), block->base, block->size);
    if (kr == KERN_SUCCESS) *block = (struct mach_tls_block){0};
    return kr;
}

kern_return_t mach_tls_init(vm_offset_t image, vm_size_t filesz,
    vm_size_t memsz, vm_size_t align)
{
    struct mach_tls_block block;
    kern_return_t kr = tls_allocate(image, filesz, memsz, align, &block);
    if (kr != KERN_SUCCESS) return kr;
    struct amd64_tls_state tls = { (natural_t)block.tcb };
    mach_port_t thread = mach_thread_self();
    if (!MACH_PORT_VALID(thread)) {
        kr = KERN_RESOURCE_SHORTAGE;
    } else {
        kr = thread_set_state(thread, AMD64_TLS_STATE, (thread_state_t)&tls,
            AMD64_TLS_STATE_COUNT);
        (void)mach_port_deallocate(mach_task_self(), thread);
    }
    if (kr != KERN_SUCCESS) {
        (void)mach_tls_destroy(&block);
        return kr;
    }
    template_image = image;
    template_filesz = filesz;
    template_memsz = memsz;
    template_align = align;
    template_ready = TRUE;
    return KERN_SUCCESS;
}
