#ifndef VWHDD_GUI_SELFTESTVIEW_H
#define VWHDD_GUI_SELFTESTVIEW_H

#include <functional>

#include <QJsonObject>
#include <QProcess>
#include <QWidget>

class QLabel;
class QProgressBar;
class QPushButton;
class QTableWidget;
class QTimer;

// SMART self-tests: start/abort, progress of the running test and the test log.
// All smartctl calls are async QProcess runs; the GUI thread never blocks.
class SelfTestView : public QWidget {
    Q_OBJECT
public:
    explicit SelfTestView(QWidget *parent = nullptr);
    ~SelfTestView() override;
    void setDevice(const QString &devPath);  // empty clears the view and disables controls
    void setDemo();                          // synthetic running extended test, no processes

private slots:
    void pollStatus();

private:
    enum class Kind { Unknown, Ata, Nvme, Other };
    using DoneFn = std::function<void(const QByteArray &, int)>;

    void runSmartctl(QProcess **slot, const QStringList &args, const DoneFn &done);
    void dropProcess(QProcess **slot);
    void requestStatus();
    void refreshLog();
    void startTest(const QString &type);
    void abortTest();
    void startPolling();
    void stopPolling();
    void applyAtaStatus(const QJsonObject &ata);
    void applyNvme(const QJsonObject &nvme);
    void renderAtaLog(const QJsonObject &log);
    void renderNvmeLog(const QJsonObject &nvme);
    void refreshControls();

    QString dev_;
    Kind kind_ = Kind::Unknown;
    bool running_ = false;
    bool selfTests_ = true;
    bool conveyanceSupported_ = false;
    int percent_ = 0;
    QString type_;          // running test type: short, extended, conveyance
    QString notice_;        // last warning or error shown in the status line
    QJsonObject polling_;   // ATA polling_minutes by test type
    QProcess *query_ = nullptr;
    QProcess *action_ = nullptr;
    QTimer *poll_ = nullptr;
    QLabel *status_ = nullptr;
    QProgressBar *progress_ = nullptr;
    QPushButton *shortBtn_ = nullptr;
    QPushButton *extBtn_ = nullptr;
    QPushButton *convBtn_ = nullptr;
    QPushButton *abortBtn_ = nullptr;
    QTableWidget *table_ = nullptr;
};

#endif  // VWHDD_GUI_SELFTESTVIEW_H
