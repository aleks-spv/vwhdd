#include <QApplication>
#include <QButtonGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpressionValidator>
#include <QSplitter>
#include <QStatusBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

#include <QFile>
#include <QFileDialog>
#include <QTextStream>

#include "advancedview.h"
#include "blockmap.h"
#include "mainwindow.h"
#include "selftestview.h"
#include "smartview.h"
#include "speedgraph.h"
#include "theme.h"

extern "C" {
#include "log.h"
#include "passport.h"
}

namespace {

MainWindow *gLogWindow = nullptr;

void logCb(void *, enum DC_LogLevel level, const char *fmt, va_list vl) {
    if (level > DC_LOG_INFO || !gLogWindow)
        return;
    char *msg = dc_log_default_form_string(level, fmt, vl);
    if (!msg)
        return;
    gLogWindow->appendLog(level, QString::fromLocal8Bit(msg).trimmed());
    free(msg);
}

QString humanSize(uint64_t bytes) {
    return QLocale().formattedDataSize(static_cast<qint64>(bytes), 1, QLocale::DataSizeSIFormat);
}

QString hms(double s) {
    if (s < 0)
        return QStringLiteral("--:--:--");
    qint64 t = static_cast<qint64>(s);
    return QStringLiteral("%1:%2:%3").arg(t / 3600, 2, 10, QChar('0'))
        .arg(t / 60 % 60, 2, 10, QChar('0')).arg(t % 60, 2, 10, QChar('0'));
}

QString devKind(const DC_Dev *d) {
    if (d->rotational == 1)
        return QStringLiteral("HDD");
    if (d->rotational == 0)
        return strcmp(d->transport, "nvme") ? QStringLiteral("SSD") : QStringLiteral("NVMe");
    return QStringLiteral("?");
}

const char *kClassNames[DC_ScanClass_eCount] = {
    "< 5 ms", "< 20 ms", "< 50 ms", "< 150 ms", "< 500 ms", ">= 500 ms", "Error",
};

QLabel *valueLabel() {
    auto *l = new QLabel(QStringLiteral("-"));
    l->setObjectName(QStringLiteral("value"));
    l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    return l;
}

QLabel *swatch(const QColor &c) {
    auto *l = new QLabel;
    l->setFixedSize(14, 14);
    l->setStyleSheet(QStringLiteral("background: %1; border-radius: 3px;").arg(c.name()));
    return l;
}

}  // namespace

