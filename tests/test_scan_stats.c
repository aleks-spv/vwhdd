// Tests call code inside assert(): keep it in Release (-DNDEBUG) builds, e.g. dh_auto_test.
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "libdevcheck.h"
#include "scan_stats.h"

static void add(DC_ScanStats *s, uint64_t lba, uint64_t n, uint64_t us, DC_BlockStatus st) {
    DC_BlockReport r = { .lba = lba, .sectors_processed = n, .blk_access_time = us, .blk_status = st };
    dc_scan_stats_add(s, &r);
}

int main(void) {
    assert(!dc_init());
    assert(dc_scan_classify(4999, DC_BlockStatus_eOk) == DC_ScanClass_e5ms);
    assert(dc_scan_classify(5000, DC_BlockStatus_eOk) == DC_ScanClass_e20ms);
    assert(dc_scan_classify(499999, DC_BlockStatus_eOk) == DC_ScanClass_e500ms);
    assert(dc_scan_classify(500000, DC_BlockStatus_eOk) == DC_ScanClass_eSlow);
    assert(dc_scan_classify(1, DC_BlockStatus_eUnc) == DC_ScanClass_eError);

    DC_ScanStats s;
    assert(dc_scan_stats_init(&s, 0, 1000, 10) == 0);  // 100 lba per cell
    assert(s.cell_class[0] == DC_ScanClass_eNone);
    add(&s, 0, 100, 1000, DC_BlockStatus_eOk);
    assert(s.cell_class[0] == DC_ScanClass_e5ms && s.cell_class[1] == DC_ScanClass_eNone);
    assert(s.cell_speed_kbs[0] == 100 * 512 * 1000 / 1024);  // 50 KiB in 1 ms
    add(&s, 50, 100, 60000, DC_BlockStatus_eOk);  // spans cells 0 and 1
    assert(s.cell_class[0] == DC_ScanClass_e150ms && s.cell_class[1] == DC_ScanClass_e150ms);
    add(&s, 0, 10, 1, DC_BlockStatus_eOk);  // faster block must not downgrade worst class
    assert(s.cell_class[0] == DC_ScanClass_e150ms);

    for (int i = 0; i < DC_SCAN_ERRLOG_SIZE + 5; i++)
        add(&s, 900 + i % 100, 1, 10, DC_BlockStatus_eUnc);
    assert(s.cell_class[9] == DC_ScanClass_eError);
    assert(s.nb_errors == DC_SCAN_ERRLOG_SIZE + 5);
    assert(dc_scan_stats_error(&s, 0)->lba == 900 + (DC_SCAN_ERRLOG_SIZE + 4) % 100);
    assert(dc_scan_stats_error(&s, DC_SCAN_ERRLOG_SIZE - 1) != NULL);
    assert(dc_scan_stats_error(&s, DC_SCAN_ERRLOG_SIZE) == NULL);
    assert(s.counts[DC_ScanClass_eError] == DC_SCAN_ERRLOG_SIZE + 5);
    assert(s.cur_lba == 900 + (DC_SCAN_ERRLOG_SIZE + 4) % 100);
    add(&s, 800, 1, 10, DC_BlockStatus_eRemapped);  // remapped stays red on the map, counted apart
    assert(s.cell_class[8] == DC_ScanClass_eError && s.nb_remapped == 1);

    // nb_cells clamps to range length; last lba maps to last cell
    DC_ScanStats t;
    assert(dc_scan_stats_init(&t, 10, 13, 100) == 0 && t.nb_cells == 3);
    add(&t, 12, 1, 10, DC_BlockStatus_eOk);
    assert(t.cell_class[2] == DC_ScanClass_e5ms);
    assert(dc_scan_stats_eta_s(&t) >= 0);

    dc_scan_stats_free(&s);
    dc_scan_stats_free(&t);
    DC_ScanStats bad;
    assert(dc_scan_stats_init(&bad, 5, 5, 10) != 0);
    puts("scan_stats: ok");
    return 0;
}
