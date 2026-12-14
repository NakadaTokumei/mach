/* Read-only legacy ATA primary master. This bring-up driver intentionally
 * uses bounded polling, not DMA or IRQs. Record numbers are 512-byte LBAs. */
#include <device/ds_routines.h>
#include <kern/lock.h>
#include <limits.h>
#include <machine/cpu.h>
#include <mach/mig_support.h>
#include "ata_device.h"

#define ATA_SECTOR_SIZE 512U
#define ATA_MAX_SECTORS (INT_MAX / ATA_SECTOR_SIZE)

#ifndef AMD64_VM_NATIVE_TEST
#define ATA_DATA       0x1f0
#define ATA_COUNT      0x1f2
#define ATA_LBA_LOW    0x1f3
#define ATA_LBA_MID    0x1f4
#define ATA_LBA_HIGH   0x1f5
#define ATA_DRIVE      0x1f6
#define ATA_STATUS     0x1f7
#define ATA_COMMAND    ATA_STATUS
#define ATA_CONTROL    0x3f6
#define ATA_ST_BUSY    0x80
#define ATA_ST_DRQ     0x08
#define ATA_ST_FAULT   0x20
#define ATA_ST_ERROR   0x01
#define ATA_CTL_NIEN   0x02
#define ATA_IDENTIFY   0xec
#define ATA_READ_PIO   0x20
#define ATA_POLL_LIMIT 100000U
#define ATA_LBA28_MAX  (1U << 28)
#define ATA_ID_CAPS    49
#define ATA_ID_LBA     (1U << 9)
#define ATA_ID_LBA_LOW 60
#define ATA_ID_LBA_HIGH 61

static lock_data_t ata_lock;
static unsigned int ata_sectors;

static uint16_t
ata_inw(void)
{
    uint16_t value;
    __asm__ volatile("inw %1,%0" : "=a"(value) : "Nd"((uint16_t)ATA_DATA));
    return value;
}

/* Four alternate-status reads provide the ATA drive-select delay. */
static void
ata_delay(void)
{
    for (unsigned int i = 0; i < 4; i++)
        (void)amd64_inb(ATA_CONTROL);
}

static int
ata_wait(int require_data)
{
    for (unsigned int i = 0; i < ATA_POLL_LIMIT; i++) {
        uint8_t status = amd64_inb(ATA_STATUS);
        if (status == 0 || status == 0xff)
            return D_NO_SUCH_DEVICE;
        if (status & ATA_ST_BUSY)
            continue;
        if (status & (ATA_ST_ERROR | ATA_ST_FAULT))
            return D_IO_ERROR;
        if (!!(status & ATA_ST_DRQ) == !!require_data)
            return D_SUCCESS;
    }
    return D_IO_ERROR;
}

/* Caller holds ata_lock. No writes to media are issued by this driver. */
static int
ata_identify(void)
{
    uint16_t id[256];
    amd64_outb(ATA_CONTROL, ATA_CTL_NIEN);
    amd64_outb(ATA_DRIVE, 0xa0);
    ata_delay();
    uint8_t status = amd64_inb(ATA_STATUS);
    if (status == 0 || status == 0xff)
        return D_NO_SUCH_DEVICE;
    /* Wait for BSY to clear before modifying the task file. */
    int result = ata_wait(0);
    if (result != D_SUCCESS)
        return result;
    amd64_outb(ATA_COUNT, 0);
    amd64_outb(ATA_LBA_LOW, 0);
    amd64_outb(ATA_LBA_MID, 0);
    amd64_outb(ATA_LBA_HIGH, 0);
    amd64_outb(ATA_COMMAND, ATA_IDENTIFY);
    ata_delay();
    result = ata_wait(1);
    if (result != D_SUCCESS) {
        if (amd64_inb(ATA_LBA_MID) || amd64_inb(ATA_LBA_HIGH))
            return D_NO_SUCH_DEVICE; /* ATAPI is not supported. */
        return result;
    }
    for (unsigned int i = 0; i < 256; i++)
        id[i] = ata_inw();
    result = ata_wait(0);
    if (result != D_SUCCESS)
        return result;
    if (!(id[ATA_ID_CAPS] & ATA_ID_LBA))
        return D_NO_SUCH_DEVICE;
    unsigned int sectors = (unsigned int)id[ATA_ID_LBA_LOW] |
        ((unsigned int)id[ATA_ID_LBA_HIGH] << 16);
    if (!sectors || sectors > ATA_LBA28_MAX)
        return D_NO_SUCH_DEVICE;
    /* DEV_GET_SIZE uses signed int bytes in the original ABI. */
    ata_sectors = sectors > ATA_MAX_SECTORS ? ATA_MAX_SECTORS : sectors;
    return D_SUCCESS;
}