MainWindow::MainWindow(bool demo, QWidget *parent)
    : QMainWindow(parent), demo_(demo), runner_(new ScanRunner(this)) {
    setWindowTitle(QStringLiteral("vwhdd %1 - disk diagnostics").arg(QCoreApplication::applicationVersion()));
    setWindowIcon(QIcon::fromTheme(QStringLiteral("vwhdd")));

    auto *central = new QWidget;
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    if (geteuid() != 0 && !demo_) {
        auto *banner = new QLabel(tr("Running without root: devices may be missing and tests will fail. "
                                     "Start via the menu entry (pkexec) or with sudo."));
        banner->setObjectName(QStringLiteral("banner"));
        banner->setWordWrap(true);
        root->addWidget(banner);
    }

    // Device table + action bar
    auto *devBox = new QGroupBox(tr("Devices"));
    auto *devLay = new QVBoxLayout(devBox);
    devTable_ = new QTableWidget(0, 8);
    devTable_->setHorizontalHeaderLabels({tr("Device"), tr("Model"), tr("Serial"), tr("Size"),
                                          tr("Type"), tr("Bus"), tr("HPA"), tr("Mounted")});
    devTable_->setSelectionBehavior(QAbstractItemView::SelectRows);
    devTable_->setSelectionMode(QAbstractItemView::SingleSelection);
    devTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    devTable_->setAlternatingRowColors(true);
    devTable_->verticalHeader()->hide();
    devTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    devTable_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    devTable_->verticalHeader()->setDefaultSectionSize(24);
    devTable_->setMaximumHeight(128);
    devLay->addWidget(devTable_);

    auto *bar = new QHBoxLayout;
    procCombo_ = new QComboBox;
    procCombo_->setMinimumWidth(280);
    for (DC_Procedure *p = dc_get_next_procedure(nullptr); p; p = dc_get_next_procedure(p)) {
        // report-only procedures (SMART) live in their own tab; read_remap = Read test bad block mode
        if (!p->perform || !strcmp(p->name, "read_remap"))
            continue;
        procCombo_->addItem(QString::fromUtf8(p->display_name), QVariant::fromValue<void *>(p));
    }
    modeBox_ = new QWidget;
    auto *modeLay = new QHBoxLayout(modeBox_);
    modeLay->setContentsMargins(8, 0, 8, 0);
    modeLay->addWidget(new QLabel(tr("Bad blocks:")));
    modeGroup_ = new QButtonGroup(this);
    const struct { const char *name, *help; } modes[] = {
        {QT_TR_NOOP("Ignore"), QT_TR_NOOP("Read only. Nothing is written to the disk.")},
        {QT_TR_NOOP("Remap"), QT_TR_NOOP("Unreadable sectors are overwritten with zeros so the drive replaces them "
                                         "with spare sectors. Their content is lost (it was unreadable anyway); "
                                         "all readable data stays untouched.")},
        {QT_TR_NOOP("Erase"), QT_TR_NOOP("When a block fails, the whole 128 KiB block is zero-filled, including "
                                         "its readable sectors. Use when Remap cannot fix a block.")},
        {QT_TR_NOOP("Refresh"), QT_TR_NOOP("Every block is read and written back with its own data, which restores "
                                           "weak sectors. Data is kept; slow; do not interrupt by power loss.")},
    };
    for (int i = 0; i < 4; i++) {
        auto *rb = new QRadioButton(tr(modes[i].name));
        rb->setToolTip(tr(modes[i].help));
        rb->setChecked(i == 0);
        modeGroup_->addButton(rb, i);
        modeLay->addWidget(rb);
    }
    startBtn_ = new QPushButton(tr("Start"));
    startBtn_->setObjectName(QStringLiteral("primary"));
    stopBtn_ = new QPushButton(tr("Stop"));
    refreshBtn_ = new QPushButton(tr("Rescan devices"));
    reportBtn_ = new QPushButton(tr("Save report..."));
    bar->addWidget(new QLabel(tr("Test:")));
    bar->addWidget(procCombo_);
    bar->addWidget(modeBox_);
    bar->addWidget(startBtn_);
    bar->addWidget(stopBtn_);
    bar->addStretch(1);
    bar->addWidget(reportBtn_);
    bar->addWidget(refreshBtn_);
    devLay->addLayout(bar);
    root->addWidget(devBox);

    // Tabs: Scan / SMART / Log
    tabs_ = new QTabWidget;
    auto *scanTab = new QWidget;
    auto *scanLay = new QHBoxLayout(scanTab);
    auto *left = new QSplitter(Qt::Vertical);
    map_ = new BlockMap;
    graph_ = new SpeedGraph;
    left->addWidget(map_);
    left->addWidget(graph_);
    left->setStretchFactor(0, 3);
    left->setStretchFactor(1, 1);
    scanLay->addWidget(left, 1);

    auto *side = new QVBoxLayout;
    auto *statBox = new QGroupBox(tr("Status"));
    auto *grid = new QGridLayout(statBox);
    state_ = valueLabel();
    lba_ = valueLabel();
    speed_ = valueLabel();
    maxLat_ = valueLabel();
    time_ = valueLabel();
    errors_ = valueLabel();
    remapped_ = valueLabel();
    progress_ = new QProgressBar;
    progress_->setRange(0, 1000);
    progress_->setFormat(QStringLiteral("%p%"));
    const QPair<QString, QLabel *> rows[] = {
        {tr("State"), state_}, {tr("LBA"), lba_}, {tr("Speed"), speed_}, {tr("Max latency"), maxLat_},
        {tr("Time / ETA"), time_}, {tr("Errors"), errors_}, {tr("Remapped"), remapped_},
    };
    int r = 0;
    grid->addWidget(progress_, r++, 0, 1, 2);
    for (const auto &row : rows) {
        auto *k = new QLabel(row.first);
        k->setObjectName(QStringLiteral("muted"));
        grid->addWidget(k, r, 0);
        grid->addWidget(row.second, r++, 1, Qt::AlignRight);
    }
    side->addWidget(statBox);

    auto *legBox = new QGroupBox(tr("Blocks"));
    auto *leg = new QGridLayout(legBox);
    leg->setHorizontalSpacing(6);
    leg->setVerticalSpacing(4);
    for (int i = 0; i <= DC_ScanClass_eCount; i++) {
        bool untouched = i == DC_ScanClass_eCount;
        int row = i % 4, col = i / 4 * 3;  // two columns of four
        leg->addWidget(swatch(Theme::scanClassColor(untouched ? DC_ScanClass_eNone : i)), row, col);
        leg->addWidget(new QLabel(untouched ? tr("Untested") : QString::fromUtf8(kClassNames[i])), row, col + 1);
        legendCount_[i] = valueLabel();
        legendCount_[i]->setText(untouched ? QString() : QStringLiteral("0"));
        leg->addWidget(legendCount_[i], row, col + 2, Qt::AlignRight);
    }
    leg->setColumnMinimumWidth(3, 10);
    side->addWidget(legBox);

    auto *errBox = new QGroupBox(tr("Bad blocks"));
    auto *errLay = new QVBoxLayout(errBox);
    errTable_ = new QTableWidget(0, 3);
    errTable_->setHorizontalHeaderLabels({tr("LBA"), tr("Sectors"), tr("Status")});
    errTable_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    errTable_->verticalHeader()->hide();
    errTable_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    errTable_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    errTable_->verticalHeader()->setDefaultSectionSize(22);
    errTable_->setMinimumHeight(120);
    errTable_->setFont(Theme::monoFont());
    errLay->addWidget(errTable_);
    side->addWidget(errBox, 1);

    auto *sideW = new QWidget;
    sideW->setLayout(side);
    sideW->setFixedWidth(360);
    side->setContentsMargins(0, 0, 0, 0);
    scanLay->addWidget(sideW);
    tabs_->addTab(scanTab, tr("Surface scan"));

    passport_ = new QTableWidget(0, 2);
    passport_->horizontalHeader()->hide();
    passport_->verticalHeader()->hide();
    passport_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    passport_->setSelectionMode(QAbstractItemView::NoSelection);
    passport_->setShowGrid(false);
    passport_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    passport_->horizontalHeader()->setStretchLastSection(true);
    passport_->verticalHeader()->setDefaultSectionSize(22);
    tabs_->addTab(passport_, tr("Passport"));
    smart_ = new SmartView;
    tabs_->addTab(smart_, tr("SMART"));
    selftest_ = new SelfTestView;
    tabs_->addTab(selftest_, tr("Self-tests"));
    advanced_ = new AdvancedView;
    tabs_->addTab(advanced_, tr("Advanced"));
    log_ = new QPlainTextEdit;
    log_->setReadOnly(true);
    log_->setFont(Theme::monoFont());
    log_->setMaximumBlockCount(5000);
    tabs_->addTab(log_, tr("Log"));
    root->addWidget(tabs_, 1);
    setCentralWidget(central);

    connect(refreshBtn_, &QPushButton::clicked, this, &MainWindow::refreshDevices);
    connect(reportBtn_, &QPushButton::clicked, this, &MainWindow::saveReport);
    connect(startBtn_, &QPushButton::clicked, this, &MainWindow::startProcedure);
    connect(stopBtn_, &QPushButton::clicked, this, &MainWindow::stopProcedure);
    connect(devTable_, &QTableWidget::itemSelectionChanged, this, &MainWindow::onDeviceChanged);
    connect(procCombo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        DC_Procedure *p = currentProc();
        procCombo_->setToolTip(p ? QString::fromUtf8(p->help).simplified() : QString());
        modeBox_->setVisible(p && !strcmp(p->name, "read_test"));
    });
    connect(runner_, &ScanRunner::finished, this, &MainWindow::onFinished);
    connect(advanced_, &AdvancedView::busyChanged, this, [this] { setRunning(runner_->running()); });
    timer_ = new QTimer(this);
    connect(timer_, &QTimer::timeout, this, &MainWindow::tick);
    timer_->start(33);

    gLogWindow = this;
    dc_log_set_callback(logCb, nullptr);
    if (demo_)
        loadDemo();
    else
        refreshDevices();
    emit procCombo_->currentIndexChanged(procCombo_->currentIndex());
    setRunning(false);
}

