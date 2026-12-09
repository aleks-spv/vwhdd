#ifndef LIBDEVCHECK_PASSPORT_H
#define LIBDEVCHECK_PASSPORT_H

#include "objects_def.h"
#include "device.h"

/**
 * Drive passport (Victoria-style IDENTIFY summary).
 * Returns malloc()ed text, one item per line:
 *   "#Section"        - section header
 *   "Key\tValue"      - item
 * ATA drives are decoded from dev->identify, others from `smartctl -i`.
 * Caller frees. Never returns NULL.
 */
char *dc_dev_passport(DC_Dev *dev);

#endif // LIBDEVCHECK_PASSPORT_H
