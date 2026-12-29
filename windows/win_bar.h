#pragma once

#include "settings/settings_dialog.h"
#include "ui/skin_store.h"
#include "updater/updater.h"
#include "win_fullscreen.h"
#include "win_hotkey.h"
#include "win_injector.h"
#include "win_preview.h"
#include <QElapsedTimer>
#include <QMenu>
#include <QPointer>
#include <QSystemTrayIcon>
#include <QTimer>
#include <memory>

namespace vt {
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
  void preview(const std::string &text) override;
  void sessionAnchor(const AnchorRect &anchor) override;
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
  void selectPreviewPosition(const QString &mode);
  void openSettings(SettingsDialog::Page page);
  void populateTray();
  void showFailure(const QString &message);
  void registerAppBar();
  void unregisterAppBar();
  void setUserHidden(bool hidden);
  void updateFullscreenState();
  void applyVisibility();

  const QString dir_;
  QSettings prefs_;
  SkinStore skins_;
  QPointer<SettingsDialog> settings_;
  WebDavSync cloud_{dir_};
  bool pendingReload_ = false;
  FloatingWindow menu_;
  WinPreview preview_;
  QMenu trayMenu_;
  QSystemTrayIcon tray_;
  QElapsedTimer elapsed_;
  QTimer clock_, notice_, fullscreenRecheck_;
  BarVisibility visibility_;
  UINT taskbarCreatedMessage_ = 0;
  bool appBarRegistered_ = false;
  BarLayout row_;
  BarView view_;
  RecentComparison recent_;
  QPoint press_;
  POINT start_{};
  QString pressedMode_, failure_, previewText_;
  QString previewPosition_ = QStringLiteral("bar");
  bool dragging_ = false, ready_ = false;
#ifdef VOICETYPE_FIXTURE
  int deliveries_ = 0;
  int menuActions_ = 0;
#endif
  SessionController controller_{*this};
  std::unique_ptr<WinHotkeyHook> hook_;
  UpdateManager updater_;
};
} // namespace vt
