#pragma once
#include <QLabel>
#include <QListWidget>
#include <QString>
#include <QWidget>

namespace vt {
class AppearancePage final : public QWidget {
  Q_OBJECT
public:
  explicit AppearancePage(const QString &dir);
  void reloadSkins(const QString &skin);
signals:
  void skinSelected(const QString &id);
  void openRequested();

private:
  QListWidget *skinList = nullptr;
  QLabel *skinHint = nullptr;
  QString configDir;
  QString target;
};
} // namespace vt
