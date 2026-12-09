#ifndef VWHDD_GUI_SCANRUNNER_H
#define VWHDD_GUI_SCANRUNNER_H

#include <QObject>
#include <QString>
#include <QVector>
#include <atomic>
#include <cstdint>
#include <pthread.h>

extern "C" {
#include "libdevcheck.h"
#include "scan_stats.h"
#include "utils.h"
#include "ui_mutual.h"
}

// Copy of DC_ScanStats taken under its lock; views draw from this without locking.
struct ScanSnapshot {
    bool valid = false;
    uint64_t start = 0, end = 0;
    QVector<uint8_t> cls;       // per stats cell, DC_ScanClass or 0xff
    QVector<uint32_t> speed;    // per stats cell, KiB/s, 0 = none
    uint64_t counts[DC_ScanClass_eCount] = {};
    uint64_t blocks = 0, sectors = 0, curLba = 0;
    uint64_t nbErrors = 0, nbRemapped = 0;
    uint32_t curSpeedKbs = 0;
    uint64_t maxAccessUs = 0;
    double elapsed = 0, eta = -1;
    QVector<DC_ScanError> errors;  // newest first
};

// Takes a snapshot of stats under its mutex. Keeps at most maxErrors error rows.
ScanSnapshot takeSnapshot(DC_ScanStats *stats, int maxErrors = 200);

// Owns one procedure run: open, perform loop on a detached thread, close.
class ScanRunner : public QObject {
    Q_OBJECT
public:
    explicit ScanRunner(QObject *parent = nullptr);
    ~ScanRunner() override;

    // Returns false and sets error() if the procedure could not be opened.
    bool start(DC_Procedure *proc, DC_Dev *dev, DC_OptionSetting *settings);
    void stop();          // asks the loop to interrupt
    void poll();          // called by GUI timer: joins and cleans up when finished
    bool running() const { return ctx_ != nullptr; }
    bool hasStats() const { return stats_ != nullptr; }
    DC_ScanStats *stats() const { return stats_; }
    DC_ProcedureCtx *ctx() const { return ctx_; }
    uint64_t progressNum() const { return progNum_.load(); }
    uint64_t progressDen() const { return progDen_.load(); }
    QString error() const { return error_; }
    // Valid after finished(): state captured just before stats were freed.
    const ScanSnapshot &finalSnapshot() const { return final_; }

signals:
    void finished(bool interrupted);

private:
    static int onBlock(DC_ProcedureCtx *ctx, void *priv);
    void cleanup();
    bool interruptedRun_ = false;

    DC_ProcedureCtx *ctx_ = nullptr;
    DC_ScanStats *stats_ = nullptr;
    pthread_t tid_ = 0;
    bool threadStarted_ = false;
    std::atomic<uint64_t> progNum_{0}, progDen_{1};
    QString error_;
    ScanSnapshot final_;
};

#endif  // VWHDD_GUI_SCANRUNNER_H