MainWindow::~MainWindow() {
    dc_log_set_callback(dc_log_default_func, nullptr);
    gLogWindow = nullptr;
    delete runner_;  // joins the worker before the device list goes away
    runner_ = nullptr;
    freeSettings();
    if (list_)
        dc_dev_list_free(list_);
}

void MainWindow::appendLog(int level, const QString &line) {
    QMetaObject::invokeMethod(this, [this, level, line] {
        QString color = level <= DC_LOG_ERROR ? QStringLiteral("#f44336")
                        : level == DC_LOG_WARNING ? QStringLiteral("#ff9800") : QStringLiteral("#c0c5ce");
        log_->appendHtml(QStringLiteral("<span style='color:#5c6370'>%1</span> <span style='color:%2'>%3</span>")
                             .arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss")), color,
                                  line.toHtmlEscaped()));
        if (level <= DC_LOG_ERROR)
            statusBar()->showMessage(line, 8000);
    }, Qt::QueuedConnection);
}

DC_Dev *MainWindow::currentDev() const {
    int row = devTable_->currentRow();
    if (!list_ || row < 0 || row >= dc_dev_list_size(list_))
        return nullptr;
    return dc_dev_list_get_entry(list_, row);
}

DC_Procedure *MainWindow::currentProc() const {
    return static_cast<DC_Procedure *>(procCombo_->currentData().value<void *>());
}

