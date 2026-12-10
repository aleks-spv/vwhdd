#define _FILE_OFFSET_BITS 64
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/ioctl.h>
#include <sys/mount.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
#include <assert.h>
#include "procedure.h"
#include "ata.h"
#include "scsi.h"

struct read_priv {
    const char *api_str;
    int64_t start_lba;
    enum Api api;
    int64_t end_lba;
    int64_t lba_to_process;
    int fd;
    void *buf;
    AtaCommand ata_command;
    ScsiCommand scsi_command;
    long old_readahead;  // BLKRAGET writes a long
    uint64_t current_lba;
    const char *order_str;
    int order;           // 0 forward, 1 backward, 2 butterfly
    uint64_t blk_i, nb_blks;
    // read_remap only
    const char *action_str;
    int erase;          // 0: rewrite only unreadable physical sectors, 1: rewrite whole bad block
    int refresh;        // rewrite every readable block with its own data
    int wfd;            // O_DIRECT write descriptor (O_RDWR for refresh)
    void *zbuf;         // BLK_SIZE of zeros, page aligned
    uint64_t granule;   // physical sector in 512-byte LBAs
    uint64_t nb_fixed, nb_failed, nb_refreshed;
};
typedef struct read_priv ReadPriv;

#define SECTORS_AT_ONCE 256
#define BLK_SIZE (SECTORS_AT_ONCE * 512) // FIXME hardcode

#ifndef BLKPBSZGET  // <linux/fs.h> clashes with <sys/mount.h> on new glibc
#define BLKPBSZGET _IO(0x12, 123)
#endif

extern DC_Procedure read_remap;

static int SuggestDefaultValue(DC_Dev *dev, DC_OptionSetting *setting) {
    if (!strcmp(setting->name, "api")) {
        if (dev->ata_capable && dev->sector_size <= 512)
            setting->value = strdup("ata");
        else
            setting->value = strdup("posix");
    } else if (!strcmp(setting->name, "start_lba")) {
        setting->value = strdup("0");
    } else if (!strcmp(setting->name, "end_lba")) {
        char v[24];
        snprintf(v, sizeof(v), "%"PRIu64, dev->capacity / 512);
        setting->value = strdup(v);
    } else if (!strcmp(setting->name, "order")) {
        setting->value = strdup("forward");
    } else if (!strcmp(setting->name, "action")) {
        setting->value = strdup("remap");
    } else {
        return 1;
    }
    return 0;
}

