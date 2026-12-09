#include <cstdlib>

#include "scanrunner.h"

namespace {
const uint32_t kMapCells = 16384;
}

ScanSnapshot takeSnapshot(DC_ScanStats *stats, int maxErrors) {
    ScanSnapshot s;
    if (!stats || !stats->cell_class)
        return s;
    s.valid = true;
    dc_scan_stats_lock(stats);
    s.start = stats->start_lba;
    s.end = stats->end_lba;
    s.cls = QVector<uint8_t>(stats->cell_class, stats->cell_class + stats->nb_cells);
    s.speed = QVector<uint32_t>(stats->cell_speed_kbs, stats->cell_speed_kbs + stats->nb_cells);
    for (int i = 0; i < DC_ScanClass_eCount; i++)
        s.counts[i] = stats->counts[i];
    s.blocks = stats->blocks_done;
    s.sectors = stats->sectors_done;
    s.curLba = stats->cur_lba;
    s.curSpeedKbs = stats->cur_speed_kbs;
    s.maxAccessUs = stats->max_access_us;
    s.nbErrors = stats->nb_errors;
    s.nbRemapped = stats->nb_remapped;
    s.elapsed = dc_scan_stats_elapsed_s(stats);
    s.eta = dc_scan_stats_eta_s(stats);
    for (uint64_t i = 0; i < (uint64_t)maxErrors; i++) {
        const DC_ScanError *e = dc_scan_stats_error(stats, i);
        if (!e)
            break;
        s.errors.append(*e);
    }
    dc_scan_stats_unlock(stats);
    return s;
}

ScanRunner::ScanRunner(QObject *parent) : QObject(parent) {}

ScanRunner::~ScanRunner() {
    stop();
    if (ctx_)
        cleanup();
}

int ScanRunner::onBlock(DC_ProcedureCtx *ctx, void *priv) {
    ScanRunner *self = static_cast<ScanRunner *>(priv);
    dc_scan_stats_add(self->stats_, &ctx->report);
    self->progNum_.store(ctx->progress.num);
    self->progDen_.store(ctx->progress.den);
    return 0;
}

bool ScanRunner::start(DC_Procedure *proc, DC_Dev *dev, DC_OptionSetting *settings) {
    error_.clear();
    if (ctx_) {
        error_ = tr("Another operation is still running");
        return false;
    }
    if (!proc->perform) {
        // Report-only procedure (e.g. SMART): open logs its output, close releases it.
        if (dc_procedure_open(proc, dev, &ctx_, settings) == 0)
            dc_procedure_close(ctx_);
        ctx_ = nullptr;
        return true;
    }

    if (dc_procedure_open(proc, dev, &ctx_, settings) != 0) {
        ctx_ = nullptr;
        error_ = tr("Procedure init failed (see Log tab)");
        return false;
    }
    stats_ = static_cast<DC_ScanStats *>(calloc(1, sizeof(*stats_)));
    if (!stats_ || dc_scan_stats_init(stats_, 0, dev->capacity / 512, kMapCells)) {
        error_ = tr("Device has no usable capacity");
        free(stats_);
        stats_ = nullptr;
        dc_procedure_close(ctx_);
        ctx_ = nullptr;
        return false;
    }
    progNum_.store(0);
    progDen_.store(ctx_->progress.den ? ctx_->progress.den : 1);
    if (dc_procedure_perform_loop_detached(ctx_, onBlock, this, &tid_)) {
        error_ = tr("Cannot start worker thread");
        cleanup();
        return false;
    }
    threadStarted_ = true;
    return true;
}

void ScanRunner::stop() {
    if (ctx_)
        ctx_->interrupt = 1;
}

void ScanRunner::poll() {
    if (!ctx_ || !__atomic_load_n(&ctx_->finished, __ATOMIC_ACQUIRE))
        return;
    final_ = takeSnapshot(stats_);
    cleanup();
    emit finished(interruptedRun_);
}

void ScanRunner::cleanup() {
    if (threadStarted_) {
        pthread_join(tid_, nullptr);
        threadStarted_ = false;
    }
    interruptedRun_ = ctx_ && ctx_->interrupt;
    if (ctx_) {
        dc_procedure_close(ctx_);
        ctx_ = nullptr;
    }
    if (stats_) {
        dc_scan_stats_free(stats_);
        free(stats_);
        stats_ = nullptr;
    }
}
