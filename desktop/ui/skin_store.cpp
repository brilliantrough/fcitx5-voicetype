#include "skin_store.h"
#include "config/voice_config.h"
#include <QDir>

SkinCatalog::SkinCatalog(const QString &directory, const QString &target) {
  selected = -1;
  int fallback = 0;

  for (const auto &dir : {QString(":/themes"), directory}) {
    const auto files = QDir(dir).entryInfoList(
        {"*.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name);
    for (const auto &file : files) {
      auto skin = Skin::load(file.filePath());
      if (!skin) {
        ++invalid;
        qWarning() << "Invalid VoiceType skin:" << file.fileName();
        continue;
      }
      const QString id =
          (dir == directory ? "user/" : "builtin/") + file.fileName();
      if (id == "builtin/classic.json")
        fallback = static_cast<int>(entries.size());
      if (id == target)
        selected = static_cast<int>(entries.size());

      entries.append({id, *skin});
    }
  }
  if (selected < 0)
    selected = fallback;
}
SkinStore::SkinStore(QSettings &prefs, const QString &dir)
    : settings(prefs), configDir(dir) {
  reload();
}
void SkinStore::reload() {
  SkinCatalog catalog(QDir(configDir).filePath("themes"),
                      VoiceConfig(configDir).skin(settings));
  currentSkin = catalog.entries.at(catalog.selected).skin;
  emit changed();
}
