#ifndef DEVICE_H
#define DEVICE_H

#include <inttypes.h>

struct dc_dev {
    char *dev_fs_name;
    char *dev_path;
    uint8_t identify[512];
    char *model_str;
    char *serial_no;
    int ata_capable;
    uint64_t capacity;
    uint64_t native_capacity;
    int mounted;
    int rotational;  // 1 HDD, 0 SSD/flash, -1 unknown
    char transport[8];  // "sata", "sas", "nvme", "usb", "mmc", "?"
    int sector_size;       // logical block size in bytes (512, 4096); LBAs in libdevcheck stay 512-byte units
    int phys_sector_size;  // physical block size in bytes
    struct dc_dev *next;
};

#endif // DEVICE_H
