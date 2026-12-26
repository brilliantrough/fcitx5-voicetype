#pragma once
#include <QFont>
class QApplication;
class QWidget;
namespace vt {
void configureHighDpi();
QFont uiFont(double pointSize = 10.0, QFont::Weight weight = QFont::Normal);
void applyAppFont(QApplication &app);
void applyWindowsTitlebar(QWidget *widget, bool dark);
bool resolveDarkTheme(const QString &mode);
QString quickMenuStyleSheet(const QString &mode);
} // namespace vt
