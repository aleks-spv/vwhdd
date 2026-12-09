#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "selftestview.h"
#include "theme.h"

namespace {

// Demo data: running ATA extended test at 37% remaining, five log rows, one failed.
const char kDemoJson[] = R"({
"ata_smart_data":{"self_test":{"status":{"value":247,"string":"Self-test routine in progress","remaining_percent":37},"polling_minutes":{"short":2,"extended":85,"conveyance":5}},"capabilities":{"self_tests_supported":true,"conveyance_self_test_supported":true}},
"ata_smart_self_test_log":{"standard":{"table":[
{"type":{"value":2,"string":"Extended offline"},"status":{"value":247,"string":"Self-test routine in progress","passed":true,"remaining_percent":37},"lifetime_hours":1234},
{"type":{"value":1,"string":"Short offline"},"status":{"value":0,"string":"Completed without error","passed":true},"lifetime_hours":1230},
{"type":{"value":2,"string":"Extended offline"},"status":{"value":25,"string":"Completed: read failure","passed":false},"lifetime_hours":1100,"lba":123456789},
{"type":{"value":1,"string":"Short offline"},"status":{"value":0,"string":"Completed without error","passed":true},"lifetime_hours":1000},
{"type":{"value":1,"string":"Short offline"},"status":{"value":0,"string":"Completed without error","passed":true},"lifetime_hours":900}
]}}})";

QJsonObject parseObject(const QByteArray &out) {
    QJsonDocument doc = QJsonDocument::fromJson(out);
    return doc.isObject() ? doc.object() : QJsonObject();
}

// Maps ATA type strings ("Extended offline") to the keys used in polling_minutes.
QString typeKey(const QString &s) {
    if (s.contains(QStringLiteral("Short"), Qt::CaseInsensitive))
        return QStringLiteral("short");
    if (s.contains(QStringLiteral("Extended"), Qt::CaseInsensitive))
        return QStringLiteral("extended");
    if (s.contains(QStringLiteral("Conveyance"), Qt::CaseInsensitive))
        return QStringLiteral("conveyance");
    return QString();
}

void addRow(QTableWidget *t, const QStringList &cells, const QColor &fg) {
    int r = t->rowCount();
    t->insertRow(r);
    for (int c = 0; c < cells.size(); c++) {
        auto *it = new QTableWidgetItem(cells[c]);
        if (fg.isValid())
            it->setForeground(fg);
        t->setItem(r, c, it);
    }
}

}  // namespace

SelfTestView::SelfTestView(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);

    auto *card = new QWidget;
    card->setObjectName(QStringLiteral("selfTestCard"));
    card->setStyleSheet(QStringLiteral("#selfTestCard { background: #252836; border-radius: 8px; }"));
    auto *cardLay = new QVBoxLayout(card);
    cardLay->setContentsMargins(14, 10, 14, 10);

    auto *row = new QHBoxLayout;
    status_ = new QLabel;
    status_->setWordWrap(true);
    row->addWidget(status_, 1);
    shortBtn_ = new QPushButton(tr("Short"));
    shortBtn_->setObjectName(QStringLiteral("primary"));
    extBtn_ = new QPushButton(tr("Extended"));
    convBtn_ = new QPushButton(tr("Conveyance"));
    abortBtn_ = new QPushButton(tr("Abort"));
    for (QPushButton *b : {shortBtn_, extBtn_, convBtn_, abortBtn_}) {
        b->setFixedHeight(36);
        row->addWidget(b, 0, Qt::AlignTop);
    }
    cardLay->addLayout(row);

    progress_ = new QProgressBar;
    progress_->setRange(0, 100);
    cardLay->addWidget(progress_);
    root->addWidget(card);

    table_ = new QTableWidget(0, 6);
    table_->setHorizontalHeaderLabels({tr("#"), tr("Type"), tr("Status"), tr("Remaining %"),
                                       tr("Lifetime hours"), tr("First error LBA")});
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setAlternatingRowColors(true);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table_->setFont(Theme::monoFont());
    root->addWidget(table_, 1);

    poll_ = new QTimer(this);
    poll_->setInterval(5000);
    connect(poll_, &QTimer::timeout, this, &SelfTestView::pollStatus);

    connect(shortBtn_, &QPushButton::clicked, this, [this] { startTest(QStringLiteral("short")); });
    connect(extBtn_, &QPushButton::clicked, this, [this] { startTest(QStringLiteral("extended")); });
    connect(convBtn_, &QPushButton::clicked, this, [this] { startTest(QStringLiteral("conveyance")); });
    connect(abortBtn_, &QPushButton::clicked, this, &SelfTestView::abortTest);

    refreshControls();
}

