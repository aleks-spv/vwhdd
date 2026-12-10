#ifndef LIBDEVCHECK_ERASE_H
#define LIBDEVCHECK_ERASE_H

#include "objects_def.h"
#include "device.h"

// Whole-device erase done by the drive firmware, per bus:
// ATA SECURITY ERASE UNIT (hdparm), NVMe Format / Sanitize (nvme-cli),
// SCSI SANITIZE (sg3_utils).
typedef struct dc_erase_method {
    const char *id;
    const char *name;
    const char *help;
} DC_EraseMethod;

// Methods for the device's bus (possibly unsupported by the drive: see blocker).
// Returns the count; *methods points to a static array.
int dc_dev_erase_methods(DC_Dev *dev, const DC_EraseMethod **methods);
// Why the method can't run now, or NULL. Queries the drive (may take ~1 s).
const char *dc_dev_erase_blocker(DC_Dev *dev, const DC_EraseMethod *m);
// Estimated duration in minutes, 0 = unknown.
int dc_dev_erase_minutes(DC_Dev *dev, const DC_EraseMethod *m);
// Runs the erase and waits for it to finish (minutes to hours). Returns 0 on
// success; *out (if not NULL) gets malloc()ed tool output to free().
int dc_dev_erase(DC_Dev *dev, const DC_EraseMethod *m, char **out);

#endif // LIBDEVCHECK_ERASE_H
