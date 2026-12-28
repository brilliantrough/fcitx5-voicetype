#pragma once
#include "sync/webdav_sync.h"
#include <QWidget>
class QCheckBox;
class QLineEdit;
namespace vt {
class SyncPage : public QWidget {
  Q_OBJECT
public:
  explicit SyncPage(QString dir);
  bool enabled() const;
  bool validate(QString &error) const;
  bool save(QString &error);
signals:
  void requested(WebDavSync::Mode mode);

private:
  QJsonObject values() const;
  QString dir_, loadError_;
  QJsonObject loaded_;
  QCheckBox *enable_, *automatic_, *insecure_;
  QLineEdit *base_, *folder_, *user_, *password_;
};
} // namespace vt
