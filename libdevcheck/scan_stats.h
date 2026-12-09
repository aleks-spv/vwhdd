#ifndef SCAN_STATS_H
#define SCAN_STATS_H

#include <inttypes.h>
#include <pthread.h>
#include <time.h>
#include "procedure.h"

// Victoria-style block classes: latency buckets, then error.
typedef enum {
    DC_ScanClass_e5ms = 0,   // < 5 ms
    DC_ScanClass_e20ms,      // < 20 ms
    DC_ScanClass_e50ms,      // < 50 ms
    DC_ScanClass_e150ms,     // < 150 ms
    DC_ScanClass_e500ms,     // < 500 ms
    DC_ScanClass_eSlow,      // >= 500 ms
    DC_ScanClass_eError,     // any non-OK DC_BlockStatus
    DC_ScanClass_eCount,
    DC_ScanClass_eNone = 0xff,  // map cell not visited yet
} DC_ScanClass;

#define DC_SCAN_ERRLOG_SIZE 256

typedef struct dc_scan_error {
    uint64_t lba;
    uint64_t sectors;
    DC_BlockStatus status;
} DC_ScanError;

// Accumulated scan state. Writer: procedure thread via dc_scan_stats_add().
// Readers: UI thread, must hold the lock (dc_scan_stats_lock/unlock) while reading fields.
typedef struct dc_scan_stats {
    pthread_mutex_t mutex;
    uint64_t start_lba, end_lba;       // scanned range [start, end)
    uint32_t nb_cells;                 // fixed-resolution map over the range
    uint8_t *cell_class;               // worst DC_ScanClass seen in cell, DC_ScanClass_eNone if untouched
    uint32_t *cell_speed_kbs;          // last measured speed in cell, KiB/s; 0 = no data
    uint64_t counts[DC_ScanClass_eCount];
    uint64_t blocks_done;
    uint64_t sectors_done;
    uint64_t cur_lba;                  // lba of last reported block
    uint32_t cur_speed_kbs;            // speed of last block
    uint64_t max_access_us;
    struct timespec t_start;
    uint64_t nb_errors;                // total; errlog keeps the last DC_SCAN_ERRLOG_SIZE
    uint64_t nb_remapped;              // error blocks fixed by read_remap (subset of nb_errors)
    DC_ScanError errlog[DC_SCAN_ERRLOG_SIZE];
} DC_ScanStats;

DC_ScanClass dc_scan_classify(uint64_t access_us, DC_BlockStatus status);
// Bucket upper bound in ms for legends; 0 for eSlow/eError.
unsigned dc_scan_class_limit_ms(DC_ScanClass c);

int dc_scan_stats_init(DC_ScanStats *s, uint64_t start_lba, uint64_t end_lba, uint32_t nb_cells);
void dc_scan_stats_free(DC_ScanStats *s);
void dc_scan_stats_add(DC_ScanStats *s, const DC_BlockReport *report);
void dc_scan_stats_lock(DC_ScanStats *s);
void dc_scan_stats_unlock(DC_ScanStats *s);
// Callers hold the lock.
double dc_scan_stats_elapsed_s(const DC_ScanStats *s);
// Returns -1 if unknown.
double dc_scan_stats_eta_s(const DC_ScanStats *s);
// i-th most recent error, 0 = newest. Returns NULL if i >= stored errors.
const DC_ScanError *dc_scan_stats_error(const DC_ScanStats *s, uint64_t i);
const char *dc_block_status_name(DC_BlockStatus status);

#endif // SCAN_STATS_H
