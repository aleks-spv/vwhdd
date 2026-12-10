#ifndef VWHDD_GUI_ADVANCEDVIEW_H
#define VWHDD_GUI_ADVANCEDVIEW_H

#include <functional>
#include <QWidget>

extern "C" {
#include "objects_def.h"
#include "device.h"
}

class QComboBox;
class QGroupBox;
class QLabel;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTimer;

// Drive settings (APM/AAM/write cache/look-ahead) and ATA Secure Erase.
class AdvancedView : public QWidget {
    Q_OBJECT
public:
    explicit AdvancedView(QWidget *parent = nullptr);
    ~AdvancedView() override;
    // Copies what it needs: dev may be freed after the call. nullptr clears.
    void setDevice(const DC_Dev *dev);
    void setDemo();
    bool busy() const { return busy_; }

signals:
    void busyChanged(bool busy);

private:
    void apply(int setting, int value);
    void secureErase();
    void run(const QString &what, std::function<int(DC_Dev *, char **)> job);
    void clearDevice();
    void updateState();
    void fillMethods();
    const struct dc_erase_method *currentMethod() const;

    DC_Dev dev_{};
    bool haveDev_ = false, busy_ = false;
    QGroupBox *settingsBox_, *eraseBox_;
    QSpinBox *apm_, *aam_;
    QComboBox *wcache_, *lookahead_;
    QLabel *apmCur_, *aamCur_, *wcacheCur_, *lookaheadCur_, *eraseState_, *elapsed_;
    QComboBox *method_;
    QPushButton *eraseBtn_;
    QList<QPushButton *> applyBtns_;
    QProgressBar *busyBar_;
    QPlainTextEdit *out_;
    QTimer *clock_;
    qint64 startMs_ = 0;
};

#endif  // VWHDD_GUI_ADVANCEDVIEW_H
