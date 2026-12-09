#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTime>
#include <QVBoxLayout>

#include "smartview.h"
#include "theme.h"

namespace {

// ATA attributes whose raw value signals media trouble
const int kWatchedIds[] = {5, 10, 184, 187, 188, 196, 197, 198, 199};

bool isWatched(int id) {
    for (int w : kWatchedIds)
        if (w == id)
            return true;
    return false;
}

QString compact(const QJsonValue &v) {
    if (v.isObject())
        return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
    if (v.isArray())
        return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
    if (v.isBool())
        return v.toBool() ? QStringLiteral("yes") : QStringLiteral("no");
    if (v.isDouble())
        return QString::number(v.toDouble(), 'f', v.toDouble() == static_cast<qint64>(v.toDouble()) ? 0 : 2);
    return v.toString();
}

}  // namespace

SmartView::SmartView(QWidget *parent) : QWidget(parent) {
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);

    auto *top = new QHBoxLayout;
    auto *card = new QWidget;
    card->setObjectName(QStringLiteral("smartCard"));
    card->setStyleSheet(QStringLiteral("#smartCard { background: #252836; border-radius: 8px; }"));
    auto *cardLay = new QHBoxLayout(card);
    cardLay->setContentsMargins(14, 10, 14, 10);
    info_ = new QLabel;
    info_->setTextFormat(Qt::RichText);
    info_->setWordWrap(true);
    cardLay->addWidget(info_, 1);
    badge_ = new QLabel;
    badge_->setAlignment(Qt::AlignCenter);
    badge_->setMinimumWidth(150);
    badge_->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: bold; border-radius: 8px; padding: 10px;"));
    badge_->hide();
    cardLay->addWidget(badge_);
    top->addWidget(card, 1);

    auto *refreshBtn = new QPushButton(tr("Refresh"));
    refreshBtn->setFixedHeight(36);
    connect(refreshBtn, &QPushButton::clicked, this, &SmartView::refresh);
    top->addWidget(refreshBtn, 0, Qt::AlignTop);
    root->addLayout(top);

    status_ = new QLabel;
    status_->setObjectName(QStringLiteral("muted"));
    root->addWidget(status_);

    table_ = new QTableWidget(0, 6);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setAlternatingRowColors(true);
    table_->verticalHeader()->hide();
    table_->setFont(Theme::monoFont());
    root->addWidget(table_, 1);
}

void SmartView::setDevice(const QString &devPath) {
    dev_ = devPath;
    if (dev_.isEmpty()) {
        info_->clear();
        badge_->hide();
        table_->setRowCount(0);
        status_->clear();
        return;
    }
    refresh();
}

void SmartView::showMessage(const QString &text, bool warn) {
    status_->setText(text);
    status_->setStyleSheet(warn ? QStringLiteral("color: #ffcc80;") : QString());
}

void SmartView::refresh() {
    if (dev_.isEmpty())
        return;
    QString exe = QStandardPaths::findExecutable(QStringLiteral("smartctl"),
                                                 {QStringLiteral("/usr/sbin"), QStringLiteral("/sbin")});
    if (exe.isEmpty()) {
        showMessage(tr("smartctl not found. Install smartmontools to read SMART data."), true);
        return;
    }
    if (proc_) {
        proc_->disconnect(this);
        proc_->kill();
        proc_->deleteLater();
    }
    proc_ = new QProcess(this);
    showMessage(tr("Reading SMART data from %1 ...").arg(dev_), false);

    QProcess *proc = proc_;
    connect(proc, &QProcess::finished, this, [this, proc](int code, QProcess::ExitStatus) {
        if (proc != proc_)
            return;
        QByteArray out = proc->readAllStandardOutput();
        QString err = QString::fromLocal8Bit(proc->readAllStandardError()).trimmed();
        proc->deleteLater();
        proc_ = nullptr;

        QJsonParseError perr;
        QJsonDocument doc = QJsonDocument::fromJson(out, &perr);
        if (!doc.isObject()) {
            showMessage(tr("smartctl gave no SMART data (exit %1)%2")
                            .arg(code)
                            .arg(err.isEmpty() ? QString() : QStringLiteral(": ") + err),
                        true);
            return;
        }
        QJsonObject o = doc.object();
        renderHeader(o);
        renderTable(o);
        showMessage(tr("Updated %1").arg(QTime::currentTime().toString(QStringLiteral("HH:mm:ss"))), false);
    });
    proc->start(exe, {QStringLiteral("-j"), QStringLiteral("-a"), dev_});
}

