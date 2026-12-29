#pragma once
#include "sync/webdav_sync.h"
#include <QWidget>
class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
namespace vt {
class SyncPage : public QWidget {
  Q_OBJECT
public:
  explicit SyncPage(QString dir);
  bool enabled() const;
  bool willSync(WebDavSync::Mode mode) const;
  void setSyncing(bool syncing);
  void refreshStatus();
  bool validate(QString &error) const;
  bool save(QString &error);
signals:
  void requested(WebDavSync::Mode mode);

private:
  QJsonObject values() const;
  QString dir_, loadError_;
  QJsonObject loaded_;
  bool syncing_ = false;
  QCheckBox *enable_, *automatic_, *insecure_;
  QLineEdit *base_, *folder_, *user_, *password_;
  QLabel *status_ = nullptr;
  QPushButton *now_ = nullptr, *force_ = nullptr;
};
} // namespace vt
