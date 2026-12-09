#include <cstdlib>
#include <cstring>
#include <QCheckBox>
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
#include <QSpinBox>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include "advancedview.h"
#include "theme.h"

extern "C" {
#include "ata_settings.h"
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

    eraseBox_ = new QGroupBox(tr("Secure Erase (ATA SECURITY ERASE UNIT)"));
    auto *e = new QVBoxLayout(eraseBox_);
    e->addWidget(hint(tr("The drive firmware overwrites ALL user data, usually including reallocated sectors; "
                         "on SSDs it restores factory write performance. It cannot be stopped once started. "
                         "A temporary password \"vwhdd\" is set and removed automatically.")));
    eraseState_ = new QLabel;
    eraseState_->setWordWrap(true);
    e->addWidget(eraseState_);
    auto *eb = new QHBoxLayout;
    enhanced_ = new QCheckBox(tr("Enhanced erase"));
    eraseBtn_ = new QPushButton(tr("Secure Erase..."));
    eraseBtn_->setObjectName(QStringLiteral("danger"));
    connect(eraseBtn_, &QPushButton::clicked, this, &AdvancedView::secureErase);
    busyBar_ = new QProgressBar;
    busyBar_->setRange(0, 0);
    busyBar_->setMaximumWidth(220);
    busyBar_->hide();
    elapsed_ = new QLabel;
    eb->addWidget(enhanced_);
    eb->addWidget(eraseBtn_);
    eb->addWidget(busyBar_);
    eb->addWidget(elapsed_);
    eb->addStretch(1);
    e->addLayout(eb);
    lay->addWidget(eraseBox_);

    out_ = new QPlainTextEdit;
    out_->setReadOnly(true);
    out_->setFont(Theme::monoFont());
    out_->setPlaceholderText(tr("hdparm output"));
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
    updateState();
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
    if (!ata) {
        eraseState_->setText(haveDev_ ? tr("ATA-only features: not available for this device (NVMe/SAS/USB "
                                           "bridges without SAT).")
                                      : tr("No device selected."));
        enhanced_->setEnabled(false);
        eraseBtn_->setEnabled(false);
        return;
    }
    if (busy_)
        return;
    const char *blocker = dc_dev_secure_erase_blocker(&dev_);
    int n = dc_dev_secure_erase_minutes(&dev_, 0), en = dc_dev_secure_erase_minutes(&dev_, 1);
    bool enhOk = word(dev_, 128) & 0x20;
    QString est = tr("Estimated time: %1").arg(n ? tr("%1 min").arg(n) : tr("unknown"));
    if (enhOk)
        est += tr(" (enhanced %1)").arg(en ? tr("%1 min").arg(en) : tr("unknown"));
    eraseState_->setText(blocker ? QStringLiteral("<span style='color:#ff9800'>%1</span><br>%2")
                                       .arg(QString::fromUtf8(blocker).toHtmlEscaped(), est)
                                 : tr("<span style='color:#4caf50'>Ready.</span> %1").arg(est));
    enhanced_->setEnabled(!blocker && enhOk);
    if (!enhOk)
        enhanced_->setChecked(false);
    eraseBtn_->setEnabled(!blocker);
}

void AdvancedView::apply(int setting, int value) {
    run(tr("Setting"), [setting, value](DC_Dev *d, char **out) {
        return dc_dev_ata_setting(d, static_cast<DC_AtaSetting>(setting), value, out);
    });
}

void AdvancedView::secureErase() {
    bool enh = enhanced_->isChecked();
    QString name = QString::fromUtf8(dev_.dev_fs_name);
    int min = dc_dev_secure_erase_minutes(&dev_, enh);
    QString text = tr("<b style='color:#f44336'>ALL DATA on %1</b> (%2, S/N %3) will be permanently destroyed by "
                      "the drive firmware.<br>It cannot be stopped once started. Estimated time: %4.<br>"
                      "Do not power off or suspend the PC.<br><br>Type <b>ERASE %5</b> to continue:")
                       .arg(QString::fromUtf8(dev_.dev_path),
                            QString::fromUtf8(dev_.model_str ? dev_.model_str : "?").toHtmlEscaped(),
                            QString::fromUtf8(dev_.serial_no ? dev_.serial_no : "?").toHtmlEscaped(),
                            min ? tr("%1 min").arg(min) : tr("unknown"), name);
    bool ok = false;
    QString typed = QInputDialog::getText(this, tr("Secure Erase"), text, QLineEdit::Normal, QString(), &ok);
    if (!ok)
        return;
    if (typed.trimmed() != QStringLiteral("ERASE ") + name) {
        QMessageBox::information(this, tr("Cancelled"), tr("Confirmation text did not match. Nothing was done."));
        return;
    }
    run(tr("Secure Erase"), [enh](DC_Dev *d, char **out) { return dc_dev_secure_erase(d, enh, out); });
}

void AdvancedView::run(const QString &what, std::function<int(DC_Dev *, char **)> job) {
    busy_ = true;
    emit busyChanged(true);
    settingsBox_->setEnabled(false);
    eraseBtn_->setEnabled(false);
    enhanced_->setEnabled(false);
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
        else if (what == tr("Secure Erase"))
            QMessageBox::information(this, what, tr("Secure Erase completed."));
    });
    t->start();
}
