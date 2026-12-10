#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "passport.h"
#include "utils.h"

static unsigned w(const DC_Dev *dev, int n) {
    return dev->identify[2 * n] | (dev->identify[2 * n + 1] << 8);
}

static const char *feat(int supported, int enabled) {
    if (!supported)
        return "not supported";
    if (enabled < 0)
        return "supported";
    return enabled ? "supported, enabled" : "supported, disabled";
}

static void ata_string(const DC_Dev *dev, int word, int nwords, char *dst) {
    dc_ata_ascii_to_c_string((uint8_t *)dev->identify + 2 * word, nwords, dst);
}

static void ata_passport(FILE *f, DC_Dev *dev) {
    char s[48];
    fprintf(f, "#Identity\n");
    ata_string(dev, 27, 20, s);
    fprintf(f, "Model\t%s\n", s);
    ata_string(dev, 10, 10, s);
    fprintf(f, "Serial\t%s\n", s);
    ata_string(dev, 23, 4, s);
    fprintf(f, "Firmware\t%s\n", s);
    if (w(dev, 84) & (1 << 8) && (w(dev, 84) & 0xc000) == 0x4000)
        fprintf(f, "WWN\t%04x %04x %04x %04x\n", w(dev, 108), w(dev, 109), w(dev, 110), w(dev, 111));

    static const char *const versions[] = { "ATA/ATAPI-5", "ATA/ATAPI-6", "ATA/ATAPI-7",
        "ATA8-ACS", "ACS-2", "ACS-3", "ACS-4", "ACS-5" };
    unsigned major = w(dev, 80);
    const char *ver = "?";
    if (major && major != 0xffff)
        for (int b = 5; b <= 12; b++)
            if (major & (1u << b))
                ver = versions[b - 5];
    fprintf(f, "ATA standard\t%s\n", ver);

    fprintf(f, "#Geometry\n");
    int lba48 = (w(dev, 83) & (1 << 10)) != 0;
    uint64_t max28 = w(dev, 60) | ((uint64_t)w(dev, 61) << 16);
    uint64_t max48 = w(dev, 100) | ((uint64_t)w(dev, 101) << 16) |
        ((uint64_t)w(dev, 102) << 32) | ((uint64_t)w(dev, 103) << 48);
    uint64_t lbas = lba48 && max48 ? max48 : max28;
    char num[32];
    fprintf(f, "User LBAs\t%s%s\n", commaprint(lbas, num, sizeof(num)), lba48 ? " (LBA48)" : " (LBA28)");
    if (dev->native_capacity && dev->native_capacity != dev->capacity)
        fprintf(f, "Native LBAs\t%s (HPA active)\n",
                commaprint(dev->native_capacity / 512, num, sizeof(num)));

    unsigned w106 = w(dev, 106);
    unsigned logical = 512, physical = 512;
    if ((w106 & 0xc000) == 0x4000) {
        if (w106 & (1 << 12))
            logical = 2 * (w(dev, 117) | (w(dev, 118) << 16));
        if (w106 & (1 << 13))
            physical = logical << (w106 & 0xf);
    }
    fprintf(f, "Sector size\t%u logical / %u physical\n", logical, physical);

    unsigned rpm = w(dev, 217);
    if (rpm == 1)
        fprintf(f, "Rotation\tSSD (non-rotating)\n");
    else if (rpm >= 0x401 && rpm < 0xffff)
        fprintf(f, "Rotation\t%u rpm\n", rpm);
    static const char *const forms[] = { NULL, "5.25\"", "3.5\"", "2.5\"", "1.8\"", "< 1.8\"", "mSATA", "M.2" };
    unsigned form = w(dev, 168) & 0xf;
    if (form && form < sizeof(forms) / sizeof(forms[0]))
        fprintf(f, "Form factor\t%s\n", forms[form]);

    unsigned w76 = w(dev, 76);
    if (w76 && w76 != 0xffff) {
        fprintf(f, "#Interface\n");
        const char *gen = (w76 & 8) ? "SATA 6.0 Gb/s" : (w76 & 4) ? "SATA 3.0 Gb/s" : (w76 & 2) ? "SATA 1.5 Gb/s" : "?";
        static const char *const cur[] = { "?", "1.5 Gb/s", "3.0 Gb/s", "6.0 Gb/s" };
        unsigned c = (w(dev, 77) >> 1) & 7;
        fprintf(f, "Max speed\t%s\n", gen);
        if (c && c < 4)
            fprintf(f, "Current speed\t%s\n", cur[c]);
        fprintf(f, "NCQ\t%s\n", (w76 & (1 << 8)) ? "supported, depth 32" : "not supported");
    }

    unsigned w82 = w(dev, 82), w83 = w(dev, 83), w85 = w(dev, 85), w86 = w(dev, 86);
    fprintf(f, "#Features\n");
    fprintf(f, "SMART\t%s\n", feat(w82 & 1, w85 & 1));
    fprintf(f, "Write cache\t%s\n", feat(w82 & (1 << 5), (w85 >> 5) & 1));
    fprintf(f, "Read look-ahead\t%s\n", feat(w82 & (1 << 6), (w85 >> 6) & 1));
    fprintf(f, "HPA\t%s\n", feat(w82 & (1 << 10), (w85 >> 10) & 1));
    fprintf(f, "DCO\t%s\n", feat(w83 & (1 << 11), -1));
    fprintf(f, "TRIM\t%s\n", feat(w(dev, 169) & 1, -1));
    if (w83 & (1 << 9))
        fprintf(f, "AAM\t%s, level %u (vendor %u)\n", feat(1, (w86 >> 9) & 1),
                w(dev, 94) & 0xff, w(dev, 94) >> 8);
    else
        fprintf(f, "AAM\tnot supported\n");
    if (w83 & (1 << 3))
        fprintf(f, "APM\t%s, level %u\n", feat(1, (w86 >> 3) & 1), w(dev, 91) & 0xff);
    else
        fprintf(f, "APM\tnot supported\n");

    unsigned sec = w(dev, 128);
    fprintf(f, "#Security\n");
    if (!(sec & 1)) {
        fprintf(f, "Security\tnot supported\n");
        return;
    }
    fprintf(f, "Security\t%s\n", (sec & 2) ? "enabled (password set)" : "supported, disabled");
    fprintf(f, "State\t%s%s%s\n", (sec & 4) ? "LOCKED" : "unlocked",
            (sec & 8) ? ", FROZEN" : ", not frozen", (sec & 16) ? ", count expired" : "");
    unsigned t89 = w(dev, 89), t90 = w(dev, 90);
    // ACS-3: bit 15 selects extended format (bits 14:0), else bits 7:0; units of 2 minutes
    unsigned m89 = 2 * ((t89 & 0x8000) ? (t89 & 0x7fff) : (t89 & 0xff));
    unsigned m90 = 2 * ((t90 & 0x8000) ? (t90 & 0x7fff) : (t90 & 0xff));
    if (m89)
        fprintf(f, "Erase time\t%u min\n", m89);
    fprintf(f, "Enhanced erase\t%s", (sec & 32) ? "supported" : "not supported");
    if ((sec & 32) && m90)
        fprintf(f, ", %u min", m90);
    fprintf(f, "\n");
}