void MainWindow::refreshDevices() {
    if (runner_->running())
        return;
    DC_Dev *cur = currentDev();
    QString keep = cur ? QString::fromUtf8(cur->dev_path) : QString();
    if (list_)
        dc_dev_list_free(list_);
    list_ = dc_dev_list();
    int n = list_ ? dc_dev_list_size(list_) : 0;
    devTable_->setRowCount(n);
    int sel = n ? 0 : -1;
    for (int i = 0; i < n; i++) {
        DC_Dev *d = dc_dev_list_get_entry(list_, i);
        bool hpa = d->ata_capable && d->native_capacity && d->native_capacity != d->capacity;
        const QString cells[] = {
            QString::fromUtf8(d->dev_fs_name), QString::fromUtf8(d->model_str ? d->model_str : "?"),
            QString::fromUtf8(d->serial_no ? d->serial_no : ""), humanSize(d->capacity), devKind(d),
            QString::fromUtf8(d->transport), hpa ? tr("yes") : QString(), d->mounted ? tr("MOUNTED") : QString(),
        };
        for (int c = 0; c < 8; c++) {
            auto *it = new QTableWidgetItem(cells[c]);
            if (c == 7 && d->mounted)
                it->setForeground(Theme::warnColor());
            devTable_->setItem(i, c, it);
        }
        if (QString::fromUtf8(d->dev_path) == keep)
            sel = i;
    }
    if (sel >= 0)
        devTable_->selectRow(sel);
    onDeviceChanged();
    appendLog(DC_LOG_INFO, tr("Found %n device(s)", nullptr, n));
}

void MainWindow::onDeviceChanged() {
    DC_Dev *d = currentDev();
    smart_->setDevice(d ? QString::fromUtf8(d->dev_path) : QString());
    selftest_->setDevice(d ? QString::fromUtf8(d->dev_path) : QString());
    if (!demo_)
        advanced_->setDevice(d);
    QString pp;
    if (d) {
        char *t = dc_dev_passport(d);
        pp = QString::fromUtf8(t);
        free(t);
    }
    showPassport(pp);
    if (d) {
        char buf[256];
        ui_dev_descr_format(buf, sizeof(buf), d);
        setWindowTitle(QStringLiteral("vwhdd %1 - %2").arg(QCoreApplication::applicationVersion(), QString::fromUtf8(buf)));
    }
    setRunning(runner_->running());
}

void MainWindow::setRunning(bool on) {
    advanced_->setEnabled(!on);  // no drive commands during a scan
    stopBtn_->setEnabled(on);
    on = on || advanced_->busy();
    startBtn_->setEnabled(!on && currentDev() && currentProc());
    devTable_->setEnabled(!on);
    procCombo_->setEnabled(!on);
    modeBox_->setEnabled(!on);
    refreshBtn_->setEnabled(!on && !demo_);
}

bool MainWindow::confirmInvasive(DC_Dev *dev, DC_Procedure *proc) {
    QString name = QString::fromUtf8(dev->dev_fs_name);
    QString text = tr("<b>%1</b> writes to the disk and may destroy data on <b>%2</b> (%3).")
                       .arg(QString::fromUtf8(proc->display_name).toHtmlEscaped(), dev->dev_path,
                            QString::fromUtf8(dev->model_str ? dev->model_str : "?").toHtmlEscaped());
    if (dev->mounted)
        text += tr("<br><span style='color:#ff9800'><b>The device is MOUNTED.</b> Unmount it first.</span>");
    text += tr("<br><br>Type the device name <b>%1</b> to continue:").arg(name);
    bool ok = false;
    QString typed = QInputDialog::getText(this, tr("Confirm destructive operation"), text, QLineEdit::Normal,
                                          QString(), &ok);
    if (ok && typed.trimmed() != name)
        QMessageBox::information(this, tr("Cancelled"), tr("Device name did not match."));
    return ok && typed.trimmed() == name;
}

