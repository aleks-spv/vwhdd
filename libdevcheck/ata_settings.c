#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include "ata_settings.h"
#include "log.h"
#include "utils.h"

#define ERASE_PASSWORD "vwhdd"

static unsigned word(const uint8_t *id, int w) {
    return id[2 * w] | id[2 * w + 1] << 8;
}

// Appends "$ hdparm ..." and its output to log; returns hdparm's exit code (127: not installed).
static int hdparm(FILE *log, const char *args, const char *dev_path) {
    char cmd[512], buf[1024];
    size_t r;
    snprintf(cmd, sizeof(cmd), "hdparm --yes-i-know-what-i-am-doing %s '%s' 2>&1", args, dev_path);
    fprintf(log, "$ hdparm %s %s\n", args, dev_path);
    FILE *p = popen(cmd, "r");
    if (!p) {
        fprintf(log, "failed to run hdparm\n");
        return -1;
    }
    while ((r = fread(buf, 1, sizeof(buf), p)) > 0)
        fwrite(buf, 1, r, log);
    int st = pclose(p);
    int code = st == -1 ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : -1;
    if (code == 127)
        fprintf(log, "hdparm not found: install the hdparm package\n");
    return code;
}

static FILE *log_open(char **out, char **buf, size_t *size) {
    *buf = NULL;
    if (out)
        *out = NULL;
    return open_memstream(buf, size);
}

static void log_close(FILE *log, char **out, char **buf) {
    fclose(log);
    if (out)
        *out = *buf;
    else
        free(*buf);
}

int dc_dev_ata_setting(DC_Dev *dev, enum DC_AtaSetting what, int value, char **out) {
    static const struct { char flag; int min, max; const char *name; } s[] = {
        [DC_AtaSetting_eApm] = { 'B', 1, 255, "APM" },
        [DC_AtaSetting_eAam] = { 'M', 128, 254, "AAM" },
        [DC_AtaSetting_eWriteCache] = { 'W', 0, 1, "Write cache" },
        [DC_AtaSetting_eLookAhead] = { 'A', 0, 1, "Read look-ahead" },
    };
    char *buf, args[16];
    size_t size;
    FILE *log = log_open(out, &buf, &size);
    if (!log)
        return -1;
    int ret = -1;
    if ((unsigned)what >= sizeof(s) / sizeof(s[0]) || value < s[what].min || value > s[what].max) {
        fprintf(log, "invalid value %d\n", value);
    } else {
        snprintf(args, sizeof(args), "-%c%d", s[what].flag, value);
        ret = hdparm(log, args, dev->dev_path) ? -1 : 0;
        dc_log(ret ? DC_LOG_ERROR : DC_LOG_INFO, "%s %s = %d: %s\n", dev->dev_fs_name,
                s[what].name, value, ret ? "failed" : "ok");
    }
    log_close(log, out, &buf);
    return ret;
}

const char *dc_dev_secure_erase_blocker(DC_Dev *dev) {
    if (!dev->ata_capable)
        return "Not an ATA device (use the drive's own sanitize/format tools for NVMe/SAS).";
    if (dev->mounted)
        return "The device is mounted. Unmount all its partitions first.";
    if (dc_dev_ata_identify(dev->dev_path, dev->identify))
        return "IDENTIFY DEVICE failed (need root?).";
    unsigned sec = word(dev->identify, 128);
    if (!(sec & 1))
        return "The drive does not support the ATA Security feature set.";
    if (sec & 4)
        return "The drive is LOCKED with an unknown password.";
    if (sec & 2)
        return "A security password is already set on the drive. Disable it first.";
    if (sec & 8)
        return "Security is FROZEN by BIOS. Suspend and resume the PC (or hot-replug the drive) and retry.";
    return NULL;
}

int dc_dev_secure_erase_minutes(DC_Dev *dev, int enhanced) {
    unsigned w = word(dev->identify, enhanced ? 90 : 89);
    unsigned v = w & 0x8000 ? w & 0x7fff : w & 0xff;  // ACS-3 extended format
    return v ? (int)v * 2 : 0;
}

int dc_dev_secure_erase(DC_Dev *dev, int enhanced, char **out) {
    char *buf;
    size_t size;
    FILE *log = log_open(out, &buf, &size);
    if (!log)
        return -1;
    int ret = -1;
    const char *blocker = dc_dev_secure_erase_blocker(dev);
    if (blocker) {
        fprintf(log, "%s\n", blocker);
    } else if (enhanced && !(word(dev->identify, 128) & 0x20)) {
        fprintf(log, "Enhanced erase is not supported by the drive.\n");
    } else if (hdparm(log, "--user-master u --security-set-pass " ERASE_PASSWORD, dev->dev_path)) {
        fprintf(log, "Setting the temporary password failed; nothing was erased.\n");
    } else {
        dc_log(DC_LOG_WARNING, "%s: SECURITY ERASE UNIT started\n", dev->dev_fs_name);
        ret = hdparm(log, enhanced ? "--user-master u --security-erase-enhanced " ERASE_PASSWORD
                : "--user-master u --security-erase " ERASE_PASSWORD, dev->dev_path) ? -1 : 0;
        if (ret) {
            // A successful erase clears the password itself; a failed one must not leave the drive locked.
            if (hdparm(log, "--user-master u --security-disable " ERASE_PASSWORD, dev->dev_path))
                fprintf(log, "WARNING: password \"" ERASE_PASSWORD "\" may still be set on the drive.\n");
        }
        dc_log(ret ? DC_LOG_ERROR : DC_LOG_INFO, "%s: secure erase %s\n", dev->dev_fs_name,
                ret ? "FAILED" : "completed");
    }
    log_close(log, out, &buf);
    return ret;
}
