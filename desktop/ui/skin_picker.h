#pragma once
#include <QLabel>
#include <QListWidget>
class SkinPicker : public QWidget {
  Q_OBJECT
  QListWidget list;
  QLabel hint;
  QString directory;
  QString selected;

public:
  explicit SkinPicker(const QString &directory);
  void reload(const QString &id);
  void refresh() { reload(selected); }
signals:
  void skinSelected(const QString &id);
};
