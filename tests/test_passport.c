// Tests call code inside assert(): keep it in Release (-DNDEBUG) builds, e.g. dh_auto_test.
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "passport.h"

static void setw(DC_Dev *d, int n, unsigned v) {
    d->identify[2 * n] = v & 0xff;
    d->identify[2 * n + 1] = v >> 8;
}

static void sets(DC_Dev *d, int word, const char *s, int nwords) {
    // ATA strings: two chars per word, first char in high byte
    for (int i = 0; i < nwords * 2; i++) {
        char c = i < (int)strlen(s) ? s[i] : ' ';
        d->identify[2 * word + (i ^ 1)] = c;
    }
}

#define HAS(txt, s) do { if (!strstr(txt, s)) { fprintf(stderr, "missing: %s\n%s", s, txt); return 1; } } while (0)

int main(void) {
    DC_Dev d;
    memset(&d, 0, sizeof(d));
    d.dev_path = "/dev/sdz";
    d.capacity = 1000204886016ULL;
    d.native_capacity = d.capacity;
    d.ata_capable = 1;
    d.rotational = 1;
    strcpy(d.transport, "sata");
    sets(&d, 27, "WDC WD10EZEX", 20);
    sets(&d, 10, "WD-123", 10);
    sets(&d, 23, "01.01A01", 4);
    setw(&d, 80, 1 << 10);                       // ACS-3
    setw(&d, 83, (1 << 10) | (1 << 3) | 0x4000); // LBA48, APM
    setw(&d, 86, 1 << 3);                        // APM enabled
    setw(&d, 91, 128);
    setw(&d, 100, 0x6db0); setw(&d, 101, 0x7470);  // 1953525168
    setw(&d, 106, 0x4000 | (1 << 13) | 3);     // 4K physical
    setw(&d, 217, 7200);
    setw(&d, 76, 0xe | (1 << 8));
    setw(&d, 77, 3 << 1);
    setw(&d, 82, 1 | (1 << 5));
    setw(&d, 85, 1);
    setw(&d, 128, 1 | 8 | 32);
    setw(&d, 89, 100);

    char *t = dc_dev_passport(&d);
    HAS(t, "Model\tWDC WD10EZEX\n");
    HAS(t, "Serial\tWD-123\n");
    HAS(t, "Firmware\t01.01A01\n");
    HAS(t, "ATA standard\tACS-3\n");
    HAS(t, "User LBAs\t1,953,525,168 (LBA48)\n");
    HAS(t, "Sector size\t512 logical / 4096 physical\n");
    HAS(t, "Rotation\t7200 rpm\n");
    HAS(t, "Current speed\t6.0 Gb/s\n");
    HAS(t, "SMART\tsupported, enabled\n");
    HAS(t, "Write cache\tsupported, disabled\n");
    HAS(t, "APM\tsupported, enabled, level 128\n");
    HAS(t, "AAM\tnot supported\n");
    HAS(t, "unlocked, FROZEN");
    HAS(t, "Erase time\t200 min\n");
    free(t);
    puts("passport ok");
    return 0;
}
