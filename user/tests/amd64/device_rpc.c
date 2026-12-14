/* Exercise the original generated device client, not driver entry points. */
#include <device/device.h>
#include <mach/mach_port.h>
#include <mach/mach_traps.h>
#include <mach/mig_errors.h>
#include <mach/mig_support.h>
#include <mach/mach_interface.h>

/* A non-page-aligned OOL write must preserve exactly the requested bytes. */
static int
ool_roundtrip(mach_port_t device)
{
    mach_port_t task = mach_task_self();
    char source[520];
    io_buf_ptr_t output = 0;
    mach_msg_type_number_t count = 0;
    int written = 0, result = 0;
    const unsigned int length = 513;

    char *input = source + 7;
    for (unsigned int i = 0; i < length; i++)
        input[i] = (char)(i ^ 0x69);
    if (device_write(device, D_WRITE, 128, input, length, &written) != D_SUCCESS ||
        written != length)
        result = 2;
    else if (device_read(device, D_READ, 128, length, &output, &count) != D_SUCCESS ||
        count != length)
        result = 3;
    else {
#ifdef AMD64_RPC_NATIVE
        /* The host bridge has no demand-fault handler. Read the returned
         * mapping via the kernel OOL copyin, then compare using in-band I/O. */
        if (device_write(device, D_WRITE, 1024, output, length, &written) != D_SUCCESS ||
            written != length)
            result = 4;
        for (unsigned int i = 0; result == 0 && i < length; i += IO_INBAND_MAX) {
            io_buf_ptr_inband_t sample;
            mach_msg_type_number_t n = length - i;
            if (n > IO_INBAND_MAX) n = IO_INBAND_MAX;
            mach_msg_type_number_t got = n;
            if (device_read_inband(device, D_READ, 1024 + i, n, sample, &got) != D_SUCCESS || got != n) {
                result = 4;
                break;
            }
            for (unsigned int j = 0; j < n; j++)
                if (sample[j] != input[i + j]) result = 4;
        }
#else
        for (unsigned int i = 0; i < length; i++)
            if (input[i] != output[i]) {
                result = 4;
                break;
            }
#endif
    }
    if (output != 0 && count != 0)
        vm_deallocate(task, (vm_address_t)output, count);
    return result;
}