void SmartView::renderHeader(const QJsonObject &o) {
    QString rot;
    int rpm = o.value(QStringLiteral("rotation_rate")).toInt(-1);
    if (rpm > 0)
        rot = QStringLiteral("%1 RPM").arg(rpm);
    else
        rot = QStringLiteral("Solid state");
    qint64 bytes = static_cast<qint64>(o.value(QStringLiteral("user_capacity")).toObject().value(QStringLiteral("bytes")).toDouble());
    QString cap = bytes > 0 ? QStringLiteral("%1 GB").arg(QString::number(bytes / 1e9, 'f', 1)) : QStringLiteral("-");
    QString temp = o.value(QStringLiteral("temperature")).toObject().contains(QStringLiteral("current"))
        ? QStringLiteral("%1 °C").arg(o.value(QStringLiteral("temperature")).toObject().value(QStringLiteral("current")).toInt())
        : QStringLiteral("-");
    QString hours = o.value(QStringLiteral("power_on_time")).toObject().contains(QStringLiteral("hours"))
        ? QString::number(o.value(QStringLiteral("power_on_time")).toObject().value(QStringLiteral("hours")).toInt())
        : QStringLiteral("-");

    auto row = [](const QString &k, const QString &v) {
        return QStringLiteral("<tr><td style='color:#8a919c;padding-right:14px'>%1</td>"
                              "<td style='color:#e0e0e0'><b>%2</b></td></tr>").arg(k, v.toHtmlEscaped());
    };
    info_->setText(QStringLiteral("<table cellspacing='2'>") +
        row(tr("Model"), o.value(QStringLiteral("model_name")).toString(QStringLiteral("-"))) +
        row(tr("Serial"), o.value(QStringLiteral("serial_number")).toString(QStringLiteral("-"))) +
        row(tr("Firmware"), o.value(QStringLiteral("firmware_version")).toString(QStringLiteral("-"))) +
        row(tr("Capacity"), cap) +
        row(tr("Type"), rot) +
        row(tr("Power-on hours"), hours) +
        row(tr("Temperature"), temp) +
        QStringLiteral("</table>"));

    QJsonValue st = o.value(QStringLiteral("smart_status"));
    badge_->show();
    if (st.isObject() && st.toObject().contains(QStringLiteral("passed"))) {
        bool ok = st.toObject().value(QStringLiteral("passed")).toBool();
        badge_->setText(ok ? tr("PASSED") : tr("FAILED"));
        badge_->setStyleSheet(QStringLiteral(
            "font-size: 20px; font-weight: bold; border-radius: 8px; padding: 10px; color: #1e1e2e; background: %1;")
            .arg(ok ? QStringLiteral("#4caf50") : QStringLiteral("#f44336")));
    } else {
        badge_->setText(tr("N/A"));
        badge_->setStyleSheet(QStringLiteral(
            "font-size: 20px; font-weight: bold; border-radius: 8px; padding: 10px; color: #e0e0e0; background: #2b2f3a;"));
    }
}

