#ifndef _DEVICE_DEV_PAGER_RESIDENT_H_
#define _DEVICE_DEV_PAGER_RESIDENT_H_

#include <device/dev_hdr.h>
#include <ipc/ipc_port.h>
#include <vm/vm_object.h>

/* Restricted pager for permanently resident, coherent RAM device pages. */
extern kern_return_t device_pager_setup(device_t, vm_prot_t, vm_offset_t,
    vm_size_t, ipc_port_t *);
extern kern_return_t device_pager_reference(ipc_port_t, vm_offset_t,
    vm_size_t, vm_prot_t, boolean_t, vm_inherit_t, vm_object_t *);
extern void device_pager_no_senders(ipc_port_t);

#endif
