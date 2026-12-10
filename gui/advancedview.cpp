#include <cstdlib>
#include <cstring>
#include <QComboBox>
#include <QDateTime>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include "advancedview.h"
#include "theme.h"

extern "C" {
#include "ata_settings.h"
#include "erase.h"
#include "utils.h"
}

namespace {

unsigned word(const DC_Dev &d, int w) {
    return d.identify[2 * w] | d.identify[2 * w + 1] << 8;
}

QLabel *hint(const QString &text) {
    auto *l = new QLabel(text);
    l->setStyleSheet(QStringLiteral("color:#8a919c"));
    l->setWordWrap(true);
    return l;
}

char *dupOrNull(const char *s) {
    return s ? strdup(s) : nullptr;
}

}  // namespace

AdvancedView::AdvancedView(QWidget *parent) : QWidget(parent) {
    auto *lay = new QVBoxLayout(this);

    settingsBox_ = new QGroupBox(tr("Drive settings (ATA SET FEATURES via hdparm)"));
    auto *g = new QGridLayout(settingsBox_);
    g->setColumnStretch(3, 1);
    auto addRow = [&](int row, const QString &name, QWidget *edit, QLabel *&cur, int setting,
                      const QString &help, std::function<int()> value) {
        g->addWidget(new QLabel(name), row, 0);
        g->addWidget(edit, row, 1);
        auto *btn = new QPushButton(tr("Apply"));
        applyBtns_ << btn;
        connect(btn, &QPushButton::clicked, this, [this, setting, value] { apply(setting, value()); });
        g->addWidget(btn, row, 2);
        cur = new QLabel;
        cur->setMinimumWidth(110);
        auto *right = new QHBoxLayout;
        right->addWidget(cur);
        right->addWidget(hint(help), 1);
        g->addLayout(right, row, 3);
    };
    apm_ = new QSpinBox;
    apm_->setRange(1, 255);
    apm_->setValue(254);
    addRow(0, tr("APM level"), apm_, apmCur_, DC_AtaSetting_eApm,
           tr("1-127 allow spin-down, 128-254 no spin-down (254 = max performance), 255 = disable."),
           [this] { return apm_->value(); });
    aam_ = new QSpinBox;
    aam_->setRange(128, 254);
    aam_->setValue(254);
    addRow(1, tr("AAM level"), aam_, aamCur_, DC_AtaSetting_eAam,
           tr("128 = quietest seeks, 254 = fastest. Obsolete on most modern drives."),
           [this] { return aam_->value(); });
    wcache_ = new QComboBox;
    wcache_->addItems({tr("on"), tr("off")});
    addRow(2, tr("Write cache"), wcache_, wcacheCur_, DC_AtaSetting_eWriteCache,
           tr("Off is safer on power loss but much slower."), [this] { return wcache_->currentIndex() == 0; });
    lookahead_ = new QComboBox;
    lookahead_->addItems({tr("on"), tr("off")});
    addRow(3, tr("Read look-ahead"), lookahead_, lookaheadCur_, DC_AtaSetting_eLookAhead,
           tr("Drive-side read prefetch."), [this] { return lookahead_->currentIndex() == 0; });
    lay->addWidget(settingsBox_);

    eraseBox_ = new QGroupBox(tr("Secure Erase / Sanitize (done by the drive firmware)"));
    auto *e = new QVBoxLayout(eraseBox_);
    e->addWidget(hint(tr("Destroys ALL user data, usually including reallocated and spare areas; on SSDs it also "
                         "restores factory write performance. It cannot be stopped once started. ATA uses a temporary "
                         "password \"vwhdd\" that is removed automatically; NVMe Sanitize wipes every namespace "
                         "of the controller.")));
    eraseState_ = new QLabel;
    eraseState_->setWordWrap(true);
    e->addWidget(eraseState_);
    auto *eb = new QHBoxLayout;
    method_ = new QComboBox;
    method_->setMinimumWidth(300);
    connect(method_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this] {
        if (!busy_)
            updateState();
    });
    eraseBtn_ = new QPushButton(tr("Secure Erase..."));
    eraseBtn_->setObjectName(QStringLiteral("danger"));
    connect(eraseBtn_, &QPushButton::clicked, this, &AdvancedView::secureErase);
    busyBar_ = new QProgressBar;
    busyBar_->setRange(0, 0);
    busyBar_->setMaximumWidth(220);
    busyBar_->hide();
    elapsed_ = new QLabel;
    eb->addWidget(method_);
    eb->addWidget(eraseBtn_);
    eb->addWidget(busyBar_);
    eb->addWidget(elapsed_);
    eb->addStretch(1);
    e->addLayout(eb);
    lay->addWidget(eraseBox_);

    out_ = new QPlainTextEdit;
    out_->setReadOnly(true);
    out_->setFont(Theme::monoFont());
    out_->setPlaceholderText(tr("Tool output (hdparm / nvme / sg_sanitize)"));
    lay->addWidget(out_, 1);

    clock_ = new QTimer(this);
    connect(clock_, &QTimer::timeout, this, [this] {
        qint64 s = (QDateTime::currentMSecsSinceEpoch() - startMs_) / 1000;
        elapsed_->setText(tr("running %1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QChar('0'))
                              .arg(s % 60, 2, 10, QChar('0')));
    });
    updateState();
}

