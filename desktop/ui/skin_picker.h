#pragma once

#include "ui/skin.h"
#include <QLabel>
#include <QListWidget>
#include <QSettings>

class SkinPicker : public QWidget {
  Q_OBJECT
  QSettings &settings;
  QString directory;
  QListWidget list;
  QLabel hint;
  QList<Skin> skins;
  int selected = 0;

public:
  SkinPicker(QSettings &settings, const QString &directory);
  const Skin &current() const { return skins.at(selected); }
  void reload();

signals:
  void changed();
  void back();
};