// action != nullptr: preset value of the "action" option (chosen by the Bad blocks radio), not shown
bool MainWindow::askOptions(DC_Dev *dev, DC_Procedure *proc, const char *action) {
    settingsN_ = proc->options_num;
    settings_ = static_cast<DC_OptionSetting *>(calloc(settingsN_ + 1, sizeof(*settings_)));
    if (!settings_)
        return false;
    for (int i = 0; i < settingsN_; i++) {
        settings_[i].name = proc->options[i].name;
        if (proc->suggest_default_value(dev, &settings_[i])) {
            QMessageBox::critical(this, tr("Error"), tr("No default value for option %1").arg(settings_[i].name));
            return false;
        }
        if (action && !strcmp(settings_[i].name, "action")) {
            free(settings_[i].value);
            settings_[i].value = strdup(action);
        }
    }
    if (!settingsN_)
        return true;

    QDialog dlg(this);
    dlg.setWindowTitle(QString::fromUtf8(proc->display_name));
    auto *form = new QFormLayout;
    QVector<QWidget *> editors;
    for (int i = 0; i < settingsN_; i++) {
        const DC_ProcedureOption &o = proc->options[i];
        if (action && !strcmp(o.name, "action")) {
            editors.append(nullptr);
            continue;
        }
        QString val = QString::fromUtf8(settings_[i].value);
        QWidget *w;
        if (o.choices) {
            auto *cb = new QComboBox;
            for (const char *const *c = o.choices; *c; c++)
                cb->addItem(QString::fromUtf8(*c));
            cb->setCurrentText(val);
            w = cb;
        } else {
            auto *le = new QLineEdit(val);
            if (o.type == DC_ProcedureOptionType_eInt64)
                le->setValidator(new QRegularExpressionValidator(QRegularExpression(QStringLiteral("\\d+")), le));
            w = le;
        }
        w->setToolTip(QString::fromUtf8(o.help));
        editors.append(w);
        auto *label = new QLabel(QString::fromUtf8(o.name).replace(QLatin1Char('_'), QLatin1Char(' ')) + QLatin1Char(':'));
        label->setToolTip(QString::fromUtf8(o.help));
        form->addRow(label, w);
        if (o.help) {
            auto *hint = new QLabel(QString::fromUtf8(o.help));
            hint->setObjectName(QStringLiteral("muted"));
            hint->setWordWrap(true);
            hint->setMaximumWidth(460);
            form->addRow(QString(), hint);
        }
    }
    auto *lay = new QVBoxLayout(&dlg);
    lay->addLayout(form);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setObjectName(QStringLiteral("primary"));
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    lay->addWidget(bb);
    if (dlg.exec() != QDialog::Accepted)
        return false;
    for (int i = 0; i < settingsN_; i++) {
        if (!editors[i])
            continue;
        QString v = proc->options[i].choices ? static_cast<QComboBox *>(editors[i])->currentText()
                                             : static_cast<QLineEdit *>(editors[i])->text().trimmed();
        if (v.isEmpty()) {
            QMessageBox::warning(this, tr("Error"), tr("Option '%1' is empty").arg(settings_[i].name));
            return false;
        }
        free(settings_[i].value);
        settings_[i].value = strdup(v.toUtf8().constData());
    }
    return true;
}

void MainWindow::freeSettings() {
    if (!settings_)
        return;
    for (int i = 0; i < settingsN_; i++)
        free(settings_[i].value);
    free(settings_);
    settings_ = nullptr;
    settingsN_ = 0;
}

void MainWindow::startProcedure() {
    DC_Dev *dev = currentDev();
    DC_Procedure *proc = currentProc();
    if (!dev || !proc || runner_->running())
        return;
    static const char *const actions[] = {nullptr, "remap", "erase", "refresh"};
    const char *action = nullptr;
    if (!strcmp(proc->name, "read_test") && modeGroup_->checkedId() > 0) {
        action = actions[modeGroup_->checkedId()];
        proc = dc_find_procedure(const_cast<char *>("read_remap"));
        if (!proc)
            return;
    }
    if ((proc->flags & DC_PROC_FLAG_INVASIVE) && !confirmInvasive(dev, proc))
        return;
    if (!askOptions(dev, proc, action)) {
        freeSettings();
        return;
    }
    runTitle_ = action ? tr("Read test + %1").arg(modeGroup_->checkedButton()->text()) : QString::fromUtf8(proc->display_name);
    appendLog(DC_LOG_INFO, tr("Starting '%1' on %2").arg(runTitle_, dev->dev_path));
    tabs_->setCurrentIndex(0);
    state_->setText(tr("STARTING"));
    QApplication::setOverrideCursor(Qt::WaitCursor);  // open() may be slow (copy journal)
    bool ok = runner_->start(proc, dev, settings_);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        state_->setText(tr("FAILED"));
        QMessageBox::critical(this, tr("Error"), runner_->error());
        freeSettings();
        return;
    }
    if (!runner_->running()) {  // report-only procedure finished inside start()
        freeSettings();
        state_->setText(tr("DONE"));
        return;
    }
    setRunning(true);
}