static int Open(DC_ProcedureCtx *ctx) {
    int r;
    int open_flags;
    ReadPriv *priv = ctx->priv;

    // Setting context
    if (!strcmp(priv->api_str, "ata"))
        priv->api = Api_eAta;
    else if (!strcmp(priv->api_str, "posix"))
        priv->api = Api_ePosix;
    else
        return 1;
    if (priv->api == Api_eAta && !ctx->dev->ata_capable)
        return 1;
    if (priv->api == Api_eAta && ctx->dev->sector_size > 512) {
        dc_log(DC_LOG_ERROR, "api=ata works with 512-byte sectors only (device has %d); use api=posix\n",
                ctx->dev->sector_size);
        return 1;
    }
    if (!strcmp(priv->order_str, "forward"))
        priv->order = 0;
    else if (!strcmp(priv->order_str, "backward"))
        priv->order = 1;
    else if (!strcmp(priv->order_str, "butterfly"))
        priv->order = 2;
    else
        return 1;
    ctx->blk_size = BLK_SIZE;
    priv->wfd = -1;
    int64_t dev_end = ctx->dev->capacity / 512;
    if (priv->end_lba <= 0 || priv->end_lba > dev_end)  // 0 = up to the end
        priv->end_lba = dev_end;
    if (priv->start_lba < 0 || priv->start_lba >= priv->end_lba)
        return 1;

    if (priv->api == Api_eAta) {
        open_flags = O_RDWR;
    } else {
        r = posix_memalign(&priv->buf, sysconf(_SC_PAGESIZE), ctx->blk_size);
        if (r)
            return 1;

        open_flags = O_RDONLY | O_DIRECT | O_LARGEFILE | O_NOATIME;
    }

    priv->fd = open(ctx->dev->dev_path, open_flags);
    if (priv->fd == -1) {
        dc_log(DC_LOG_FATAL, "open %s fail\n", ctx->dev->dev_path);
        free(priv->buf);
        return 1;
    }

    if (ctx->procedure == &read_remap) {
        int pbs = 0;
        if (!strcmp(priv->action_str, "erase"))
            priv->erase = 1;
        else if (!strcmp(priv->action_str, "refresh"))
            priv->refresh = 1;
        else if (strcmp(priv->action_str, "remap"))
            goto fail;
        priv->wfd = open(ctx->dev->dev_path, (priv->refresh ? O_RDWR : O_WRONLY) | O_DIRECT | O_LARGEFILE);
        if (priv->wfd == -1) {
            dc_log(DC_LOG_FATAL, "open %s for writing fail\n", ctx->dev->dev_path);
            goto fail;
        }
        // 512e drives: writing a single 512 B LBA makes firmware read-modify-write the
        // unreadable 4K physical sector and fail, so rewrite whole physical sectors.
        if (ioctl(priv->wfd, BLKPBSZGET, &pbs) == -1 || pbs < 512)
            pbs = 512;
        priv->granule = pbs / 512 < SECTORS_AT_ONCE ? pbs / 512 : SECTORS_AT_ONCE;
        // Blocks must start on physical sector boundaries so a rewrite never spans two blocks.
        priv->start_lba -= priv->start_lba % priv->granule;
        if (posix_memalign(&priv->zbuf, sysconf(_SC_PAGESIZE), BLK_SIZE))
            goto fail;
        memset(priv->zbuf, 0, BLK_SIZE);
        if (priv->refresh && !priv->buf && posix_memalign(&priv->buf, sysconf(_SC_PAGESIZE), BLK_SIZE))
            goto fail;
    }

    priv->current_lba = priv->start_lba;
    priv->lba_to_process = priv->end_lba - priv->start_lba;
    priv->nb_blks = (priv->lba_to_process + SECTORS_AT_ONCE - 1) / SECTORS_AT_ONCE;
    ctx->progress.den = priv->nb_blks;

    r = ioctl(priv->fd, BLKFLSBUF, NULL);
    if (r == -1)
      dc_log(DC_LOG_WARNING, "Flushing block device buffers failed\n");
    r = ioctl(priv->fd, BLKRAGET, &priv->old_readahead);
    if (r == -1)
      dc_log(DC_LOG_WARNING, "Getting block device readahead setting failed\n");
    r = ioctl(priv->fd, BLKRASET, 0);
    if (r == -1)
      dc_log(DC_LOG_WARNING, "Disabling block device readahead setting failed\n");
    return 0;

fail:
    if (priv->wfd != -1)
        close(priv->wfd);
    free(priv->zbuf);
    free(priv->buf);
    close(priv->fd);
    return 1;
}

// One re-read of [lba, lba+n): 1 readable, 0 media error (UNC/IDNF/AMNF or EIO), -1 unknown.
static int range_check(ReadPriv *priv, uint64_t lba, uint64_t n) {
    if (priv->api == Api_eAta) {
        memset(&priv->ata_command, 0, sizeof(priv->ata_command));
        memset(&priv->scsi_command, 0, sizeof(priv->scsi_command));
        prepare_ata_command(&priv->ata_command, WIN_VERIFY_EXT, lba, n);
        prepare_scsi_command_from_ata(&priv->scsi_command, &priv->ata_command);
        if (ioctl(priv->fd, SG_IO, &priv->scsi_command))
            return -1;
        switch (scsi_ata_check_return_status(&priv->scsi_command)) {
            case DC_BlockStatus_eOk: return 1;
            case DC_BlockStatus_eUnc: case DC_BlockStatus_eIdnf: case DC_BlockStatus_eAmnf: return 0;
            default: return -1;
        }
    }
    ssize_t r = pread(priv->fd, priv->buf, n * 512, lba * 512);
    if (r == (ssize_t)(n * 512))
        return 1;
    return r == -1 && errno == EIO ? 0 : -1;
}

