#ifndef MACH_AMD64_ATA_DEVICE_H
#define MACH_AMD64_ATA_DEVICE_H

#include <device/io_req.h>

void ata_device_init(void);
int ata_open(int unit, int mode, io_req_t request);
int ata_close(int unit);
int ata_read(int unit, io_req_t request);
int ata_write(int unit, io_req_t request);
int ata_get_status(int unit, dev_flavor_t flavor, dev_status_t status,
    mach_msg_type_number_t *count);
int ata_dev_info(int unit, int flavor, int *value);

#endif
