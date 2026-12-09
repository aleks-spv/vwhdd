#include <QApplication>
#include <QPalette>
#include <QFontDatabase>

#include "theme.h"

namespace Theme {

static const QColor kClass[] = {
    QColor("#5c6370"),  // < 5 ms
    QColor("#8a919c"),  // < 20 ms
    QColor("#c0c5ce"),  // < 50 ms
    QColor("#4caf50"),  // < 150 ms
    QColor("#ff9800"),  // < 500 ms
    QColor("#f44336"),  // >= 500 ms
    QColor("#2196f3"),  // error
};

QColor scanClassColor(unsigned cls) {
    if (cls < sizeof(kClass) / sizeof(kClass[0]))
        return kClass[cls];
    return QColor("#2b2f3a");  // untouched
}

QColor remappedColor() { return QColor("#4caf50"); }
QColor errorColor() { return kClass[6]; }
QColor bgColor() { return QColor("#1e1e2e"); }
QColor panelColor() { return QColor("#252836"); }
QColor accentColor() { return QColor("#7aa2f7"); }
QColor textColor() { return QColor("#e0e0e0"); }
QColor warnColor() { return QColor("#ff9800"); }

QFont monoFont(int pointSize) {
    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setStyleHint(QFont::Monospace);
    if (pointSize > 0)
        f.setPointSize(pointSize);
    return f;
}

static QPalette darkPalette() {
    QPalette p;
    p.setColor(QPalette::Window, bgColor());
    p.setColor(QPalette::WindowText, textColor());
    p.setColor(QPalette::Base, panelColor());
    p.setColor(QPalette::AlternateBase, QColor("#2a2e40"));
    p.setColor(QPalette::Text, textColor());
    p.setColor(QPalette::Button, panelColor());
    p.setColor(QPalette::ButtonText, textColor());
    p.setColor(QPalette::ToolTipBase, panelColor());
    p.setColor(QPalette::ToolTipText, textColor());
    p.setColor(QPalette::Highlight, accentColor());
    p.setColor(QPalette::HighlightedText, bgColor());
    p.setColor(QPalette::Link, accentColor());
    p.setColor(QPalette::PlaceholderText, QColor("#6b7080"));
    p.setColor(QPalette::Disabled, QPalette::Text, QColor("#6b7080"));
    p.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#6b7080"));
    return p;
}

static const char *kStyle =
    "QMainWindow, QDialog { background: #1e1e2e; }"
    "QGroupBox { background: #252836; border: 1px solid #343848; border-radius: 8px;"
    "  margin-top: 14px; padding: 10px 8px 8px 8px; }"
    "QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left;"
    "  left: 12px; padding: 0 6px; color: #7aa2f7; font-weight: bold; }"
    "QPushButton { background: #2f3345; border: 1px solid #3c4158; border-radius: 6px;"
    "  padding: 6px 16px; color: #e0e0e0; }"
    "QPushButton:hover { background: #3a4060; border-color: #7aa2f7; }"
    "QPushButton:pressed { background: #7aa2f7; color: #1e1e2e; }"
    "QPushButton:disabled { color: #6b7080; background: #252836; border-color: #2e3242; }"
    "QPushButton#primary { background: #7aa2f7; color: #1e1e2e; font-weight: bold; border: none; }"
    "QPushButton#primary:hover { background: #91b4fa; }"
    "QPushButton#primary:disabled { background: #2f3345; color: #6b7080; }"
    "QPushButton#danger { background: #f44336; color: #ffffff; font-weight: bold; border: none; }"
    "QPushButton#danger:hover { background: #ff6659; }"
    "QPushButton#danger:disabled { background: #2f3345; color: #6b7080; }"
    "QComboBox, QLineEdit, QSpinBox { background: #1b1d29; border: 1px solid #3c4158;"
    "  border-radius: 5px; padding: 4px 6px; color: #e0e0e0; selection-background-color: #7aa2f7; }"
    "QComboBox:focus, QLineEdit:focus { border-color: #7aa2f7; }"
    "QComboBox QAbstractItemView { background: #252836; border: 1px solid #3c4158;"
    "  selection-background-color: #3a4060; }"
    "QTableWidget, QTableView { background: #1b1d29; alternate-background-color: #20232f;"
    "  gridline-color: #2c3042; border: 1px solid #343848; border-radius: 6px;"
    "  selection-background-color: #3a4060; selection-color: #e0e0e0; }"
    "QHeaderView::section { background: #252836; color: #9aa3b8; border: none;"
    "  border-bottom: 1px solid #343848; padding: 5px 8px; font-weight: bold; }"
    "QTabWidget::pane { border: 1px solid #343848; border-radius: 8px; background: #1e1e2e; top: -1px; }"
    "QTabBar::tab { background: #252836; color: #9aa3b8; padding: 8px 22px; margin-right: 2px;"
    "  border-top-left-radius: 6px; border-top-right-radius: 6px; }"
    "QTabBar::tab:selected { background: #2f3345; color: #7aa2f7; font-weight: bold; }"
    "QTabBar::tab:hover:!selected { color: #e0e0e0; }"
    "QProgressBar { background: #1b1d29; border: 1px solid #3c4158; border-radius: 6px;"
    "  text-align: center; color: #e0e0e0; height: 18px; }"
    "QProgressBar::chunk { background: #7aa2f7; border-radius: 5px; }"
    "QScrollBar:vertical { background: transparent; width: 10px; margin: 0; }"
    "QScrollBar::handle:vertical { background: #3c4158; border-radius: 5px; min-height: 24px; }"
    "QScrollBar::handle:vertical:hover { background: #7aa2f7; }"
    "QScrollBar::add-line, QScrollBar::sub-line { height: 0; }"
    "QToolTip { background: #252836; color: #e0e0e0; border: 1px solid #7aa2f7; padding: 4px; }"
    "QLabel#muted { color: #8a919c; }"
    "QLabel#value { font-family: monospace; color: #e0e0e0; }"
    "QLabel#banner { background: #3d2a16; color: #ffcc80; border: 1px solid #ff9800;"
    "  border-radius: 6px; padding: 8px 12px; }";

void apply(QApplication &app) {
    app.setStyle("Fusion");
    app.setPalette(darkPalette());
    app.setStyleSheet(kStyle);
}

}  // namespace Theme