// Retries before declaring sectors bad: a transient glitch must never cause a write.
static int range_readable(ReadPriv *priv, uint64_t lba, uint64_t n) {
    int verdict = 0;
    for (int i = 0; i < 3; i++) {
        int r = range_check(priv, lba, n);
        if (r == 1)
            return 1;
        if (r == -1)
            verdict = -1;
    }
    return verdict;
}

// Writing a pending sector makes the drive reallocate it (ATA) or reassign it (SCSI AWRE).
static int range_rewrite(ReadPriv *priv, uint64_t lba, uint64_t n) {
    if (pwrite(priv->wfd, priv->zbuf, n * 512, lba * 512) != (ssize_t)(n * 512))
        return 0;
    // Flush drive cache, otherwise the verify below may be served from it.
    fdatasync(priv->wfd);
    return range_readable(priv, lba, n) == 1;
}

// SCSI REASSIGN BLOCKS (sg3_utils) for drives with automatic write reassignment (AWRE) off.
static int scsi_reassign(DC_Dev *dev, uint64_t lba, uint64_t n) {
    int bs = dev->sector_size > 512 ? dev->sector_size / 512 : 1;
    char cmd[1024];
    int len = snprintf(cmd, sizeof(cmd), "sg_reassign --address=");
    for (uint64_t b = lba / bs; b <= (lba + n - 1) / bs && len < (int)sizeof(cmd) - 64; b++)
        len += snprintf(cmd + len, sizeof(cmd) - len, "%s%"PRIu64, b == lba / bs ? "" : ",", b);
    snprintf(cmd + len, sizeof(cmd) - len, " '%s' >/dev/null 2>&1", dev->dev_path);
    int st = system(cmd);
    int code = st == -1 || !WIFEXITED(st) ? -1 : WEXITSTATUS(st);
    if (code == 127)
        dc_log(DC_LOG_WARNING, "sg_reassign not found: install sg3-utils to reassign SAS sectors\n");
    else
        dc_log(code ? DC_LOG_WARNING : DC_LOG_INFO, "LBA %"PRIu64": REASSIGN BLOCKS %s\n", lba,
                code ? "failed" : "done");
    return code == 0;
}

// Victoria-style Remap/Erase of a block that failed to read.
static void fix_block(DC_ProcedureCtx *ctx, ReadPriv *priv, uint64_t sectors) {
    uint64_t lba = priv->current_lba, end = lba + sectors;
    int fixed = 0, failed = 0;
    if (priv->erase) {
        if (range_rewrite(priv, lba, sectors))
            fixed++;
        else
            failed++;
    } else {
        for (uint64_t s = lba; s < end; s += priv->granule) {  // lba is granule-aligned (Open)
            uint64_t n = priv->granule;
            if (s + n > end)
                n = end - s;
            int r = range_readable(priv, s, n);
            if (r == 1)
                continue;
            if (r == -1)  // no clear media error (timeout, transport): never write blindly
                failed++;
            else if (range_rewrite(priv, s, n))
                fixed++;
            else if (!strcmp(ctx->dev->transport, "sas") && scsi_reassign(ctx->dev, s, n) && range_rewrite(priv, s, n))
                fixed++;
            else
                failed++;
        }
    }
    priv->nb_fixed += fixed;
    priv->nb_failed += failed;
    if (fixed && !failed)
        ctx->report.blk_status = DC_BlockStatus_eRemapped;
    if (failed)
        dc_log(DC_LOG_WARNING, "LBA %"PRIu64": %d sector group(s) could not be remapped\n", lba, failed);
}