void SmartView::renderTable(const QJsonObject &o) {
    table_->setRowCount(0);
    auto addRow = [this](const QStringList &cells, const QColor &fg, const QColor &bg) {
        int r = table_->rowCount();
        table_->insertRow(r);
        for (int c = 0; c < cells.size(); c++) {
            auto *it = new QTableWidgetItem(cells[c]);
            if (cells.size() == 6 && c >= 2 && c <= 4)
                it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            if (fg.isValid())
                it->setForeground(fg);
            if (bg.isValid())
                it->setBackground(bg);
            table_->setItem(r, c, it);
        }
    };
    auto kv = [&addRow](const QString &k, const QString &v, const QColor &fg, const QColor &bg) {
        addRow({k, v}, fg, bg);
    };
    const QColor orange(QStringLiteral("#ff9800"));
    const QColor red(QStringLiteral("#f44336"));
    auto tint = [](const QColor &c) { QColor t = c; t.setAlpha(45); return t; };

    if (o.contains(QStringLiteral("ata_smart_attributes"))) {
        table_->setColumnCount(6);
        table_->setHorizontalHeaderLabels({tr("ID"), tr("Attribute"), tr("Value"), tr("Worst"), tr("Thresh"), tr("Raw")});
        table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        QJsonArray arr = o.value(QStringLiteral("ata_smart_attributes")).toObject().value(QStringLiteral("table")).toArray();
        for (const QJsonValue &v : arr) {
            QJsonObject a = v.toObject();
            int id = a.value(QStringLiteral("id")).toInt();
            int value = a.value(QStringLiteral("value")).toInt();
            int thresh = a.value(QStringLiteral("thresh")).toInt();
            QJsonObject raw = a.value(QStringLiteral("raw")).toObject();
            QColor fg, bg;
            if (isWatched(id) && raw.value(QStringLiteral("value")).toDouble() > 0) {
                QColor c = value <= thresh ? red : orange;
                fg = c;
                bg = tint(c);
            }
            addRow({QString::number(id), a.value(QStringLiteral("name")).toString(),
                    QString::number(value), QString::number(a.value(QStringLiteral("worst")).toInt()),
                    QString::number(thresh), raw.value(QStringLiteral("string")).toString()}, fg, bg);
        }
        return;
    }

    table_->setColumnCount(2);
    table_->setHorizontalHeaderLabels({tr("Parameter"), tr("Value")});
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);

    if (o.contains(QStringLiteral("nvme_smart_health_information_log"))) {
        QJsonObject log = o.value(QStringLiteral("nvme_smart_health_information_log")).toObject();
        for (auto it = log.constBegin(); it != log.constEnd(); ++it) {
            const QString k = it.key();
            double v = it.value().toDouble();
            QColor fg, bg;
            if (k == QLatin1String("critical_warning") && v > 0) {
                fg = red;
            } else if (k == QLatin1String("media_errors") && v > 0) {
                fg = red;
            } else if (k == QLatin1String("num_err_log_entries") && v > 0) {
                fg = orange;
            } else if (k == QLatin1String("percentage_used") && v >= 90) {
                fg = red;
            }
            if (fg.isValid())
                bg = tint(fg);
            kv(k, compact(it.value()), fg, bg);
        }
        return;
    }

    if (o.contains(QStringLiteral("scsi_grown_defect_list"))) {
        int defects = o.value(QStringLiteral("scsi_grown_defect_list")).toInt();
        kv(tr("Grown defects"), QString::number(defects), defects > 0 ? orange : QColor(), defects > 0 ? tint(orange) : QColor());
    }
    QJsonObject ec = o.value(QStringLiteral("scsi_error_counter_log")).toObject();
    for (const char *side : {"read", "write"}) {
        QJsonObject s = ec.value(QLatin1String(side)).toObject();
        if (!s.contains(QStringLiteral("total_uncorrected_errors")))
            continue;
        int n = s.value(QStringLiteral("total_uncorrected_errors")).toInt();
        QString label = QLatin1String(side) == QLatin1String("read") ? tr("Read uncorrected errors")
                                                                     : tr("Write uncorrected errors");
        kv(label, QString::number(n), n > 0 ? orange : QColor(), n > 0 ? tint(orange) : QColor());
    }
    if (table_->rowCount() == 0)
        kv(tr("No attribute table"), tr("Device reports no ATA, NVMe or SCSI SMART data"), QColor(), QColor());
}
