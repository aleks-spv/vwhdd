#ifndef VWHDD_GUI_SMARTVIEW_H
#define VWHDD_GUI_SMARTVIEW_H

#include <QProcess>
#include <QWidget>

class QLabel;
class QTableWidget;
class QJsonObject;

// Async "smartctl -j -a" with parsed header and attribute table.
class SmartView : public QWidget {
    Q_OBJECT
public:
    explicit SmartView(QWidget *parent = nullptr);
    void setDevice(const QString &devPath);  // empty clears the view
    void setDemo();  // canned ATA data for --demo screenshots

private slots:
    void refresh();

private:
    void showMessage(const QString &text, bool warn);
    void renderHeader(const QJsonObject &o);
    void renderTable(const QJsonObject &o);

    QString dev_;
    QProcess *proc_ = nullptr;
    QLabel *info_ = nullptr;
    QLabel *badge_ = nullptr;
    QLabel *status_ = nullptr;
    QTableWidget *table_ = nullptr;
};

#endif  // VWHDD_GUI_SMARTVIEW_H
