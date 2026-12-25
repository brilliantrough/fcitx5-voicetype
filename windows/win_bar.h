#pragma once

#include "../settingsdialog.h"
#include "../skinpicker.h"
#include "win_injector.h"
#include <QElapsedTimer>
#include <QMenu>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>
#include <memory>

namespace vt {
class FloatingWindow : public QWidget {
public:
  FloatingWindow();
  HWND handle() const { return reinterpret_cast<HWND>(effectiveWinId()); }
  void place(POINT origin, HMONITOR display);

protected:
  bool nativeEvent(const QByteArray &, void *, qintptr *) override;
};

class WinBar final
    : public FloatingWindow
    , public WinPlatform {
public:
  explicit WinBar(const QString &dir);
  ~WinBar() override;
  void wake(bool settings);
#ifdef VOICETYPE_FIXTURE
  QJsonObject control(const QJsonObject &request);
#endif

private:
  void postCore(CoreEvent event) override;
  void scheduleTimeout(uint64_t generation, uint64_t ms) override;
  void changed(HookMode mode) override;
  void level(int value) override;
  void delivered(const std::string &raw, const std::string &text,
                 const std::string &reason, uint64_t ms) override;
  void error(const std::string &reason) override;
  bool nativeEvent(const QByteArray &, void *, qintptr *) override;
  void paintEvent(QPaintEvent *) override;
  void mousePressEvent(QMouseEvent *) override;
  void mouseMoveEvent(QMouseEvent *) override;
  void mouseReleaseEvent(QMouseEvent *) override;
  void restorePosition();
  void drag(POINT cursor);
  void refresh();
  void reload();
  void toggleMenu();
  void togglePolish();
  void selectProfile(const QuickProfileItem &profile);
  void openSettings(SettingsDialog::Page page);
  void populateTray();
  void showFailure(const QString &message);

  const QString dir_;
  QSettings prefs_;
  SkinPicker picker_;
  QPointer<SettingsDialog> settings_;
  FloatingWindow menu_;
  QMenu trayMenu_;
  QSystemTrayIcon tray_;
  QElapsedTimer elapsed_;
  QTimer clock_, notice_;
  BarLayout row_;
  BarView view_;
  RecentComparison recent_;
  QPoint press_;
  POINT start_{};
  QString pressedMode_, failure_;
  bool dragging_ = false, ready_ = false;
#ifdef VOICETYPE_FIXTURE
  int deliveries_ = 0;
#endif
  SessionController controller_{*this};
  std::unique_ptr<WinHotkeyHook> hook_;
  UpdateManager updater_;
};
} // namespace vt
