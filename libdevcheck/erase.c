#include <libgen.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "erase.h"
#include "ata_settings.h"
#include "log.h"

static const DC_EraseMethod ata_methods[] = {
    { "ata", "ATA Secure Erase",
      "SECURITY ERASE UNIT: the drive overwrites all user data itself (usually including reallocated sectors)." },
    { "ata-enhanced", "ATA Enhanced Secure Erase",
      "Vendor-specific enhanced mode: usually also erases spare areas; on SSDs often a crypto erase." },
};

static const DC_EraseMethod nvme_methods[] = {
    { "nvme-format", "NVMe Format: user data erase",
      "Format NVM with Secure Erase Settings = 1 on this namespace, keeping its LBA format. Usually seconds." },
    { "nvme-format-crypto", "NVMe Format: cryptographic erase",
      "Format NVM with SES = 2: the drive discards its encryption key. Seconds." },
    { "nvme-sanitize-block", "NVMe Sanitize: block erase",
      "Erases ALL namespaces of the controller, including caches and spare blocks. Survives power loss." },
    { "nvme-sanitize-crypto", "NVMe Sanitize: crypto erase",
      "Sanitize by changing the media encryption key. ALL namespaces of the controller. Fast." },
    { "nvme-sanitize-overwrite", "NVMe Sanitize: overwrite",
      "Sanitize by overwriting the media with zeros. ALL namespaces. Slow and wears flash." },
};

static const DC_EraseMethod scsi_methods[] = {
    { "scsi-sanitize-block", "SCSI Sanitize: block erase",
      "SANITIZE (BLOCK ERASE), mostly SSDs. Resumes after power loss until complete." },
    { "scsi-sanitize-crypto", "SCSI Sanitize: crypto erase",
      "SANITIZE (CRYPTOGRAPHIC ERASE) on self-encrypting drives. Fast." },
    { "scsi-sanitize-overwrite", "SCSI Sanitize: overwrite",
      "SANITIZE (OVERWRITE) with zeros, one pass. HDDs: hours (about as long as a full write)." },
};

#define N(a) ((int)(sizeof(a) / sizeof((a)[0])))

int dc_dev_erase_methods(DC_Dev *dev, const DC_EraseMethod **methods) {
    if (dev->ata_capable) {
        *methods = ata_methods;
        return N(ata_methods);
    }
    if (!strcmp(dev->transport, "nvme")) {
        *methods = nvme_methods;
        return N(nvme_methods);
    }
    if (!strcmp(dev->transport, "sas")) {
        *methods = scsi_methods;
        return N(scsi_methods);
    }
    *methods = NULL;
    return 0;
}

static int is(const DC_EraseMethod *m, const char *prefix) {
    return !strncmp(m->id, prefix, strlen(prefix));
}

// Runs a shell command line, appending "$ cmd" and its output to log. Returns the exit code.
static int run(FILE *log, const char *cmd) {
    char full[1024], buf[1024];
    size_t r;
    fprintf(log, "$ %s\n", cmd);
    fflush(log);
    snprintf(full, sizeof(full), "%s </dev/null 2>&1", cmd);
    FILE *p = popen(full, "r");
    if (!p)
        return -1;
    while ((r = fread(buf, 1, sizeof(buf), p)) > 0)
        fwrite(buf, 1, r, log);
    int st = pclose(p);
    return st == -1 || !WIFEXITED(st) ? -1 : WEXITSTATUS(st);
}

// Raw binary output of a command ("nvme ... -b"); returns bytes read, -1 on failure.
static int run_bin(const char *cmd, unsigned char *buf, int size) {
    char full[512];
    snprintf(full, sizeof(full), "%s 2>/dev/null </dev/null", cmd);
    FILE *p = popen(full, "r");
    if (!p)
        return -1;
    int n = (int)fread(buf, 1, size, p);
    int st = pclose(p);
    return st == -1 || !WIFEXITED(st) || WEXITSTATUS(st) ? -1 : n;
}