void MainWindow::stopProcedure() {
    if (!runner_->running())
        return;
    runner_->stop();
    state_->setText(tr("STOPPING"));
    stopBtn_->setEnabled(false);
}

void MainWindow::tick() {
    if (!runner_->running())
        return;
    uint64_t den = runner_->progressDen();
    double p = den ? static_cast<double>(runner_->progressNum()) / den : 0;
    showSnapshot(takeSnapshot(runner_->stats()), p);
    if (runner_->ctx() && !runner_->ctx()->interrupt)
        state_->setText(tr("RUNNING"));
    runner_->poll();
}

void MainWindow::onFinished(bool interrupted) {
    const ScanSnapshot &s = runner_->finalSnapshot();
    showSnapshot(s, interrupted ? (s.end > s.start ? double(s.sectors) / (s.end - s.start) : 0) : 1.0);
    state_->setText(interrupted ? tr("STOPPED") : tr("DONE"));
    freeSettings();
    setRunning(false);
    QString msg = tr("'%1' %2: %3 errors, %4 remapped")
                      .arg(runTitle_, interrupted ? tr("stopped") : tr("finished"))
                      .arg(s.nbErrors).arg(s.nbRemapped);
    appendLog(s.nbErrors > s.nbRemapped ? DC_LOG_WARNING : DC_LOG_INFO, msg);
    statusBar()->showMessage(msg);
    if (quitAfterStop_)
        close();
    else
        refreshDevices();  // capacity/HPA may have changed
}

void MainWindow::showSnapshot(const ScanSnapshot &s, double p) {
    if (!s.valid)
        return;
    lastSnap_ = s;
    map_->setSnapshot(s);
    graph_->setSnapshot(s);
    progress_->setValue(static_cast<int>(std::lround(qBound(0.0, p, 1.0) * 1000)));
    lba_->setText(QLocale().toString(static_cast<qulonglong>(s.curLba)));
    speed_->setText(QStringLiteral("%1 MB/s").arg(s.curSpeedKbs * 1.024 / 1000, 0, 'f', 1));
    maxLat_->setText(QStringLiteral("%1 ms").arg(s.maxAccessUs / 1000.0, 0, 'f', 1));
    time_->setText(hms(s.elapsed) + QStringLiteral(" / ") + hms(s.eta));
    errors_->setText(QString::number(s.nbErrors));
    errors_->setStyleSheet(s.nbErrors > s.nbRemapped ? QStringLiteral("color:#f44336; font-weight:bold") : QString());
    remapped_->setText(QString::number(s.nbRemapped));
    remapped_->setStyleSheet(s.nbRemapped ? QStringLiteral("color:#4caf50; font-weight:bold") : QString());
    for (int i = 0; i < DC_ScanClass_eCount; i++)
        legendCount_[i]->setText(QLocale().toString(static_cast<qulonglong>(s.counts[i])));
    if (errTable_->rowCount() != s.errors.size() || (s.errors.size() && errTable_->item(0, 0) &&
            errTable_->item(0, 0)->text() != QString::number(s.errors[0].lba))) {
        errTable_->setRowCount(s.errors.size());
        for (int i = 0; i < s.errors.size(); i++) {
            const DC_ScanError &e = s.errors[i];
            bool fixed = e.status == DC_BlockStatus_eRemapped;
            const QString cells[] = {QString::number(e.lba), QString::number(e.sectors),
                                     QString::fromUtf8(dc_block_status_name(e.status))};
            for (int c = 0; c < 3; c++) {
                auto *it = new QTableWidgetItem(cells[c]);
                it->setForeground(fixed ? Theme::remappedColor() : Theme::errorColor());
                errTable_->setItem(i, c, it);
            }
        }
    }
}