SelfTestView::~SelfTestView() {
    dropProcess(&query_);
    dropProcess(&action_);
}

void SelfTestView::setDevice(const QString &devPath) {
    dropProcess(&query_);
    dropProcess(&action_);
    stopPolling();
    dev_ = devPath;
    kind_ = Kind::Unknown;
    running_ = false;
    selfTests_ = true;
    conveyanceSupported_ = false;
    percent_ = 0;
    type_.clear();
    notice_.clear();
    polling_ = QJsonObject();
    table_->setRowCount(0);
    if (dev_.isEmpty()) {
        refreshControls();
        return;
    }
    requestStatus();
    refreshControls();
}

void SelfTestView::setDemo() {
    dropProcess(&query_);
    dropProcess(&action_);
    stopPolling();
    dev_.clear();
    notice_.clear();
    const QJsonObject demo = parseObject(QByteArray(kDemoJson));
    applyAtaStatus(demo.value(QStringLiteral("ata_smart_data")).toObject());
    renderAtaLog(demo.value(QStringLiteral("ata_smart_self_test_log")).toObject());
    refreshControls();
}

void SelfTestView::pollStatus() {
    if (query_)
        return;
    if (kind_ == Kind::Nvme)
        refreshLog();  // NVMe reports the running test in the log output only
    else
        requestStatus();
}

void SelfTestView::runSmartctl(QProcess **slot, const QStringList &args, const DoneFn &done) {
    if (dev_.isEmpty())
        return;
    dropProcess(slot);
    QString exe = QStandardPaths::findExecutable(QStringLiteral("smartctl"),
                                                 {QStringLiteral("/usr/sbin"), QStringLiteral("/sbin")});
    if (exe.isEmpty()) {
        notice_ = tr("smartctl not found (install smartmontools)");
        refreshControls();
        return;
    }

    QProcess *proc = new QProcess(this);
    *slot = proc;
    connect(proc, &QProcess::errorOccurred, this, [this, slot, proc](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        proc->disconnect(this);
        if (*slot == proc)
            *slot = nullptr;
        proc->deleteLater();
        notice_ = tr("smartctl not found (install smartmontools)");
        refreshControls();
    });
    connect(proc, &QProcess::finished, this, [slot, proc, done](int code, QProcess::ExitStatus) {
        if (*slot == proc)
            *slot = nullptr;
        QByteArray out = proc->readAllStandardOutput();
        proc->deleteLater();
        done(out, code);
    });
    proc->start(exe, args);
}

void SelfTestView::dropProcess(QProcess **slot) {
    if (!*slot)
        return;
    (*slot)->disconnect(this);
    (*slot)->kill();
    (*slot)->deleteLater();
    *slot = nullptr;
}

void SelfTestView::requestStatus() {
    notice_.clear();
    runSmartctl(&query_, {QStringLiteral("-j"), QStringLiteral("-c"), dev_},
                [this](const QByteArray &out, int) {
        QJsonObject ata = parseObject(out).value(QStringLiteral("ata_smart_data")).toObject();
        if (ata.contains(QStringLiteral("self_test"))) {
            applyAtaStatus(ata);
            if (running_) {
                startPolling();
                if (type_.isEmpty())
                    refreshLog();  // type is only in the log, needed for the time estimate
            } else {
                stopPolling();
                refreshLog();
            }
        } else {
            refreshLog();  // NVMe or unknown: the log output decides
        }
        refreshControls();
    });
}

