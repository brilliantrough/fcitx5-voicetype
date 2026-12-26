#include "fcitx_ini.h"
#include "config_models.h"
#include "secure_io.h"
#include <QRegularExpression>

static QString sanitizeSingleLine(QString s) {
  s.replace('\r', ' ');
  s.replace('\n', ' ');
  return s.trimmed();
}

bool loadFcitxIni(const QString &fcitxPath, QList<IniSection> &loadedIni,
                  FcitxValues &values, bool unified) {
  loadedIni.clear();
  bool exists = false;
  const auto raw = readRegularFile(fcitxPath, exists);
  if (!raw)
    return false;
  IniSection current;
  const auto lines = QString::fromUtf8(*raw).split('\n');
  for (const auto &rawLine : lines) {
    const QString line = rawLine.trimmed();
    if (line.isEmpty() || line.startsWith('#'))
      continue;
    if (line.startsWith('[') && line.endsWith(']')) {
      if (!current.name.isEmpty() || !current.entries.isEmpty())
        loadedIni.append(current);
      current = IniSection{line.mid(1, line.size() - 2), {}};
      continue;
    }
    const int eq = line.indexOf('=');
    if (eq > 0)
      current.entries.append(
          {line.left(eq).trimmed(), line.mid(eq + 1).trimmed()});
  }
  if (!current.name.isEmpty() || !current.entries.isEmpty())
    loadedIni.append(current);

  QStringList hotkeys;
  for (const auto &sec : loadedIni) {
    if (sec.name.isEmpty()) {
      for (const auto &e : sec.entries) {
        if (unified && e.key != "AudioDevice" && !e.key.startsWith("Hotkey/"))
          continue;
        if (e.key == "ArkApiKey")
          values.arkKey = e.value;
        else if (e.key == "SpeechApiKey")
          values.speechKey = e.value;
        else if (e.key == "Hotwords")
          values.hotwords = e.value;
        else if (e.key == "Context")
          values.context = e.value;
        else if (e.key == "AudioDevice")
          values.audioDevice = e.value;
        else if (e.key.startsWith("Hotkey/") && !e.value.isEmpty())
          hotkeys.append(e.value);
      }
    } else if (sec.name == "Hotkey") {
      for (const auto &e : sec.entries) {
        if (!e.value.isEmpty())
          hotkeys.append(e.value);
      }
    }
  }

  values.hotkey =
      hotkeys.isEmpty() ? QStringLiteral("Alt_R") : hotkeys.join(", ");
  return true;
}
bool saveFcitxIni(const QString &fcitxPath, const QList<IniSection> &loadedIni,
                  const FcitxValues &values, QString &error) {
  QStringList keys;
  for (const auto &part :
       values.hotkey.split(QRegularExpression("[,，]+"), Qt::SkipEmptyParts)) {
    const QString trimmed = part.trimmed();
    if (!trimmed.isEmpty())
      keys.append(trimmed);
  }
  if (keys.isEmpty()) {
    error = "请至少填写一个听写快捷键（例如 Alt_R 或 F8）";
    return false;
  }
  const auto cleanWords = splitHotwords(values.hotwords);

  QList<IniSection> out;
  IniSection root;
  for (const auto &sec : loadedIni) {
    if (sec.name.isEmpty()) {
      for (const auto &e : sec.entries) {
        if (e.key == "ArkApiKey" || e.key == "SpeechApiKey" ||
            e.key == "Hotwords" || e.key == "Context" ||
            e.key == "AudioDevice" || e.key.startsWith("Hotkey/"))
          continue;
        root.entries.append(e);
      }
    } else if (sec.name != "Hotkey") {
      out.append(sec);
    }
  }

  root.entries.append({"ArkApiKey", sanitizeSingleLine(values.arkKey)});
  root.entries.append({"SpeechApiKey", sanitizeSingleLine(values.speechKey)});
  root.entries.append({"Hotwords", cleanWords.join(", ")});
  root.entries.append({"Context", sanitizeSingleLine(values.context)});
  root.entries.append({"AudioDevice", sanitizeSingleLine(values.audioDevice)});

  IniSection hotkeySec;
  hotkeySec.name = QStringLiteral("Hotkey");
  for (int i = 0; i < keys.size(); ++i)
    hotkeySec.entries.append({QString::number(i), sanitizeSingleLine(keys[i])});

  QString text;
  for (const auto &e : root.entries)
    text += e.key + '=' + e.value + '\n';
  text += "\n[Hotkey]\n";
  for (const auto &e : hotkeySec.entries)
    text += e.key + '=' + e.value + '\n';
  for (const auto &sec : out) {
    text += "\n[" + sec.name + "]\n";
    for (const auto &e : sec.entries)
      text += e.key + '=' + e.value + '\n';
  }
  return writeOwnerOnlyFile(fcitxPath, text.toUtf8(), error);
}
