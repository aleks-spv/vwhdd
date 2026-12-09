#ifndef LIBDEVCHECK_ATA_SETTINGS_H
#define LIBDEVCHECK_ATA_SETTINGS_H

#include "objects_def.h"
#include "device.h"

// Drive settings changed through hdparm(8) (ATA SET FEATURES / SECURITY).
// All functions return 0 on success; *out (if not NULL) gets malloc()ed
// human-readable output that must be free()d, even on failure.

enum DC_AtaSetting {
    DC_AtaSetting_eApm,         // 1..254, 255 = disable (hdparm -B)
    DC_AtaSetting_eAam,         // 128 quiet .. 254 fast (hdparm -M)
    DC_AtaSetting_eWriteCache,  // 0/1 (hdparm -W)
    DC_AtaSetting_eLookAhead,   // 0/1 (hdparm -A)
};

int dc_dev_ata_setting(DC_Dev *dev, enum DC_AtaSetting what, int value, char **out);

// Reason Secure Erase can't run now, or NULL if it can (re-reads IDENTIFY).
const char *dc_dev_secure_erase_blocker(DC_Dev *dev);
// Estimated duration in minutes from IDENTIFY (0 = unknown).
int dc_dev_secure_erase_minutes(DC_Dev *dev, int enhanced);
// Sets a temporary user password, issues SECURITY ERASE UNIT (blocks until
// the drive finishes, may take hours) and removes the password on failure.
int dc_dev_secure_erase(DC_Dev *dev, int enhanced, char **out);

#endif // LIBDEVCHECK_ATA_SETTINGS_H