/* Verify capability bounds, live data and independent mapping lifetime. */
static unsigned int
resident_mapping_check(mach_port_t task, mach_port_t device,
    char *input, vm_address_t *mapping)
{
    /* Only a single read-only page may be exported, never executable or
     * writable. The mapping remains valid after the pager right is dropped. */
    mach_port_t pager = MACH_PORT_NULL;
    vm_address_t mapped = 0;
    int written;
    if (device_map(device, VM_PROT_WRITE, 0, 4096, &pager, 0) != D_INVALID_OPERATION ||
        device_map(device, VM_PROT_READ, 4096, 4096, &pager, 0) != D_INVALID_OPERATION ||
        device_map(device, VM_PROT_READ, 0, 8192, &pager, 0) != D_INVALID_OPERATION ||
        device_map(device, VM_PROT_READ, 0, 4096, &pager, 1) != D_INVALID_OPERATION)
        return 28;
    /* Also exercise a pager capability discarded before any mapping. */
    if (device_map(device, VM_PROT_READ, 0, 4096, &pager, 0) != D_SUCCESS ||
        mach_port_deallocate(task, pager))
        return 29;
    if (device_map(device, VM_PROT_READ, 0, 4096, &pager, 0) != D_SUCCESS ||
        !MACH_PORT_VALID(pager))
        return 30;
    if (vm_map(task, &mapped, 4096, 0, TRUE, pager, 0, FALSE,
            VM_PROT_READ, VM_PROT_READ | VM_PROT_WRITE, VM_INHERIT_NONE) == KERN_SUCCESS ||
        vm_map(task, &mapped, 4096, 0, TRUE, pager, 0, TRUE,
            VM_PROT_READ, VM_PROT_READ, VM_INHERIT_NONE) == KERN_SUCCESS ||
        vm_map(task, &mapped, 4096, 0, TRUE, pager, 0, FALSE,
            VM_PROT_READ, VM_PROT_READ, VM_INHERIT_SHARE) == KERN_SUCCESS)
        return 31;
    if (vm_map(task, &mapped, 4096, 0, TRUE, pager, 0, FALSE,
            VM_PROT_READ, VM_PROT_READ, VM_INHERIT_NONE) != KERN_SUCCESS ||
        vm_protect(task, mapped, 4096, FALSE, VM_PROT_READ | VM_PROT_WRITE) != KERN_PROTECTION_FAILURE ||
        mach_port_deallocate(task, pager))
        return 32;
    volatile const unsigned char *view = (volatile const unsigned char *)mapped;
#ifndef AMD64_RPC_NATIVE
    /* In QEMU the first access must be a real CPL3 page fault. */
    if (view[32] != (unsigned char)input[0])
        return 33;
#endif
    /* Sending a header directly from the mapped page faults it in through
     * copyin even in the native model, which has no host fault handler. */
    mach_port_t channel = mach_reply_port();
    mach_msg_header_t seed = {0}, received = {0};
    const vm_offset_t message_offset = 2048;
    seed.msgh_bits = MACH_MSGH_BITS(MACH_MSG_TYPE_MAKE_SEND, 0);
    seed.msgh_remote_port = channel;
    seed.msgh_id = 7120;
    if (device_write_inband(device, D_WRITE, message_offset,
            (char *)&seed, sizeof(seed), &written) != D_SUCCESS ||
        written != sizeof(seed) ||
        mach_msg((mach_msg_header_t *)(mapped + message_offset), MACH_SEND_MSG,
            sizeof(seed), 0, 0, 0, 0) != MACH_MSG_SUCCESS ||
        mach_msg(&received, MACH_RCV_MSG, 0, sizeof(received), channel, 0, 0) != MACH_MSG_SUCCESS ||
        received.msgh_id != seed.msgh_id || mach_port_destroy(task, channel))
        return 37;
    for (unsigned int i = 0; i < IO_INBAND_MAX; i++)
        if (view[32 + i] != (unsigned char)input[i])
            return 33;
    /* The mapped page must reflect driver writes, not a snapshot. */
    char changed = 0x37;
    if (device_write_inband(device, D_WRITE, 32, &changed, 1, &written) != D_SUCCESS ||
        written != 1 || view[32] != (unsigned char)changed)
        return 34;
    /* The physical alias itself must not enter an OOL page list. */
    if (device_write(device, D_WRITE, 0, (char *)mapped, 4096, &written) !=
        MACH_SEND_INVALID_MEMORY)
        return 38;
    /* Copyin failure destroys the request's send-once right; discard the
     * cached reply port (and its notification) before the next MIG RPC. */
    mig_dealloc_reply_port(mig_get_reply_port());
    input[0] = changed;
    *mapping = mapped;
    return 0;
}

