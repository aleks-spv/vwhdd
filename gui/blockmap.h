#ifndef VWHDD_GUI_BLOCKMAP_H
#define VWHDD_GUI_BLOCKMAP_H

#include <QWidget>

#include "scanrunner.h"

// Victoria-style grid: each drawn cell aggregates a range of stats cells, worst class wins.
class BlockMap : public QWidget {
    Q_OBJECT
public:
    explicit BlockMap(QWidget *parent = nullptr);
    void setSnapshot(const ScanSnapshot &snap);

    QSize sizeHint() const override { return QSize(760, 520); }

protected:
    void paintEvent(QPaintEvent *ev) override;
    void mouseMoveEvent(QMouseEvent *ev) override;
    void leaveEvent(QEvent *ev) override;

private:
    struct Layout {
        int cols = 0, rows = 0, pitch = 12, x0 = 0, y0 = 0;
    };
    Layout layout() const;
    // Stats cell range [a, b) covered by drawn cell i
    void rangeOf(int i, const Layout &l, uint32_t &a, uint32_t &b) const;
    int drawnIndexAt(const QPoint &p, const Layout &l) const;

    ScanSnapshot snap_;
    int hover_ = -1;
};

#endif  // VWHDD_GUI_BLOCKMAP_H
