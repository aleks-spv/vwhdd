#ifndef VWHDD_GUI_SPEEDGRAPH_H
#define VWHDD_GUI_SPEEDGRAPH_H

#include <QWidget>

#include "scanrunner.h"

// MB/s over disk position (0..100%), from per-cell speed of the scan map.
class SpeedGraph : public QWidget {
    Q_OBJECT
public:
    explicit SpeedGraph(QWidget *parent = nullptr);
    void setSnapshot(const ScanSnapshot &snap);

    QSize sizeHint() const override { return QSize(600, 170); }

protected:
    void paintEvent(QPaintEvent *ev) override;

private:
    ScanSnapshot snap_;
};

#endif  // VWHDD_GUI_SPEEDGRAPH_H