void MainWindow::showPassport(const QString &text) {
    // dc_dev_passport format: "#Section" headers and "Key\tValue" items
    passportText_ = text;
    passport_->setRowCount(0);
    static const QStringList alarms = {QStringLiteral("LOCKED"), QStringLiteral("FROZEN"), QStringLiteral("HPA active")};
    for (const QString &line : text.split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
        int r = passport_->rowCount();
        passport_->insertRow(r);
        if (line.startsWith(QLatin1Char('#'))) {
            auto *it = new QTableWidgetItem(line.mid(1));
            QFont f = it->font();
            f.setBold(true);
            it->setFont(f);
            it->setForeground(Theme::accentColor());
            passport_->setItem(r, 0, it);
            passport_->setSpan(r, 0, 1, 2);
            continue;
        }
        auto *k = new QTableWidgetItem(QStringLiteral("    ") + line.section(QLatin1Char('\t'), 0, 0));
        k->setForeground(Theme::scanClassColor(DC_ScanClass_e20ms));
        auto *v = new QTableWidgetItem(line.section(QLatin1Char('\t'), 1));
        v->setFont(Theme::monoFont());
        for (const QString &a : alarms)
            if (v->text().contains(a))
                v->setForeground(Theme::warnColor());
        passport_->setItem(r, 0, k);
        passport_->setItem(r, 1, v);
    }
}