static int have_tool(const char *name) {
    char cmd[128];
    snprintf(cmd, sizeof(cmd), "command -v %s >/dev/null 2>&1", name);
    int st = system(cmd);
    return st != -1 && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

// The controller char device of a namespace. Its name is NOT derivable from
// "nvmeXnY" (the number may be the subsystem's): ask sysfs.
static int nvme_ctrl_path(DC_Dev *dev, char *out, size_t size) {
    char path[PATH_MAX], real[PATH_MAX];
    snprintf(path, sizeof(path), "/sys/block/%s/device", dev->dev_fs_name);
    if (!realpath(path, real))
        return -1;
    const char *base = basename(real);
    unsigned idx;
    char tail;
    if (sscanf(base, "nvme%u%c", &idx, &tail) != 1)
        return -1;  // e.g. a multipath subsystem node: refuse rather than guess
    snprintf(out, size, "/dev/nvme%u", idx);
    return 0;
}

// Identify Controller: FNA (byte 524), SANICAP (bytes 328..331).
static int nvme_id_ctrl(const char *ctrl, unsigned *fna, unsigned *sanicap) {
    unsigned char id[4096];
    char cmd[256];
    snprintf(cmd, sizeof(cmd), "nvme id-ctrl '%s' -b", ctrl);
    if (run_bin(cmd, id, sizeof(id)) != (int)sizeof(id))
        return -1;
    *fna = id[524];
    *sanicap = id[328] | id[329] << 8 | id[330] << 16 | (unsigned)id[331] << 24;
    return 0;
}

static const char *nvme_blocker(DC_Dev *dev, const DC_EraseMethod *m) {
    char ctrl[64];
    unsigned fna, sanicap;
    if (!have_tool("nvme"))
        return "nvme-cli is not installed (package nvme-cli).";
    if (nvme_ctrl_path(dev, ctrl, sizeof(ctrl)))
        return "Can't find the NVMe controller device for this namespace.";
    if (nvme_id_ctrl(ctrl, &fna, &sanicap))
        return "Identify Controller failed (need root?).";
    if (!strcmp(m->id, "nvme-format-crypto") && !(fna & 4))
        return "The controller does not support cryptographic erase in Format NVM.";
    if (!strcmp(m->id, "nvme-sanitize-crypto") && !(sanicap & 1))
        return "The controller does not support Sanitize crypto erase.";
    if (!strcmp(m->id, "nvme-sanitize-block") && !(sanicap & 2))
        return "The controller does not support Sanitize block erase.";
    if (!strcmp(m->id, "nvme-sanitize-overwrite") && !(sanicap & 4))
        return "The controller does not support Sanitize overwrite.";
    return NULL;
}

const char *dc_dev_erase_blocker(DC_Dev *dev, const DC_EraseMethod *m) {
    if (dev->mounted)
        return "The device is mounted. Unmount all its partitions first.";
    if (is(m, "ata")) {
        const char *b = dc_dev_secure_erase_blocker(dev);
        if (!b && !strcmp(m->id, "ata-enhanced") && !(dev->identify[256] & 0x20))  // word 128 bit 5
            b = "Enhanced erase is not supported by the drive.";
        return b;
    }
    if (is(m, "nvme"))
        return nvme_blocker(dev, m);
    if (is(m, "scsi") && !have_tool("sg_sanitize"))
        return "sg3-utils is not installed (package sg3-utils / sg3_utils).";
    return NULL;
}

int dc_dev_erase_minutes(DC_Dev *dev, const DC_EraseMethod *m) {
    if (is(m, "ata"))
        return dc_dev_secure_erase_minutes(dev, !strcmp(m->id, "ata-enhanced"));
    return 0;
}

// Sanitize runs in the background on the controller: poll the Sanitize Status log.
static int nvme_sanitize_wait(FILE *log, const char *ctrl) {
    char cmd[256];
    unsigned char sl[512];
    int fails = 0, last = -1;
    snprintf(cmd, sizeof(cmd), "nvme sanitize-log '%s' -b", ctrl);
    for (;;) {
        sleep(2);
        if (run_bin(cmd, sl, sizeof(sl)) < 4) {
            if (++fails >= 5) {
                fprintf(log, "Lost track of the sanitize status; check it with: nvme sanitize-log %s\n", ctrl);
                return -1;
            }
            continue;
        }
        fails = 0;
        unsigned sprog = sl[0] | sl[1] << 8, st = sl[2] & 7;
        if (st != 2) {  // 2 = in progress
            fprintf(log, "Sanitize status: %s\n", st == 1 || st == 4 ? "completed" : st == 3 ? "FAILED" : "?");
            return st == 1 || st == 4 ? 0 : -1;
        }
        int pct = (int)(sprog * 100 / 65536);
        if (pct / 10 != last / 10)
            fprintf(log, "progress %d%%\n", pct);
        last = pct;
    }
}

static int nvme_erase(FILE *log, DC_Dev *dev, const DC_EraseMethod *m) {
    char ctrl[64], cmd[512];
    if (!strncmp(m->id, "nvme-format", 11)) {
        // nvme format defaults to LBA format 0, which may silently change the sector size: keep the current one.
        unsigned char ns[4096];
        snprintf(cmd, sizeof(cmd), "nvme id-ns '%s' -b", dev->dev_path);
        if (run_bin(cmd, ns, sizeof(ns)) != (int)sizeof(ns)) {
            fprintf(log, "Identify Namespace failed; nothing was erased.\n");
            return -1;
        }
        unsigned flbas = ns[26], lbaf = (flbas & 0xf) | (flbas >> 5 & 3) << 4;
        snprintf(cmd, sizeof(cmd), "nvme format '%s' --lbaf=%u --ses=%d --force", dev->dev_path, lbaf,
                strcmp(m->id, "nvme-format") ? 2 : 1);
        return run(log, cmd) ? -1 : 0;
    }
    if (nvme_ctrl_path(dev, ctrl, sizeof(ctrl)))
        return -1;
    int act = !strcmp(m->id, "nvme-sanitize-block") ? 2 : !strcmp(m->id, "nvme-sanitize-overwrite") ? 3 : 4;
    snprintf(cmd, sizeof(cmd), "nvme sanitize '%s' --sanact=%d%s", ctrl, act, act == 3 ? " --ovrpat=0 --owpass=1" : "");
    if (run(log, cmd))
        return -1;
    return nvme_sanitize_wait(log, ctrl);
}

int dc_dev_erase(DC_Dev *dev, const DC_EraseMethod *m, char **out) {
    if (is(m, "ata"))
        return dc_dev_secure_erase(dev, !strcmp(m->id, "ata-enhanced"), out);
    char *buf = NULL, cmd[512];
    size_t size;
    if (out)
        *out = NULL;
    FILE *log = open_memstream(&buf, &size);
    if (!log)
        return -1;
    int ret = -1;
    const char *blocker = dc_dev_erase_blocker(dev, m);
    if (blocker) {
        fprintf(log, "%s\n", blocker);
    } else {
        dc_log(DC_LOG_WARNING, "%s: %s started\n", dev->dev_fs_name, m->name);
        if (is(m, "nvme")) {
            ret = nvme_erase(log, dev, m);
        } else {
            // default mode polls REQUEST SENSE until the sanitize is done; --quick skips the 15 s pause
            const char *how = !strcmp(m->id, "scsi-sanitize-block") ? "--block"
                    : !strcmp(m->id, "scsi-sanitize-crypto") ? "--crypto" : "--overwrite --zero";
            snprintf(cmd, sizeof(cmd), "sg_sanitize --quick --verbose %s '%s'", how, dev->dev_path);
            ret = run(log, cmd) ? -1 : 0;
        }
        dc_log(ret ? DC_LOG_ERROR : DC_LOG_INFO, "%s: %s %s\n", dev->dev_fs_name, m->name,
                ret ? "FAILED" : "completed");
    }
    fclose(log);
    if (out)
        *out = buf;
    else
        free(buf);
    return ret;
}