// Victoria "Refresh": rewrite a readable block with its own data so weak sectors get re-magnetized.
static int refresh_block(ReadPriv *priv, size_t sectors) {
    ssize_t n = sectors * 512;
    off_t off = priv->current_lba * 512;
    if (priv->api == Api_eAta && pread(priv->wfd, priv->buf, n, off) != n)  // VERIFY returns no data
        return 0;
    if (pwrite(priv->wfd, priv->buf, n, off) != n) {
        priv->nb_failed++;
        dc_log(DC_LOG_WARNING, "LBA %"PRIu64": refresh write failed\n", priv->current_lba);
        return 0;
    }
    priv->nb_refreshed++;
    return 1;
}

static int Perform(DC_ProcedureCtx *ctx) {
    ssize_t read_ret;
    int ioctl_ret;
    int ret = 0;
    ReadPriv *priv = ctx->priv;
    // Block visiting order: forward, backward, or butterfly (first, last, second, second-to-last...)
    uint64_t i = priv->blk_i, last = priv->nb_blks - 1;
    uint64_t j = priv->order == 0 ? i : priv->order == 1 ? last - i : (i % 2 ? last - i / 2 : i / 2);
    priv->current_lba = priv->start_lba + j * SECTORS_AT_ONCE;
    uint64_t left = priv->end_lba - priv->current_lba;
    size_t sectors_to_read = left < SECTORS_AT_ONCE ? left : SECTORS_AT_ONCE;

    // Updating context
    ctx->report.lba = priv->current_lba;
    ctx->report.sectors_processed = sectors_to_read;
    ctx->report.blk_status = DC_BlockStatus_eOk;

    // Preparing to act
    if (priv->api == Api_eAta) {
        memset(&priv->ata_command, 0, sizeof(priv->ata_command));
        memset(&priv->scsi_command, 0, sizeof(priv->scsi_command));
        prepare_ata_command(&priv->ata_command, WIN_VERIFY_EXT /* 42h */, priv->current_lba, sectors_to_read);
        prepare_scsi_command_from_ata(&priv->scsi_command, &priv->ata_command);
    }

    // Timing
    _dc_proc_time_pre(ctx);

    // Acting
    if (priv->api == Api_eAta)
        ioctl_ret = ioctl(priv->fd, SG_IO, &priv->scsi_command);
    else
        read_ret = pread(priv->fd, priv->buf, sectors_to_read * 512, priv->current_lba * 512);

    // Timing
    _dc_proc_time_post(ctx);

    // Error handling
    if (priv->api == Api_eAta) {
        // Updating context
        if (ioctl_ret) {  // passthrough itself failed (device gone?): stop the scan
            ctx->report.blk_status = DC_BlockStatus_eError;
            ret = 1;
        } else {
            ctx->report.blk_status = scsi_ata_check_return_status(&priv->scsi_command);
        }
    } else {
        if (read_ret != (ssize_t)(sectors_to_read * 512))
            ctx->report.blk_status = DC_BlockStatus_eError;
    }

    if (priv->refresh && ctx->report.blk_status == DC_BlockStatus_eOk && !refresh_block(priv, sectors_to_read)) {
        // read back for refresh failed: treat as a bad block below
        ctx->report.blk_status = DC_BlockStatus_eError;
    }

    if (priv->wfd != -1 && ctx->report.blk_status != DC_BlockStatus_eOk && ret == 0)
        fix_block(ctx, priv, sectors_to_read);

    // Updating context
    ctx->progress.num++;
    priv->blk_i++;

    return ret;
}

static void Close(DC_ProcedureCtx *ctx) {
    ReadPriv *priv = ctx->priv;
    int r = ioctl(priv->fd, BLKRASET, priv->old_readahead);
    if (r == -1)
      dc_log(DC_LOG_WARNING, "Restoring block device readahead setting failed\n");
    free(priv->buf);
    close(priv->fd);
    if (priv->wfd != -1) {
        if (priv->refresh)
            dc_log(DC_LOG_INFO, "Refresh: %"PRIu64" block(s) rewritten\n", priv->nb_refreshed);
        dc_log(DC_LOG_INFO, "%s: %"PRIu64" sector group(s) remapped, %"PRIu64" failed\n",
                priv->erase ? "Erase" : "Remap", priv->nb_fixed, priv->nb_failed);
        free(priv->zbuf);
        close(priv->wfd);
    }
}