void MainWindow::saveReport() {
    DC_Dev *d = currentDev();
    QString name = d ? QString::fromUtf8(d->dev_fs_name) : QStringLiteral("demo");
    QString path = QFileDialog::getSaveFileName(this, tr("Save report"),
        QStringLiteral("vwhdd-%1-%2.txt").arg(name, QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmm"))),
        tr("Text files (*.txt)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
        QMessageBox::critical(this, tr("Error"), tr("Cannot write %1: %2").arg(path, file.errorString()));
        return;
    }
    QTextStream out(&file);
    out << "vwhdd " WHDD_VERSION " report, " << QDateTime::currentDateTime().toString(Qt::ISODate) << "\n\n";
    for (const QString &line : passportText_.split(QLatin1Char('\n'), Qt::SkipEmptyParts))
        out << (line.startsWith(QLatin1Char('#')) ? QStringLiteral("\n== %1 ==").arg(line.mid(1))
                                                  : QStringLiteral("%1 %2").arg(line.section(QLatin1Char('\t'), 0, 0), -18)
                                                        .arg(line.section(QLatin1Char('\t'), 1))) << "\n";
    const ScanSnapshot &s = lastSnap_;
    if (s.valid) {
        out << "\n== Surface scan" << (runTitle_.isEmpty() ? QString() : QStringLiteral(": ") + runTitle_) << " ==\n";
        out << "State          " << state_->text() << "\n";
        out << "Range          " << s.start << " - " << s.end << ", last LBA " << s.curLba << "\n";
        out << "Time           " << hms(s.elapsed) << "\n";
        out << "Max latency    " << QString::number(s.maxAccessUs / 1000.0, 'f', 1) << " ms\n";
        for (int i = 0; i < DC_ScanClass_eCount; i++)
            out << QStringLiteral("%1 %2\n").arg(QString::fromUtf8(kClassNames[i]), -14).arg(s.counts[i]);
        out << "Errors " << s.nbErrors << ", remapped " << s.nbRemapped << "\n";
        for (const DC_ScanError &e : s.errors)
            out << "  LBA " << e.lba << " +" << e.sectors << "  " << dc_block_status_name(e.status) << "\n";
    }
    out << "\n== Log ==\n" << log_->toPlainText() << "\n";
    out.flush();
    if (file.error() != QFileDevice::NoError) {
        QMessageBox::critical(this, tr("Error"), tr("Writing %1 failed: %2").arg(path, file.errorString()));
        return;
    }
    statusBar()->showMessage(tr("Report saved to %1").arg(path), 8000);
}

void MainWindow::closeEvent(QCloseEvent *ev) {
    if (advanced_->busy()) {
        QMessageBox::warning(this, tr("Operation running"),
                             tr("A drive command (Secure Erase / settings) is running and cannot be interrupted. "
                                "Wait until it finishes."));
        ev->ignore();
        return;
    }
    if (!runner_->running()) {
        ev->accept();
        return;
    }
    if (QMessageBox::question(this, tr("Operation running"), tr("Stop the running operation and quit?")) ==
        QMessageBox::Yes) {
        quitAfterStop_ = true;
        stopProcedure();
    }
    ev->ignore();
}

void MainWindow::loadDemo() {
    // Synthetic data for screenshots and UI work without a disk.
    const int n = 16384;
    ScanSnapshot s;
    s.valid = true;
    s.start = 0;
    s.end = 1953525168ULL;  // 1 TB
    s.cls.fill(DC_ScanClass_eNone, n);
    s.speed.fill(0, n);
    const int done = n * 62 / 100;
    srand(7);
    for (int i = 0; i < done; i++) {
        int r = rand() % 1000;
        uint8_t c = r < 900 ? DC_ScanClass_e5ms : r < 965 ? DC_ScanClass_e20ms : r < 985 ? DC_ScanClass_e50ms
                  : r < 994 ? DC_ScanClass_e150ms : r < 998 ? DC_ScanClass_e500ms : DC_ScanClass_eSlow;
        if (i > 5200 && i < 5230 && rand() % 3 == 0)
            c = DC_ScanClass_eError;
        s.cls[i] = c;
        s.speed[i] = static_cast<uint32_t>((190 - 90.0 * i / n + rand() % 9) * 1000);
    }
    const uint64_t perCell = (s.end - s.start) / n;
    const uint64_t blocks = s.end / 256 * 62 / 100;
    for (int i = 0; i < done; i++)
        if (s.cls[i] != DC_ScanClass_eNone)
            s.counts[s.cls[i]]++;
    for (int c = 0; c < DC_ScanClass_eCount; c++)
        s.counts[c] = c == DC_ScanClass_eError ? s.counts[c] : s.counts[c] * (blocks / done);
    for (int i = done - 1; i >= 0; i--)
        if (s.cls[i] == DC_ScanClass_eError)
            s.errors.append({i * perCell + 128, 256, s.errors.size() % 3 ? DC_BlockStatus_eRemapped : DC_BlockStatus_eUnc});
    s.nbErrors = s.errors.size();
    for (const auto &e : s.errors)
        s.nbRemapped += e.status == DC_BlockStatus_eRemapped;
    s.blocks = blocks;
    s.sectors = blocks * 256;
    s.curLba = s.sectors;
    s.curSpeedKbs = 128400;
    s.maxAccessUs = 612000;
    s.elapsed = 4380;
    s.eta = 2690;
    showSnapshot(s, 0.62);
    state_->setText(QStringLiteral("DEMO"));

    devTable_->setRowCount(2);
    const QStringList rows[] = {
        {"sda", "WDC WD10EZEX-00BN5A0", "WD-WCC3F7XXXXXX", "1.0 TB", "HDD", "sata", "", ""},
        {"nvme0n1", "Samsung SSD 970 EVO Plus 500GB", "S4EVNX0XXXXXXX", "500.1 GB", "NVMe", "nvme", "", "MOUNTED"},
    };
    for (int i = 0; i < 2; i++)
        for (int c = 0; c < 8; c++)
            devTable_->setItem(i, c, new QTableWidgetItem(rows[i][c]));
    devTable_->item(1, 7)->setForeground(Theme::warnColor());
    devTable_->selectRow(0);
    smart_->setDemo();
    selftest_->setDemo();
    advanced_->setDemo();
    showPassport(QStringLiteral(
        "#Device\nPath\t/dev/sda\nCapacity\t1,000,204,886,016 bytes (1000.2 GB)\nBus\tsata\nType\tHDD\n"
        "#Identity\nModel\tWDC WD10EZEX-00BN5A0\nSerial\tWD-WCC3F7XXXXXX\nFirmware\t01.01A01\n"
        "WWN\t5014 ee65 xxxx xxxx\nATA standard\tACS-3\n"
        "#Geometry\nUser LBAs\t1,953,525,168 (LBA48)\nSector size\t512 logical / 4096 physical\n"
        "Rotation\t7200 rpm\nForm factor\t3.5\"\n"
        "#Interface\nMax speed\tSATA 6.0 Gb/s\nCurrent speed\t6.0 Gb/s\nNCQ\tsupported, depth 32\n"
        "#Features\nSMART\tsupported, enabled\nWrite cache\tsupported, enabled\nRead look-ahead\tsupported, enabled\n"
        "HPA\tsupported, enabled\nDCO\tsupported\nTRIM\tnot supported\nAAM\tnot supported\n"
        "APM\tsupported, enabled, level 128\n"
        "#Security\nSecurity\tsupported, disabled\nState\tunlocked, FROZEN\nErase time\t122 min\n"
        "Enhanced erase\tnot supported\n"));
    appendLog(DC_LOG_INFO, QStringLiteral("Demo mode: synthetic scan data, no device access"));
    appendLog(DC_LOG_WARNING, QStringLiteral("Block 1302528000: UNC, remapped by overwrite"));
}