static void smartctl_passport(FILE *f, DC_Dev *dev) {
    char *text = dc_dev_smartctl_text(dev->dev_path, "-i");
    fprintf(f, "#Identity (smartctl -i)\n");
    int in_info = 0, items = 0;
    for (char *line = text ? strtok(text, "\n") : NULL; line; line = strtok(NULL, "\n")) {
        if (strstr(line, "START OF INFORMATION SECTION")) {
            in_info = 1;
            continue;
        }
        if (in_info && !strncmp(line, "===", 3))
            break;
        char *colon = strchr(line, ':');
        if (!in_info || !colon || colon == line)
            continue;
        *colon = '\0';
        char *v = colon + 1;
        while (*v == ' ')
            v++;
        fprintf(f, "%s\t%s\n", line, v);
        items++;
    }
    if (!items) {
        fprintf(f, "Model\t%s\n", dev->model_str ? dev->model_str : "?");
        fprintf(f, "Note\tno IDENTIFY data (smartctl unavailable or unsupported device)\n");
    }
    free(text);
}

char *dc_dev_passport(DC_Dev *dev) {
    char *buf = NULL;
    size_t size = 0;
    FILE *f = open_memstream(&buf, &size);
    if (!f)
        return strdup("");
    fprintf(f, "#Device\n");
    fprintf(f, "Path\t%s\n", dev->dev_path);
    char num[32];
    fprintf(f, "Capacity\t%s bytes (%.1f GB)\n", commaprint(dev->capacity, num, sizeof(num)),
            dev->capacity / 1e9);
    fprintf(f, "Bus\t%s\n", dev->transport);
    if (dev->sector_size)
        fprintf(f, "Block size\t%d logical / %d physical bytes\n", dev->sector_size, dev->phys_sector_size);
    fprintf(f, "Type\t%s\n", dev->rotational == 1 ? "HDD" : dev->rotational == 0 ? "SSD / flash" : "?");
    if (dev->ata_capable)
        ata_passport(f, dev);
    else
        smartctl_passport(f, dev);
    fclose(f);
    return buf;
}