static int
ata_read_sector(unsigned int lba, unsigned char *buffer)
{
    int result = ata_wait(0);
    if (result != D_SUCCESS)
        return result;
    amd64_outb(ATA_DRIVE, 0xe0 | (uint8_t)(lba >> 24));
    ata_delay();
    amd64_outb(ATA_COUNT, 1);
    amd64_outb(ATA_LBA_LOW, (uint8_t)lba);
    amd64_outb(ATA_LBA_MID, (uint8_t)(lba >> 8));
    amd64_outb(ATA_LBA_HIGH, (uint8_t)(lba >> 16));
    amd64_outb(ATA_COMMAND, ATA_READ_PIO);
    ata_delay();
    result = ata_wait(1);
    if (result != D_SUCCESS)
        return result;
    for (unsigned int i = 0; i < ATA_SECTOR_SIZE; i += 2) {
        uint16_t value = ata_inw();
        buffer[i] = (uint8_t)value;
        buffer[i + 1] = (uint8_t)(value >> 8);
    }
    return ata_wait(0);
}
#endif /* !AMD64_VM_NATIVE_TEST */

void
ata_device_init(void)
{
#ifndef AMD64_VM_NATIVE_TEST
    lock_init(&ata_lock, TRUE);
#endif
}

int
ata_open(int unit, int mode, io_req_t request)
{
    (void)request;
    if (unit != 0)
        return D_NO_SUCH_DEVICE;
    if (mode & D_WRITE)
        return D_READ_ONLY;
    if (mode != D_READ)
        return D_INVALID_OPERATION;
#ifdef AMD64_VM_NATIVE_TEST
    return D_NO_SUCH_DEVICE;
#else
    lock_write(&ata_lock);
    int result = ata_sectors ? D_SUCCESS : ata_identify();
    lock_done(&ata_lock);
    return result;
#endif
}

int
ata_close(int unit)
{
    (void)unit;
    /* No media state or pending commands are retained on close. */
    return D_SUCCESS;
}

int
ata_read(int unit, io_req_t request)
{
    (void)unit;
#ifdef AMD64_VM_NATIVE_TEST
    (void)request;
    return D_NO_SUCH_DEVICE;
#else
    if (request->io_op & IO_INBAND || request->io_count <= 0 ||
        request->io_count % ATA_SECTOR_SIZE)
        return D_INVALID_SIZE;
    unsigned int count = request->io_count / ATA_SECTOR_SIZE;
    if (request->io_recnum >= ata_sectors || count > ata_sectors - request->io_recnum)
        return D_INVALID_RECNUM;
    int result = device_read_alloc(request, request->io_count);
    if (result != D_SUCCESS)
        return result;
    /* Allocate before taking the hardware lock: VM may block. */
    lock_write(&ata_lock);
    for (unsigned int i = 0; i < count; i++) {
        result = ata_read_sector(request->io_recnum + i,
            (unsigned char *)request->io_data + i * ATA_SECTOR_SIZE);
        if (result != D_SUCCESS)
            break;
    }
    lock_done(&ata_lock);
    return result;
#endif
}

int
ata_write(int unit, io_req_t request)
{
    (void)unit;
    (void)request;
    return D_READ_ONLY;
}

int
ata_get_status(int unit, dev_flavor_t flavor, dev_status_t status,
    mach_msg_type_number_t *count)
{
    (void)unit;
#ifdef AMD64_VM_NATIVE_TEST
    (void)flavor;
    (void)status;
    (void)count;
    return D_NO_SUCH_DEVICE;
#else
    if (flavor != DEV_GET_SIZE)
        return D_INVALID_OPERATION;
    if (*count < DEV_GET_SIZE_COUNT)
        return D_INVALID_SIZE;
    status[DEV_GET_SIZE_DEVICE_SIZE] = ata_sectors * ATA_SECTOR_SIZE;
    status[DEV_GET_SIZE_RECORD_SIZE] = ATA_SECTOR_SIZE;
    *count = DEV_GET_SIZE_COUNT;
    return D_SUCCESS;
#endif
}

int
ata_dev_info(int unit, int flavor, int *value)
{
    (void)unit;
    if (flavor != D_INFO_BLOCK_SIZE)
        return D_INVALID_OPERATION;
    *value = ATA_SECTOR_SIZE;
    return D_SUCCESS;
}
