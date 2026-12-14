/* RAM devices for the original Mach device service.
 * A record number is a byte offset (record size = 1). */
#include <device/conf.h>
#include <device/device_types.h>
#include <device/io_req.h>
#include <device/ds_routines.h>
#include <mach/mig_support.h>
#include <vm/vm_kern.h>
#include <vm/vm_map.h>
#include <vm/pmap.h>
#include "ata_device.h"

#define RAM_DEVICE_SIZE 4096

/* Dedicated wired backing for ram0, not a page containing unrelated BSS.
 * It remains allocated for the kernel lifetime, including after close. */
static char *ram_device[2];
static char queued_ram[RAM_DEVICE_SIZE];

static vm_offset_t
ram_mmap(int unit, vm_offset_t offset, vm_prot_t protection)
{
    vm_offset_t physical;

    if (unit != 0 || offset != 0 || protection != VM_PROT_READ ||
        ram_device[0] == 0)
        return (vm_offset_t)-1;
    physical = pmap_extract(vm_map_pmap(kernel_map),
        (vm_offset_t)ram_device[0]);
    return physical ? physical / PAGE_SIZE : (vm_offset_t)-1;
}

static int
ram_open(int unit, int mode, io_req_t request)
{
    (void)request;
    if (unit < 0 || unit > 1)
        return D_NO_SUCH_DEVICE;
    if (mode & ~(D_READ | D_WRITE))
        return D_INVALID_OPERATION;
    return D_SUCCESS;
}

static int
ram_close(int unit)
{
    (void)unit;
    return D_SUCCESS;
}

static int
ram_check_request(io_req_t request)
{
    if (request->io_recnum >= RAM_DEVICE_SIZE)
        return D_INVALID_RECNUM;
    if (request->io_count < 0 ||
        ((request->io_op & IO_INBAND) && request->io_count > IO_INBAND_MAX) ||
        request->io_count > RAM_DEVICE_SIZE - request->io_recnum)
        return D_INVALID_SIZE;
    return D_SUCCESS;
}

static int
ram_read(int unit, io_req_t request)
{
    int result = ram_check_request(request);
    if (result != D_SUCCESS)
        return result;
    result = device_read_alloc(request, request->io_count);
    if (result != D_SUCCESS)
        return result;
    if (request->io_count != 0)
        bcopy(ram_device[unit] + request->io_recnum, request->io_data,
            request->io_count);
    /* Unit 1 exercises deferred completion, without pretending to be DMA. */
    if (unit == 1 && !(request->io_op & IO_INBAND)) {
        iodone(request);
        return D_IO_QUEUED;
    }
    return D_SUCCESS;
}

static int
ram_write(int unit, io_req_t request)
{
    int result = ram_check_request(request);
    if (result != D_SUCCESS)
        return result;
    if (!(request->io_op & IO_INBAND)) {
        boolean_t wait;
        result = device_write_get(request, &wait);
        if (result != D_SUCCESS)
            return result;
    }
    if (request->io_count != 0)
        bcopy(request->io_data, ram_device[unit] + request->io_recnum,
            request->io_count);
    return D_SUCCESS;
}

static int
ram_get_status(int unit, dev_flavor_t flavor, dev_status_t status,
    mach_msg_type_number_t *count)
{
    (void)unit;
    if (flavor != DEV_GET_SIZE)
        return D_INVALID_OPERATION;
    if (*count < DEV_GET_SIZE_COUNT)
        return D_INVALID_SIZE;
    status[DEV_GET_SIZE_DEVICE_SIZE] = RAM_DEVICE_SIZE;
    status[DEV_GET_SIZE_RECORD_SIZE] = 1;
    *count = DEV_GET_SIZE_COUNT;
    return D_SUCCESS;
}

void
amd64_device_init(void)
{
    vm_offset_t address;

    if (kmem_alloc(kernel_map, &address, RAM_DEVICE_SIZE) != KERN_SUCCESS)
        __builtin_trap();
    ram_device[0] = (char *)address;
    ram_device[1] = queued_ram;
    for (unsigned int i = 0; i < RAM_DEVICE_SIZE; i++)
        ram_device[0][i] = 0;
    ata_device_init();
}

struct dev_ops dev_name_list[] = {
    {
        .d_name = "ram",
        .d_open = ram_open,
        .d_close = ram_close,
        .d_read = ram_read,
        .d_write = ram_write,
        .d_getstat = ram_get_status,
        .d_setstat = nodev,
        .d_mmap = ram_mmap,
        .d_async_in = nodev,
        .d_reset = nodev,
        .d_port_death = nodev,
        .d_dev_info = nodev,
    },
    {
        .d_name = "ata",
        .d_open = ata_open,
        .d_close = ata_close,
        .d_read = ata_read,
        .d_write = ata_write,
        .d_getstat = ata_get_status,
        .d_setstat = nodev,
        .d_mmap = nomap,
        .d_async_in = nodev,
        .d_reset = nodev,
        .d_port_death = nodev,
        .d_dev_info = ata_dev_info,
    },
};
int dev_name_count = sizeof(dev_name_list) / sizeof(dev_name_list[0]);
struct dev_indirect dev_indirect_list[1];
int dev_indirect_count = 0;
