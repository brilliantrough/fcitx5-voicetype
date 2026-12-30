#pragma once
#include "config/config_models.h"
#include "config/voice_config.h"
#include <QByteArray>
#include <QCheckBox>
#include <QJsonObject>
#include <QLineEdit>
#include <QMap>
#include <QString>
#include <QTableWidget>
#include <QWidget>
#include <optional>

namespace vt {
class WordBookPage final : public QWidget {
  Q_OBJECT
public:
  WordBookPage(const VoiceConfig &config, const QString &dir);
  void loadWordBookJson();
  void pick(const QString &pickedWrongWord);
  bool saveWordBookJson(QString &error, QJsonObject *config = nullptr);
  QMap<QString, QString> activeHints() const;

signals:
  void feedback(const QString &text, const QString &kind);
  void invalidInput();

private:
  const VoiceConfig &source;
  QString configDir;
  QCheckBox *wordBookEnabledCheck = nullptr;
  QLineEdit *wordSearchEdit = nullptr;
  QTableWidget *wordTable = nullptr;
  std::optional<QByteArray> loadedWordBook;
  bool wordBookReadable = true;
  bool wordBookDirty = false;

  void addWordRow(const QString &wrong, const QString &right);
  void filterWordTable(const QString &query);
};
} // namespace vt