void SelfTestView::refreshLog() {
    runSmartctl(&query_, {QStringLiteral("-j"), QStringLiteral("-l"), QStringLiteral("selftest"), dev_},
                [this](const QByteArray &out, int) {
        QJsonObject o = parseObject(out);
        QJsonObject nvme = o.value(QStringLiteral("nvme_self_test_log")).toObject();
        QJsonObject ata = o.value(QStringLiteral("ata_smart_self_test_log")).toObject();
        if (nvme.contains(QStringLiteral("current_self_test_operation"))) {
            kind_ = Kind::Nvme;
            applyNvme(nvme);
            renderNvmeLog(nvme);
            if (running_)
                startPolling();
            else
                stopPolling();
        } else if (ata.contains(QStringLiteral("standard"))) {
            kind_ = Kind::Ata;
            renderAtaLog(ata);
        } else {
            kind_ = Kind::Other;
            running_ = false;
            stopPolling();
            table_->setRowCount(0);
            QStringList msgs;
            for (const QJsonValue &v : o.value(QStringLiteral("smartctl")).toObject()
                                          .value(QStringLiteral("messages")).toArray())
                msgs << v.toObject().value(QStringLiteral("string")).toString();
            notice_ = tr("Self-tests not reported for this device");
            if (!msgs.isEmpty())
                notice_ += QStringLiteral(": ") + msgs.join(QStringLiteral("; "));
        }
        refreshControls();
    });
}