unsigned int device_rpc_check(mach_port_t master)
{
    mach_port_t task = mach_task_self();
    mach_port_t device = MACH_PORT_NULL, again = MACH_PORT_NULL;
    mach_port_type_t type;
    dev_name_t name = "ram0", missing = "ram2";
    io_buf_ptr_inband_t input = {0}, output = {0};
    int status[DEV_GET_SIZE_COUNT];
    mach_msg_type_number_t count;
    int written;

    if (!MACH_PORT_VALID(master))
        return 1;
    if (device_open(mach_host_self(), D_READ, name, &device) != D_INVALID_OPERATION)
        return 2;
    if (device_open(master, D_READ, missing, &device) != D_NO_SUCH_DEVICE)
        return 3;
    if (device_open(master, D_READ | D_WRITE, name, &device) != D_SUCCESS ||
        !MACH_PORT_VALID(device))
        return 4;
    if (device_open(master, D_READ | D_WRITE, name, &again) != D_SUCCESS ||
        again != device)
        return 5;
    if (ool_roundtrip(device))
        return 19;
    dev_name_t overflow = "ram999999999999999999999999";
    mach_port_t rejected = MACH_PORT_NULL;
    if (device_open(master, D_READ, overflow, &rejected) != D_NO_SUCH_DEVICE)
        return 20;
    count = DEV_GET_SIZE_COUNT;
    if (device_get_status(device, DEV_GET_SIZE, status, &count) != D_SUCCESS ||
        count != DEV_GET_SIZE_COUNT || status[0] != 4096 || status[1] != 1)
        return 6;
    count = 1;
    if (device_get_status(device, DEV_GET_SIZE, status, &count) != D_INVALID_SIZE)
        return 7;
    for (unsigned int i = 0; i < sizeof(input); ++i)
        input[i] = (char)(i ^ 0x5a);
    if (device_write_inband(device, D_WRITE, 32, input, sizeof(input), &written) != D_SUCCESS ||
        written != sizeof(input))
        return 8;
    count = sizeof(output);
    if (device_read_inband(device, D_READ, 32, sizeof(output), output, &count) != D_SUCCESS ||
        count != sizeof(output))
        return 9;
    for (unsigned int i = 0; i < sizeof(output); ++i)
        if (input[i] != output[i])
            return 10;
    count = sizeof(output);
    if (device_read_inband(device, D_READ, 4096, 1, output, &count) != D_INVALID_RECNUM)
        return 11;
    count = sizeof(output);
    if (device_read_inband(device, D_READ, 0, -1, output, &count) != D_INVALID_SIZE)
        return 12;
    count = sizeof(output);
    if (device_read_inband(device, D_READ, 0, 0, output, &count) != D_SUCCESS || count != 0)
        return 21;
    if (device_write_inband(device, D_WRITE, 4095, input, 2, &written) != D_INVALID_SIZE)
        return 13;
    vm_address_t mapped;
    unsigned int mapping_step = resident_mapping_check(task, device, input, &mapped);
    if (mapping_step)
        return mapping_step;
    if (device_close(again) != D_SUCCESS || mach_port_deallocate(task, again))
        return 14;
    count = sizeof(output);
    if (device_read_inband(device, D_READ, 32, 1, output, &count) != D_SUCCESS ||
        count != 1 || output[0] != input[0])
        return 15;
    if (device_close(device) != D_SUCCESS || mach_port_type(task, device, &type) ||
        !(type & MACH_PORT_TYPE_DEAD_NAME) || mach_port_deallocate(task, device))
        return 16;
    /* Closing the device port does not revoke an already established map. */
    if (((volatile const unsigned char *)mapped)[32] != (unsigned char)input[0])
        return 35;
    if (vm_deallocate(task, mapped, 4096) != KERN_SUCCESS)
        return 36;
    if (device_open(master, D_READ, name, &device) != D_SUCCESS ||
        device_close(device) != D_SUCCESS || mach_port_deallocate(task, device))
        return 17;
#ifndef AMD64_RPC_NATIVE
    /* A blocked MIG receive resumes through IRETQ, unavailable in the host bridge. */
    dev_name_t queued = "ram1";
    if (device_open(master, D_READ | D_WRITE, queued, &device) != D_SUCCESS)
        return 22;
    if (ool_roundtrip(device))
        return 23;
    if (device_close(device) != D_SUCCESS || mach_port_deallocate(task, device))
        return 24;
#endif
    /* Dropping the last send right must close all outstanding opens. */
    if (device_open(master, D_READ, name, &device) != D_SUCCESS ||
        device_open(master, D_READ, name, &again) != D_SUCCESS ||
        mach_port_deallocate(task, again) || mach_port_deallocate(task, device))
        return 26;
    if (device_open(master, D_READ, name, &device) != D_SUCCESS ||
        device_close(device) != D_SUCCESS || mach_port_type(task, device, &type) ||
        !(type & MACH_PORT_TYPE_DEAD_NAME) || mach_port_deallocate(task, device))
        return 27;
    return 0;
}

/* Optional raw fixture. Normal boot skips this test when no ATA disk exists. */
unsigned int ata_rpc_check(mach_port_t master, boolean_t *present)
{
    dev_name_t name = "ata0";
    mach_port_t task = mach_task_self(), device = MACH_PORT_NULL;
    int status[DEV_GET_SIZE_COUNT], written;
    mach_msg_type_number_t count = DEV_GET_SIZE_COUNT;
    io_buf_ptr_t output = 0;
    io_buf_ptr_inband_t input = {0};
    unsigned int step = 0;
    kern_return_t result = device_open(master, D_READ, name, &device);

    *present = FALSE;
    if (result == D_NO_SUCH_DEVICE)
        return 0;
    if (result != D_SUCCESS)
        return 1;
    *present = TRUE;
    if (device_get_status(device, DEV_GET_SIZE, status, &count) != D_SUCCESS ||
        count != DEV_GET_SIZE_COUNT || status[0] < 512 || status[1] != 512)
        step = 2;
    else if (device_read(device, D_READ, 0, 512, &output, &count) != D_SUCCESS ||
        count != 512)
        step = 3;
    else {
        for (unsigned int i = 0; i < 512; i++) {
            if ((unsigned char)output[i] != (unsigned char)(i ^ 0xa5)) {
                step = 4;
                break;
            }
        }
    }
    if (output != 0 && count == 512)
        vm_deallocate(task, (vm_address_t)output, count);
    if (step == 0 && device_write_inband(device, D_WRITE, 0, input, 1, &written) != D_READ_ONLY)
        step = 5;
    if (device_close(device) != D_SUCCESS || mach_port_deallocate(task, device))
        step = 6;
    return step;
}
