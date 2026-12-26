#pragma once
#include "skin.h"
#include <QSettings>

struct SkinCatalog {
  struct Entry {
    QString id;
    Skin skin;
  };
  QList<Entry> entries;
  int invalid = 0;
  int selected = 0;
  SkinCatalog(const QString &directory, const QString &target);
};

class SkinStore : public QObject {
  Q_OBJECT
  QSettings &settings;
  QString configDir;
  Skin currentSkin;

public:
  SkinStore(QSettings &prefs, const QString &dir);
  const Skin &current() const { return currentSkin; }
  void reload();
signals:
  void changed();
};