void SelfTestView::startTest(const QString &type) {
    if (dev_.isEmpty())
        return;
    if (type == QLatin1String("extended")) {
        int mins = polling_.value(QStringLiteral("extended")).toInt();
        QString est = mins > 0 ? tr("about %1 min").arg(mins) : tr("unknown");
        if (QMessageBox::question(this, tr("Extended self-test"),
                                  tr("Start extended self-test on %1?\nEstimated time: %2.").arg(dev_, est),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
    }
    runSmartctl(&action_, {QStringLiteral("-t"), type, dev_}, [this, type](const QByteArray &out, int code) {
        if (code != 0) {
            QString msg = QString::fromLocal8Bit(out).trimmed();
            int nl = msg.lastIndexOf(QLatin1Char('\n'));
            if (nl >= 0)
                msg = msg.mid(nl + 1).trimmed();
            notice_ = msg.isEmpty() ? tr("smartctl failed (exit %1)").arg(code) : msg;
            refreshControls();
            return;
        }
        running_ = true;
        type_ = type;
        percent_ = 0;
        requestStatus();
    });
}

void SelfTestView::abortTest() {
    runSmartctl(&action_, {QStringLiteral("-X"), dev_}, [this](const QByteArray &out, int code) {
        if (code != 0) {
            QString msg = QString::fromLocal8Bit(out).trimmed();
            int nl = msg.lastIndexOf(QLatin1Char('\n'));
            if (nl >= 0)
                msg = msg.mid(nl + 1).trimmed();
            notice_ = msg.isEmpty() ? tr("smartctl failed (exit %1)").arg(code) : msg;
            refreshControls();
            return;
        }
        requestStatus();
    });
}

void SelfTestView::startPolling() {
    if (!poll_->isActive())
        poll_->start();
}

void SelfTestView::stopPolling() {
    poll_->stop();
}

// status.value high nibble 0xF means a test is running; remaining_percent is then present.
void SelfTestView::applyAtaStatus(const QJsonObject &ata) {
    kind_ = Kind::Ata;
    QJsonObject st = ata.value(QStringLiteral("self_test")).toObject();
    QJsonObject caps = ata.value(QStringLiteral("capabilities")).toObject();
    QJsonObject stat = st.value(QStringLiteral("status")).toObject();
    polling_ = st.value(QStringLiteral("polling_minutes")).toObject();
    conveyanceSupported_ = caps.value(QStringLiteral("conveyance_self_test_supported")).toBool();
    selfTests_ = caps.value(QStringLiteral("self_tests_supported")).toBool(true);
    if (!selfTests_)
        notice_ = tr("Self-tests not supported by this device");
    running_ = (stat.value(QStringLiteral("value")).toInt() >> 4) == 0xF && stat.contains(QStringLiteral("remaining_percent"));
    percent_ = running_ ? 100 - stat.value(QStringLiteral("remaining_percent")).toInt() : 0;
    if (!running_)
        type_.clear();
}

// current_self_test_operation: 0 none, 1 short, 2 extended.
void SelfTestView::applyNvme(const QJsonObject &nvme) {
    kind_ = Kind::Nvme;
    selfTests_ = true;
    conveyanceSupported_ = false;
    int op = nvme.value(QStringLiteral("current_self_test_operation")).toObject()
                 .value(QStringLiteral("value")).toInt();
    running_ = op != 0;
    percent_ = running_ ? nvme.value(QStringLiteral("current_self_test_completion_percent")).toInt() : 0;
    type_ = op == 1 ? QStringLiteral("short") : op == 2 ? QStringLiteral("extended") : QString();
}

void SelfTestView::renderAtaLog(const QJsonObject &log) {
    table_->setRowCount(0);
    QJsonArray arr = log.value(QStringLiteral("standard")).toObject().value(QStringLiteral("table")).toArray();
    for (int i = 0; i < arr.size(); i++) {
        QJsonObject e = arr.at(i).toObject();
        QJsonObject st = e.value(QStringLiteral("status")).toObject();
        QString type = e.value(QStringLiteral("type")).toObject().value(QStringLiteral("string")).toString();
        bool inProgress = (st.value(QStringLiteral("value")).toInt() >> 4) == 0xF;
        if (inProgress && type_.isEmpty())
            type_ = typeKey(type);
        QColor fg;
        if (!inProgress && st.contains(QStringLiteral("passed")))
            fg = st.value(QStringLiteral("passed")).toBool() ? QColor(QStringLiteral("#4caf50"))
                                                             : QColor(QStringLiteral("#f44336"));
        QString remain = st.contains(QStringLiteral("remaining_percent"))
            ? QString::number(st.value(QStringLiteral("remaining_percent")).toInt()) : QStringLiteral("-");
        QString lba = e.contains(QStringLiteral("lba"))
            ? QString::number(static_cast<qint64>(e.value(QStringLiteral("lba")).toDouble())) : QStringLiteral("-");
        addRow(table_, {QString::number(i + 1), type, st.value(QStringLiteral("string")).toString(), remain,
                        QString::number(e.value(QStringLiteral("lifetime_hours")).toInt()), lba}, fg);
    }
}

// self_test_result value: 0 passed, 0xF in progress, anything else failed.
void SelfTestView::renderNvmeLog(const QJsonObject &nvme) {
    table_->setRowCount(0);
    QJsonArray arr = nvme.value(QStringLiteral("table")).toArray();
    for (int i = 0; i < arr.size(); i++) {
        QJsonObject e = arr.at(i).toObject();
        QJsonObject res = e.value(QStringLiteral("self_test_result")).toObject();
        int v = res.value(QStringLiteral("value")).toInt();
        bool failed = v != 0 && v != 0xF;
        QColor fg;
        if (v == 0)
            fg = QColor(QStringLiteral("#4caf50"));
        else if (failed)
            fg = QColor(QStringLiteral("#f44336"));
        QString lba = failed && e.contains(QStringLiteral("lba"))
            ? QString::number(static_cast<qint64>(e.value(QStringLiteral("lba")).toDouble())) : QStringLiteral("-");
        addRow(table_, {QString::number(i + 1),
                        e.value(QStringLiteral("self_test_code")).toObject().value(QStringLiteral("string")).toString(),
                        res.value(QStringLiteral("string")).toString(), QStringLiteral("-"),
                        QString::number(e.value(QStringLiteral("power_on_hours")).toInt()), lba}, fg);
    }
}

void SelfTestView::refreshControls() {
    bool canStart = !dev_.isEmpty() && !running_ && (kind_ == Kind::Nvme || (kind_ == Kind::Ata && selfTests_));
    shortBtn_->setEnabled(canStart);
    extBtn_->setEnabled(canStart);
    convBtn_->setVisible(kind_ == Kind::Ata && conveyanceSupported_);
    convBtn_->setEnabled(canStart);
    abortBtn_->setEnabled(running_);
    progress_->setValue(running_ ? percent_ : 0);

    QString text;
    bool warn = false;
    if (running_) {
        QString name = type_ == QLatin1String("short") ? tr("Short")
                     : type_ == QLatin1String("extended") ? tr("Extended")
                     : type_ == QLatin1String("conveyance") ? tr("Conveyance")
                     : tr("Self-test");
        int mins = polling_.value(type_).toInt();
        text = mins > 0 ? tr("%1 test running: %2% done, about %3 min total").arg(name).arg(percent_).arg(mins)
                        : tr("%1 test running: %2% done").arg(name).arg(percent_);
    } else if (!notice_.isEmpty()) {
        text = notice_;
        warn = true;
    } else if (kind_ == Kind::Unknown) {
        text = dev_.isEmpty() ? QString() : tr("Reading self-test state...");
    } else {
        text = tr("No self-test running");
    }
    status_->setText(text);
    status_->setStyleSheet(warn ? QStringLiteral("color: #ffcc80;") : QString());
}