AdvancedView::~AdvancedView() {
    clearDevice();
}

void AdvancedView::clearDevice() {
    free(dev_.dev_path);
    free(dev_.dev_fs_name);
    free(dev_.model_str);
    free(dev_.serial_no);
    dev_ = DC_Dev{};
    haveDev_ = false;
}

void AdvancedView::setDevice(const DC_Dev *dev) {
    if (busy_)
        return;  // the device table is locked while a job runs
    clearDevice();
    if (dev) {
        dev_ = *dev;
        dev_.dev_path = dupOrNull(dev->dev_path);
        dev_.dev_fs_name = dupOrNull(dev->dev_fs_name);
        dev_.model_str = dupOrNull(dev->model_str);
        dev_.serial_no = dupOrNull(dev->serial_no);
        haveDev_ = true;
    }
    out_->clear();
    fillMethods();
    updateState();
}

void AdvancedView::fillMethods() {
    const QSignalBlocker block(method_);
    method_->clear();
    const DC_EraseMethod *m;
    int n = haveDev_ ? dc_dev_erase_methods(&dev_, &m) : 0;
    for (int i = 0; i < n; i++)
        method_->addItem(QString::fromUtf8(m[i].name));
    for (int i = 0; i < n; i++)
        method_->setItemData(i, QString::fromUtf8(m[i].help), Qt::ToolTipRole);
}

const DC_EraseMethod *AdvancedView::currentMethod() const {
    const DC_EraseMethod *m;
    int n = haveDev_ ? dc_dev_erase_methods(const_cast<DC_Dev *>(&dev_), &m) : 0;
    int i = method_->currentIndex();
    return i >= 0 && i < n ? &m[i] : nullptr;
}

void AdvancedView::setDemo() {
    clearDevice();
    haveDev_ = true;
    dev_.ata_capable = 1;
    dev_.dev_path = strdup("/nonexistent/sda");  // demo: identify must fail harmlessly
    dev_.dev_fs_name = strdup("sda");
    auto set = [this](int w, unsigned v) {
        dev_.identify[2 * w] = v & 0xff;
        dev_.identify[2 * w + 1] = v >> 8;
    };
    set(82, 0x60);
    set(85, 0x60);
    set(83, 1 << 3);
    set(86, 1 << 3);
    set(91, 254);
    set(128, 0x21 | 0x08);
    set(89, 60);
    set(90, 62);
    fillMethods();
    updateState();
    eraseState_->setText(tr("<span style='color:#ff9800'>Security is FROZEN by BIOS. Suspend and resume the PC "
                            "(or hot-replug the drive) and retry.</span><br>Estimated time: 120 min "
                            "(enhanced 124 min)"));
    out_->setPlainText(QStringLiteral("$ hdparm -W1 /dev/sda\n\n/dev/sda:\n setting drive write-caching to 1 (on)\n"
                                      " write-caching =  1 (on)\n"));
}

