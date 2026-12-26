#pragma once
#include <QStringList>

struct IniEntry {
  QString key;
  QString value;
};
struct IniSection {
  QString name;
  QList<IniEntry> entries;
};

struct FcitxValues {
  QString hotkey, audioDevice, hotwords, context, arkKey, speechKey;
};
bool loadFcitxIni(const QString &fcitxPath, QList<IniSection> &loadedIni,
                  FcitxValues &values, bool unified);
bool saveFcitxIni(const QString &fcitxPath, const QList<IniSection> &loadedIni,
                  const FcitxValues &values, QString &error);
