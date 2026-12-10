#ifndef VWHDD_GUI_MAINWINDOW_H
#define VWHDD_GUI_MAINWINDOW_H

#include <QMainWindow>

#include "scanrunner.h"

class QButtonGroup;
class QComboBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QTabWidget;
class QTableWidget;
class QTimer;
class BlockMap;
class SpeedGraph;
class SmartView;
class SelfTestView;
class AdvancedView;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(bool demo, QWidget *parent = nullptr);
    ~MainWindow() override;

    // Thread-safe: queued onto the GUI thread.
    void appendLog(int level, const QString &line);

protected:
    void closeEvent(QCloseEvent *ev) override;

private slots:
    void refreshDevices();
    void onDeviceChanged();
    void startProcedure();
    void stopProcedure();
    void tick();
    void onFinished(bool interrupted);

private:
    DC_Dev *currentDev() const;
    DC_Procedure *currentProc() const;
    bool askOptions(DC_Dev *dev, DC_Procedure *proc, const char *action);
    bool confirmInvasive(DC_Dev *dev, DC_Procedure *proc);
    void freeSettings();
    void showSnapshot(const ScanSnapshot &s, double progress);
    void setRunning(bool on);
    void loadDemo();
    void showPassport(const QString &text);
    void saveReport();

    bool demo_;
    DC_DevList *list_ = nullptr;
    ScanRunner *runner_;
    DC_OptionSetting *settings_ = nullptr;
    int settingsN_ = 0;
    QString runTitle_;
    bool quitAfterStop_ = false;

    QTableWidget *devTable_;
    QComboBox *procCombo_;
    QWidget *modeBox_;          // Read test bad block mode, shown only for read_test
    QButtonGroup *modeGroup_;   // id 0 Ignore, 1 Remap, 2 Erase, 3 Refresh
    QPushButton *startBtn_, *stopBtn_, *refreshBtn_, *reportBtn_;
    QTabWidget *tabs_;
    BlockMap *map_;
    SpeedGraph *graph_;
    QProgressBar *progress_;
    QLabel *state_, *lba_, *speed_, *maxLat_, *time_, *errors_, *remapped_;
    QLabel *legendCount_[DC_ScanClass_eCount + 1];
    QTableWidget *errTable_;
    SmartView *smart_;
    SelfTestView *selftest_;
    AdvancedView *advanced_;
    QTableWidget *passport_;
    QString passportText_;
    ScanSnapshot lastSnap_;  // for the report
    QPlainTextEdit *log_;
    QTimer *timer_;
};

#endif  // VWHDD_GUI_MAINWINDOW_H