void AdvancedView::updateState() {
    bool ata = haveDev_ && dev_.ata_capable;
    settingsBox_->setEnabled(ata && !busy_);
    eraseBox_->setEnabled(ata);
    auto onoff = [this](int bit) {
        if (!(word(dev_, 82) & bit))
            return tr("unsupported");
        return word(dev_, 85) & bit ? tr("current: on") : tr("current: off");
    };
    auto level = [this](int bit, int w) {
        if (!(word(dev_, 83) & bit))
            return tr("unsupported");
        return word(dev_, 86) & bit ? tr("current: %1").arg(word(dev_, w) & 0xff) : tr("current: off");
    };
    apmCur_->setText(ata ? level(1 << 3, 91) : QString());
    aamCur_->setText(ata ? level(1 << 9, 94) : QString());
    wcacheCur_->setText(ata ? onoff(0x20) : QString());
    lookaheadCur_->setText(ata ? onoff(0x40) : QString());
    const QLabel *cur[] = {apmCur_, aamCur_, wcacheCur_, lookaheadCur_};
    for (int i = 0; i < 4; i++)
        applyBtns_[i]->setEnabled(cur[i]->text() != tr("unsupported"));
    const DC_EraseMethod *m = currentMethod();
    if (!m) {
        eraseBox_->setEnabled(false);
        eraseState_->setText(haveDev_ ? tr("Not available for this device (USB bridge without SAT, MMC, ...).")
                                      : tr("No device selected."));
        eraseBtn_->setEnabled(false);
        return;
    }
    eraseBox_->setEnabled(true);
    if (busy_)
        return;
    const char *blocker = dc_dev_erase_blocker(&dev_, m);
    int min = dc_dev_erase_minutes(&dev_, m);
    QString est = tr("Estimated time: %1").arg(min ? tr("%1 min").arg(min) : tr("unknown"));
    eraseState_->setText(blocker ? QStringLiteral("<span style='color:#ff9800'>%1</span><br>%2")
                                       .arg(QString::fromUtf8(blocker).toHtmlEscaped(), est)
                                 : tr("<span style='color:#4caf50'>Ready.</span> %1").arg(est));
    method_->setEnabled(true);
    eraseBtn_->setEnabled(!blocker);
}

void AdvancedView::apply(int setting, int value) {
    run(tr("Setting"), [setting, value](DC_Dev *d, char **out) {
        return dc_dev_ata_setting(d, static_cast<DC_AtaSetting>(setting), value, out);
    });
}

void AdvancedView::secureErase() {
    const DC_EraseMethod *m = currentMethod();
    if (!m)
        return;
    QString name = QString::fromUtf8(dev_.dev_fs_name);
    int min = dc_dev_erase_minutes(&dev_, m);
    bool allNs = !strcmp(dev_.transport, "nvme") && strstr(m->id, "sanitize");
    QString text = tr("<b>%6</b><br><b style='color:#f44336'>ALL DATA on %1</b> (%2, S/N %3) will be permanently "
                      "destroyed by the drive firmware.%7<br>It cannot be stopped once started. Estimated time: %4.<br>"
                      "Do not power off or suspend the PC.<br><br>Type <b>ERASE %5</b> to continue:")
                       .arg(QString::fromUtf8(dev_.dev_path),
                            QString::fromUtf8(dev_.model_str ? dev_.model_str : "?").toHtmlEscaped(),
                            QString::fromUtf8(dev_.serial_no ? dev_.serial_no : "?").toHtmlEscaped(),
                            min ? tr("%1 min").arg(min) : tr("unknown"), name)
                       .arg(QString::fromUtf8(m->name).toHtmlEscaped(),
                            allNs ? tr("<br><b style='color:#f44336'>Sanitize also erases EVERY OTHER namespace of "
                                       "this controller.</b>")
                                  : QString());
    bool ok = false;
    QString typed = QInputDialog::getText(this, QString::fromUtf8(m->name), text, QLineEdit::Normal, QString(), &ok);
    if (!ok)
        return;
    if (typed.trimmed() != QStringLiteral("ERASE ") + name) {
        QMessageBox::information(this, tr("Cancelled"), tr("Confirmation text did not match. Nothing was done."));
        return;
    }
    run(QString::fromUtf8(m->name), [m](DC_Dev *d, char **out) { return dc_dev_erase(d, m, out); });
}

void AdvancedView::run(const QString &what, std::function<int(DC_Dev *, char **)> job) {
    busy_ = true;
    emit busyChanged(true);
    settingsBox_->setEnabled(false);
    eraseBtn_->setEnabled(false);
    method_->setEnabled(false);
    busyBar_->show();
    startMs_ = QDateTime::currentMSecsSinceEpoch();
    clock_->start(1000);
    auto *res = new std::pair<int, char *>(-1, nullptr);
    QThread *t = QThread::create([this, job, res] { res->first = job(&dev_, &res->second); });
    connect(t, &QThread::finished, this, [this, t, res, what] {
        t->deleteLater();
        clock_->stop();
        busyBar_->hide();
        elapsed_->clear();
        QString text = QString::fromUtf8(res->second ? res->second : "");
        free(res->second);
        int ret = res->first;
        delete res;
        out_->setPlainText(text);
        busy_ = false;
        emit busyChanged(false);
        if (dev_.ata_capable)
            dc_dev_ata_identify(dev_.dev_path, dev_.identify);  // refresh "current" values
        updateState();
        if (ret)
            QMessageBox::warning(this, tr("%1 failed").arg(what), text);
        else if (what != tr("Setting"))
            QMessageBox::information(this, what, tr("%1 completed.").arg(what));
    });
    t->start();
}
