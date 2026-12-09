#ifndef VWHDD_GUI_THEME_H
#define VWHDD_GUI_THEME_H

#include <QColor>
#include <QFont>

class QApplication;

namespace Theme {

// Shared with the TUI palette
QColor scanClassColor(unsigned cls);   // DC_ScanClass value, 0xff = untouched
QColor remappedColor();
QColor errorColor();
QColor bgColor();
QColor panelColor();
QColor accentColor();
QColor textColor();
QColor warnColor();

QFont monoFont(int pointSize = 0);

void apply(QApplication &app);

}  // namespace Theme

#endif  // VWHDD_GUI_THEME_H
