#include <stdlib.h>
#include <string.h>

#include "scan_stats.h"
#include "libdevcheck.h"

static const unsigned class_limits_ms[] = { 5, 20, 50, 150, 500 };

DC_ScanClass dc_scan_classify(uint64_t access_us, DC_BlockStatus status) {
    if (status != DC_BlockStatus_eOk)
        return DC_ScanClass_eError;
    for (int i = 0; i < (int)(sizeof(class_limits_ms) / sizeof(class_limits_ms[0])); i++)
        if (access_us < class_limits_ms[i] * 1000ULL)
            return (DC_ScanClass)i;
    return DC_ScanClass_eSlow;
}

unsigned dc_scan_class_limit_ms(DC_ScanClass c) {
    return c < DC_ScanClass_eSlow ? class_limits_ms[c] : 0;
}

int dc_scan_stats_init(DC_ScanStats *s, uint64_t start_lba, uint64_t end_lba, uint32_t nb_cells) {
    memset(s, 0, sizeof(*s));
    if (end_lba <= start_lba || !nb_cells)
        return 1;
    if (nb_cells > end_lba - start_lba)
        nb_cells = end_lba - start_lba;
    s->start_lba = start_lba;
    s->end_lba = end_lba;
    s->nb_cells = nb_cells;
    s->cur_lba = start_lba;
    s->cell_class = malloc(nb_cells);
    s->cell_speed_kbs = calloc(nb_cells, sizeof(*s->cell_speed_kbs));
    if (!s->cell_class || !s->cell_speed_kbs) {
        dc_scan_stats_free(s);
        return 1;
    }
    memset(s->cell_class, DC_ScanClass_eNone, nb_cells);
    pthread_mutex_init(&s->mutex, NULL);
    clock_gettime(DC_BEST_CLOCK, &s->t_start);
    return 0;
}

void dc_scan_stats_free(DC_ScanStats *s) {
    free(s->cell_class);
    free(s->cell_speed_kbs);
    s->cell_class = NULL;
    s->cell_speed_kbs = NULL;
    if (s->nb_cells)
        pthread_mutex_destroy(&s->mutex);
    s->nb_cells = 0;
}

static uint32_t cell_of(const DC_ScanStats *s, uint64_t lba) {
    if (lba < s->start_lba)
        return 0;
    // __int128 avoids overflow of (lba offset * nb_cells) on huge disks
    uint64_t c = (unsigned __int128)(lba - s->start_lba) * s->nb_cells / (s->end_lba - s->start_lba);
    return c >= s->nb_cells ? s->nb_cells - 1 : (uint32_t)c;
}

void dc_scan_stats_add(DC_ScanStats *s, const DC_BlockReport *r) {
    DC_ScanClass cls = dc_scan_classify(r->blk_access_time, r->blk_status);
    uint32_t speed = 0;
    if (r->blk_status == DC_BlockStatus_eOk && r->blk_access_time)
        speed = (uint32_t)(r->sectors_processed * 512 * 1000000ULL / 1024 / r->blk_access_time);

    pthread_mutex_lock(&s->mutex);
    s->counts[cls]++;
    s->blocks_done++;
    s->sectors_done += r->sectors_processed;
    s->cur_lba = r->lba;
    s->cur_speed_kbs = speed;
    if (r->blk_access_time > s->max_access_us)
        s->max_access_us = r->blk_access_time;

    uint64_t last = r->sectors_processed ? r->lba + r->sectors_processed - 1 : r->lba;
    for (uint32_t c = cell_of(s, r->lba), ce = cell_of(s, last); c <= ce; c++) {
        // eNone is 0xff, so a plain max would keep it; treat it as lowest
        if (s->cell_class[c] == DC_ScanClass_eNone || cls > s->cell_class[c])
            s->cell_class[c] = cls;
        if (speed)
            s->cell_speed_kbs[c] = speed;
    }

    if (cls == DC_ScanClass_eError) {
        DC_ScanError *e = &s->errlog[s->nb_errors % DC_SCAN_ERRLOG_SIZE];
        e->lba = r->lba;
        e->sectors = r->sectors_processed;
        e->status = r->blk_status;
        s->nb_errors++;
        if (r->blk_status == DC_BlockStatus_eRemapped)
            s->nb_remapped++;
    }
    pthread_mutex_unlock(&s->mutex);
}

void dc_scan_stats_lock(DC_ScanStats *s) {
    pthread_mutex_lock(&s->mutex);
}

void dc_scan_stats_unlock(DC_ScanStats *s) {
    pthread_mutex_unlock(&s->mutex);
}

double dc_scan_stats_elapsed_s(const DC_ScanStats *s) {
    struct timespec now;
    clock_gettime(DC_BEST_CLOCK, &now);
    return (now.tv_sec - s->t_start.tv_sec) + (now.tv_nsec - s->t_start.tv_nsec) / 1e9;
}

double dc_scan_stats_eta_s(const DC_ScanStats *s) {
    uint64_t total = s->end_lba - s->start_lba;
    if (!s->sectors_done || s->sectors_done >= total)
        return s->sectors_done >= total ? 0 : -1;
    return dc_scan_stats_elapsed_s(s) * (double)(total - s->sectors_done) / s->sectors_done;
}

const DC_ScanError *dc_scan_stats_error(const DC_ScanStats *s, uint64_t i) {
    uint64_t stored = s->nb_errors < DC_SCAN_ERRLOG_SIZE ? s->nb_errors : DC_SCAN_ERRLOG_SIZE;
    if (i >= stored)
        return NULL;
    return &s->errlog[(s->nb_errors - 1 - i) % DC_SCAN_ERRLOG_SIZE];
}

const char *dc_block_status_name(DC_BlockStatus status) {
    switch (status) {
        case DC_BlockStatus_eOk: return "OK";
        case DC_BlockStatus_eError: return "ERR";
        case DC_BlockStatus_eTimeout: return "TIMEOUT";
        case DC_BlockStatus_eUnc: return "UNC";
        case DC_BlockStatus_eIdnf: return "IDNF";
        case DC_BlockStatus_eAbrt: return "ABRT";
        case DC_BlockStatus_eAmnf: return "AMNF";
        case DC_BlockStatus_eRemapped: return "REMAPPED";
    }
    return "?";
}
