#include <QPainter>
#include <QPainterPath>

#include <cmath>

#include "speedgraph.h"
#include "theme.h"

namespace {

// Smallest "nice" step (1/2/5 x 10^n) that gives at most ~5 ticks up to maxv.
double niceStep(double maxv) {
    static const double mults[] = {1, 2, 5, 10};
    double raw = maxv / 5.0;
    double mag = std::pow(10.0, std::floor(std::log10(raw > 0 ? raw : 1)));
    for (double m : mults)
        if (m * mag >= raw)
            return m * mag;
    return 10 * mag;
}

const int kLeft = 58, kRight = 14, kTop = 12, kBottom = 26;

}  // namespace

SpeedGraph::SpeedGraph(QWidget *parent) : QWidget(parent) {
    setMinimumHeight(130);
}

void SpeedGraph::setSnapshot(const ScanSnapshot &snap) {
    snap_ = snap;
    update();
}

void SpeedGraph::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.fillRect(rect(), Theme::panelColor());

    QRectF plot(kLeft, kTop, width() - kLeft - kRight, height() - kTop - kBottom);
    if (plot.width() < 10 || plot.height() < 10)
        return;

    // Bin speeds into one sample per pixel column (mean of non-zero cells).
    const int cols = static_cast<int>(plot.width());
    const int n = snap_.speed.size();
    QVector<double> binSum(cols, 0), binCnt(cols, 0);
    double maxSpeed = 0;
    for (int k = 0; k < n; k++) {
        uint32_t s = snap_.speed[k];
        if (!s)
            continue;
        int c = static_cast<int>(static_cast<int64_t>(k) * cols / n);
        binSum[c] += s / 1024.0;
        binCnt[c] += 1;
        if (s / 1024.0 > maxSpeed)
            maxSpeed = s / 1024.0;
    }

    double step = niceStep(maxSpeed > 0 ? maxSpeed : 100);
    double top = std::ceil(maxSpeed / step) * step;
    if (top <= 0)
        top = step;

    QFont small = font();
    small.setPointSize(small.pointSize() > 0 ? small.pointSize() - 1 : 8);
    p.setFont(small);

    // Grid and Y labels
    p.setPen(QPen(QColor("#2c3042"), 1));
    for (double v = 0; v <= top + step * 0.5; v += step) {
        double y = plot.bottom() - plot.height() * v / top;
        p.drawLine(QPointF(plot.left(), y), QPointF(plot.right(), y));
        p.setPen(Theme::textColor());
        p.drawText(QRectF(0, y - 9, kLeft - 8, 18), Qt::AlignRight | Qt::AlignVCenter,
                   QString::number(v, 'f', v < 10 && step < 1 ? 1 : 0));
        p.setPen(QPen(QColor("#2c3042"), 1));
    }
    // X labels
    p.setPen(Theme::textColor());
    for (int pct = 0; pct <= 100; pct += 25) {
        double x = plot.left() + plot.width() * pct / 100.0;
        p.setPen(QPen(QColor("#2c3042"), 1));
        p.drawLine(QPointF(x, plot.top()), QPointF(x, plot.bottom()));
        p.setPen(Theme::textColor());
        QRectF lr(x - 30, plot.bottom() + 4, 60, 18);
        p.drawText(lr, Qt::AlignHCenter | Qt::AlignTop, QString::number(pct) + QLatin1Char('%'));
    }
    p.setPen(QPen(QColor("#343848"), 1));
    p.drawRect(plot);
    p.setPen(Theme::textColor());
    p.drawText(QRectF(0, 0, kLeft - 8, kTop), Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("MB/s"));

    if (!snap_.valid || maxSpeed <= 0)
        return;

    // Curve through bin means
    QPainterPath line, area;
    bool started = false;
    double lastX = 0;
    for (int c = 0; c < cols; c++) {
        if (!binCnt[c])
            continue;
        double v = binSum[c] / binCnt[c];
        QPointF pt(plot.left() + c, plot.bottom() - plot.height() * v / top);
        if (!started) {
            line.moveTo(pt);
            area.moveTo(QPointF(pt.x(), plot.bottom()));
            area.lineTo(pt);
            started = true;
        } else {
            line.lineTo(pt);
            area.lineTo(pt);
        }
        lastX = pt.x();
    }
    if (!started)
        return;
    area.lineTo(QPointF(lastX, plot.bottom()));
    area.closeSubpath();

    QLinearGradient grad(plot.topLeft(), plot.bottomLeft());
    QColor acc = Theme::accentColor();
    acc.setAlpha(120);
    grad.setColorAt(0, acc);
    acc.setAlpha(8);
    grad.setColorAt(1, acc);
    p.setPen(Qt::NoPen);
    p.setBrush(grad);
    p.drawPath(area);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Theme::accentColor(), 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(line);
}