static const char * const api_choices[] = {"ata", "posix", NULL};
static const char * const order_choices[] = {"forward", "backward", "butterfly", NULL};
static DC_ProcedureOption options[] = {
    { "api", "select operation API: \"posix\" for POSIX read(), \"ata\" for ATA \"READ VERIFY EXT\" command", offsetof(ReadPriv, api_str), DC_ProcedureOptionType_eString, api_choices },
    { "start_lba", "set LBA address to begin from", offsetof(ReadPriv, start_lba), DC_ProcedureOptionType_eInt64 },
    { "end_lba", "LBA to stop at (exclusive); 0 or more than device size = end of device", offsetof(ReadPriv, end_lba), DC_ProcedureOptionType_eInt64 },
    { "order", "scan direction: forward, backward, or butterfly (alternates blocks from both ends, stresses head seeks)", offsetof(ReadPriv, order_str), DC_ProcedureOptionType_eString, order_choices },
    { NULL }
};


DC_Procedure read_test = {
    .name = "read_test",
    .display_name = "Read test",
    .help = "Verifies device with reading, from start LBA up to end LBA, forward, backward or butterfly. To get data from source device, it may use ATA \"READ VERIFY EXT\" command, or POSIX read() function, by user choice.",
    .suggest_default_value = SuggestDefaultValue,
    .open = Open,
    .perform = Perform,
    .close = Close,
    .priv_data_size = sizeof(ReadPriv),
    .options = options,
};

static const char * const action_choices[] = {"remap", "erase", "refresh", NULL};
static DC_ProcedureOption remap_options[] = {
    { "api", "select read API: \"ata\" for ATA \"READ VERIFY EXT\" (SATA), \"posix\" for POSIX read() (SAS, NVMe, USB)", offsetof(ReadPriv, api_str), DC_ProcedureOptionType_eString, api_choices },
    { "start_lba", "set LBA address to begin from", offsetof(ReadPriv, start_lba), DC_ProcedureOptionType_eInt64 },
    { "end_lba", "LBA to stop at (exclusive); 0 or more than device size = end of device", offsetof(ReadPriv, end_lba), DC_ProcedureOptionType_eInt64 },
    { "order", "scan direction: forward, backward, or butterfly", offsetof(ReadPriv, order_str), DC_ProcedureOptionType_eString, order_choices },
    { "action", "\"remap\" rewrites only unreadable physical sectors with zeros so the drive reallocates them; \"erase\" zero-fills the whole failed 128 KiB block; \"refresh\" additionally rewrites every readable block with its own data (slow, restores weak sectors; do not interrupt by power loss)", offsetof(ReadPriv, action_str), DC_ProcedureOptionType_eString, action_choices },
    { NULL }
};

DC_Procedure read_remap = {
    .name = "read_remap",
    .display_name = "Read test + Remap / Erase / Refresh",
    .help = "Victoria-style Remap. Reads the device like \"Read test\"; when a block fails, every physical sector of it is re-read and the unreadable ones are overwritten with zeros, which makes the drive reallocate them to spare area, then verified again. Data in unreadable sectors is lost (it was unreadable anyway); readable data is not touched in \"remap\" mode. \"erase\" mode zero-fills the whole failed block. Remapped blocks are listed as REMAPPED. Check SMART Reallocated/Pending counters afterwards.",
    .flags = DC_PROC_FLAG_INVASIVE,
    .suggest_default_value = SuggestDefaultValue,
    .open = Open,
    .perform = Perform,
    .close = Close,
    .priv_data_size = sizeof(ReadPriv),
    .options = remap_options,
};

