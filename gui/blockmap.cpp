#include <QPainter>
#include <QMouseEvent>
#include <QToolTip>

#include "blockmap.h"
#include "theme.h"

namespace {

const int kCell = 10;
const int kMargin = 12;

uint8_t worse(uint8_t a, uint8_t b) {
    if (a == DC_ScanClass_eNone)
        return b;
    if (b == DC_ScanClass_eNone)
        return a;
    return a > b ? a : b;
}

QString classLabel(uint8_t c) {
    switch (c) {
        case DC_ScanClass_e5ms: return QStringLiteral("< 5 ms");
        case DC_ScanClass_e20ms: return QStringLiteral("< 20 ms");
        case DC_ScanClass_e50ms: return QStringLiteral("< 50 ms");
        case DC_ScanClass_e150ms: return QStringLiteral("< 150 ms");
        case DC_ScanClass_e500ms: return QStringLiteral("< 500 ms");
        case DC_ScanClass_eSlow: return QStringLiteral(">= 500 ms");
        case DC_ScanClass_eError: return QStringLiteral("Error");
        default: return QStringLiteral("Not scanned");
    }
}

}  // namespace

BlockMap::BlockMap(QWidget *parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumSize(320, 240);
}

void BlockMap::setSnapshot(const ScanSnapshot &snap) {
    snap_ = snap;
    update();
}

BlockMap::Layout BlockMap::layout() const {
    Layout l;
    l.pitch = kCell + 2;
    int w = width() - 2 * kMargin;
    int h = height() - 2 * kMargin;
    l.cols = w / l.pitch > 0 ? w / l.pitch : 1;
    l.rows = h / l.pitch > 0 ? h / l.pitch : 1;
    l.x0 = kMargin + (w - l.cols * l.pitch) / 2;
    l.y0 = kMargin + (h - l.rows * l.pitch) / 2;
    return l;
}

void BlockMap::rangeOf(int i, const Layout &l, uint32_t &a, uint32_t &b) const {
    uint32_t n = static_cast<uint32_t>(snap_.cls.size());
    uint32_t d = static_cast<uint32_t>(l.cols * l.rows);
    a = static_cast<uint32_t>((uint64_t)i * n / d);
    b = static_cast<uint32_t>((uint64_t)(i + 1) * n / d);
    if (b <= a)
        b = a + 1;
    if (b > n)
        b = n;
}

int BlockMap::drawnIndexAt(const QPoint &p, const Layout &l) const {
    int dx = p.x() - l.x0, dy = p.y() - l.y0;
    if (dx < 0 || dy < 0 || dx % l.pitch >= kCell || dy % l.pitch >= kCell)
        return -1;
    int col = dx / l.pitch, row = dy / l.pitch;
    if (col >= l.cols || row >= l.rows)
        return -1;
    return row * l.cols + col;
}

void BlockMap::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(Theme::panelColor());
    p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);

    Layout l = layout();
    uint32_t n = static_cast<uint32_t>(snap_.cls.size());
    if (!snap_.valid || n == 0) {
        p.setPen(Theme::textColor());
        p.drawText(rect(), Qt::AlignCenter, tr("No scan data"));
        return;
    }

    int drawn = l.cols * l.rows;
    int curIdx = -1;
    if (snap_.end > snap_.start && snap_.curLba >= snap_.start && snap_.curLba < snap_.end) {
        uint64_t c = (snap_.curLba - snap_.start) * n / (snap_.end - snap_.start);
        curIdx = static_cast<int>(c * drawn / n);
    }

    const QColor untouched = Theme::scanClassColor(DC_ScanClass_eNone);
    for (int i = 0; i < drawn; i++) {
        uint32_t a, b;
        rangeOf(i, l, a, b);
        uint8_t c = DC_ScanClass_eNone;
        for (uint32_t k = a; k < b; k++)
            c = worse(c, snap_.cls[k]);
        int x = l.x0 + (i % l.cols) * l.pitch;
        int y = l.y0 + (i / l.cols) * l.pitch;
        QRectF r(x, y, kCell, kCell);
        p.setPen(Qt::NoPen);
        p.setBrush(c == DC_ScanClass_eNone ? untouched : Theme::scanClassColor(c));
        p.drawRoundedRect(r, 2, 2);
        if (c == DC_ScanClass_eError) {
            QPen pen(Theme::textColor(), 1.4);
            p.setPen(pen);
            p.drawLine(QPointF(x + 2.5, y + 2.5), QPointF(x + 7.5, y + 7.5));
            p.drawLine(QPointF(x + 7.5, y + 2.5), QPointF(x + 2.5, y + 7.5));
        }
    }

    if (hover_ >= 0 && hover_ < drawn) {
        int x = l.x0 + (hover_ % l.cols) * l.pitch;
        int y = l.y0 + (hover_ / l.cols) * l.pitch;
        p.setPen(QPen(Theme::textColor(), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(x - 0.5, y - 0.5, kCell + 1, kCell + 1), 2, 2);
    }
    if (curIdx >= 0 && curIdx < drawn) {
        int x = l.x0 + (curIdx % l.cols) * l.pitch;
        int y = l.y0 + (curIdx / l.cols) * l.pitch;
        p.setPen(QPen(Theme::accentColor(), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(x - 1, y - 1, kCell + 2, kCell + 2), 3, 3);
    }
}

void BlockMap::mouseMoveEvent(QMouseEvent *ev) {
    Layout l = layout();
    int idx = drawnIndexAt(ev->position().toPoint(), l);
    if (idx == hover_ && idx < 0)
        return;
    hover_ = idx;
    update();
    if (idx < 0 || !snap_.valid) {
        QToolTip::hideText();
        return;
    }
    uint32_t a, b;
    rangeOf(idx, l, a, b);
    uint8_t c = DC_ScanClass_eNone;
    uint32_t speed = 0;
    for (uint32_t k = a; k < b; k++) {
        c = worse(c, snap_.cls[k]);
        if (snap_.speed[k] > speed)
            speed = snap_.speed[k];
    }
    uint64_t span = snap_.end - snap_.start;
    uint64_t lbaA = snap_.start + span * a / snap_.cls.size();
    uint64_t lbaB = snap_.start + span * b / snap_.cls.size();
    if (lbaB > lbaA)
        lbaB--;
    QString text = tr("LBA %1 - %2\n%3\nSpeed: %4 MB/s")
        .arg(lbaA).arg(lbaB).arg(classLabel(c))
        .arg(speed ? QString::number(speed / 1024.0, 'f', 1) : QStringLiteral("-"));
    QToolTip::showText(ev->globalPosition().toPoint(), text, this);
}

void BlockMap::leaveEvent(QEvent *) {
    hover_ = -1;
    QToolTip::hideText();
    update();
}
