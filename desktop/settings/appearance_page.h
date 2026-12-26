#pragma once
#include <QWidget>
class SkinPicker;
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
  SkinPicker *picker;
};
} // namespace vt
