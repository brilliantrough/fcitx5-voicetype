#pragma once
#include <QIcon>
class QFrame;
class QPushButton;
class QLineEdit;
class QListWidget;
class QWidget;
QIcon makeNavIcon(int index, const QColor &color);
QPixmap makeBrandBadge(qreal dpr);
QWidget *wrapScrollPage(QWidget *content);
QFrame *makeCard(const QString &title = {}, const QString &subtitle = {});
QWidget *makeSecretInput(QLineEdit *&edit, const QString &placeholder,
                         QPushButton **toggleButton = nullptr);

void applyTheme(QWidget *dialog, QListWidget *navList, const QString &mode);
