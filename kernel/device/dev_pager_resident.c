/* Resident device pager for the amd64 bootstrap profile.
 *
 * Reuse the original device_map ABI and vm_object_page_map machinery.
 * Unlike dev_pager.c's message-driven pager, this backend publishes only
 * a prevalidated, permanently resident RAM page. No MMIO, block I/O,
 * writable mappings or cache-attribute changes are supported here.
 */
#include <device/dev_pager_resident.h>
#include <device/conf.h>
#include <device/device_types.h>
#include <kern/ipc_kobject.h>
#include <ipc/ipc_space.h>
#include <vm/pmap.h>
#include <vm/vm_page.h>

static vm_offset_t
resident_page(void *data, vm_offset_t offset)
{
    /* Setup validates exactly one page; there is no driver call on fault. */
    assert(offset == 0);
    return *(vm_offset_t *)data;
}

kern_return_t
device_pager_setup(device_t device, vm_prot_t protection,
    vm_offset_t offset, vm_size_t size, ipc_port_t *pager)
{
    vm_offset_t frame, physical;
    vm_object_t object;
    ipc_port_t port, notify, previous;

    *pager = IP_NULL;
    if (protection != VM_PROT_READ || offset != 0 || size != PAGE_SIZE)
        return D_INVALID_OPERATION;
    if (!device->dev_ops->d_mmap || device->dev_ops->d_mmap == nomap)
        return D_INVALID_OPERATION;

    frame = (*device->dev_ops->d_mmap)(device->dev_number, offset, protection);
    if (frame == (vm_offset_t)-1)
        return D_INVALID_OPERATION;
    physical = pmap_phys_address(frame);
    if (!physical || physical / PAGE_SIZE != frame)
        return D_INVALID_OPERATION;

    port = ipc_port_alloc_kernel();
    if (!IP_VALID(port))
        return KERN_RESOURCE_SHORTAGE;

    object = vm_object_allocate(size);
    object->device_resident = TRUE;
    object->internal = FALSE;
    object->temporary = FALSE;
    object->pager_ready = TRUE;
    object->pager_initialized = TRUE;
    vm_object_page_map(object, 0, size, resident_page, &physical);

    /* The port owns the initial object reference. Each mapping takes its
     * own reference and survives the last pager send right and device close.
     * The driver guarantees that the physical backing never goes away. */
    ipc_kobject_set(port, (ipc_kobject_t)object, IKOT_DEVICE_PAGER);
    *pager = ipc_port_make_send(port);
    notify = ipc_port_make_sonce(port);
    ip_lock(port);
    ipc_port_nsrequest(port, port->ip_mscount, notify, &previous);
    assert(previous == IP_NULL);
    return D_SUCCESS;
}

kern_return_t
device_pager_reference(ipc_port_t port, vm_offset_t offset, vm_size_t size,
    vm_prot_t maximum, boolean_t copy, vm_inherit_t inheritance,
    vm_object_t *result)
{
    vm_object_t object;

    *result = VM_OBJECT_NULL;
    if (offset != 0 || size != PAGE_SIZE || copy ||
        inheritance != VM_INHERIT_NONE || (maximum & ~VM_PROT_READ))
        return KERN_INVALID_ARGUMENT;

    ip_lock(port);
    if (!ip_active(port) || ip_kotype(port) != IKOT_DEVICE_PAGER) {
        ip_unlock(port);
        return KERN_INVALID_ARGUMENT;
    }
    object = (vm_object_t)port->ip_kobject;
    vm_object_reference(object);
    ip_unlock(port);
    *result = object;
    return KERN_SUCCESS;
}

void
device_pager_no_senders(ipc_port_t port)
{
    vm_object_t object;

    ip_lock(port);
    if (!ip_active(port) || ip_kotype(port) != IKOT_DEVICE_PAGER ||
        port->ip_srights != 0) {
        ip_unlock(port);
        return;
    }
    object = (vm_object_t)port->ip_kobject;
    /* No new send rights can be made: this port is never exported by name
     * again. Clear the association before dropping its receive right. */
    port->ip_kobject = IKO_NULL;
    port->ip_bits &= ~IO_BITS_KOTYPE;
    ip_unlock(port);
    ipc_port_dealloc_kernel(port);
    vm_object_deallocate(object);
}
