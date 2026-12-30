#include "win_bar.h"
#include "config/quick_ops.h"
#include "ui/quick_menu_panel.h"
#include "ui/skin_store.h"
#include "ui/ui_style.h"
#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#ifdef VOICETYPE_FIXTURE
#include <QPushButton>
#endif
#include <QVBoxLayout>
#include <algorithm>
#include <shellapi.h>
#include <stdexcept>

namespace vt {
namespace {
constexpr UINT hookMessage = WM_APP + 73;
constexpr UINT foregroundMessage = WM_APP + 74;
constexpr UINT appBarMessage = WM_APP + 75;

QIcon trayIcon(bool recording, bool failed) {
  QPixmap image(64, 64);
  image.fill(Qt::transparent);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(failed ? "#b45309" : recording ? "#dc2626" : "#2563eb"));
  p.drawEllipse(1, 1, 62, 62);
  p.setBrush(Qt::white);
  if (recording) {
    p.drawRoundedRect(20, 20, 24, 24, 4, 4);
  } else if (failed) {
    p.drawRoundedRect(28, 12, 8, 26, 4, 4);
    p.drawEllipse(28, 44, 8, 8);
  } else {
    p.drawRoundedRect(25, 10, 14, 26, 7, 7);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Qt::white, 4, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(18, 14, 28, 29, 180 * 16, 180 * 16);
    p.drawLine(32, 44, 32, 52);
  }
  p.end();
  return QIcon(image);
}
} // namespace

WinBar::WinBar(const QString &dir)
    : WinPlatform(nullptr), dir_(dir), skins_(prefs_, dir),
      updater_(prefs_, this) {
  WinPlatform::window = handle();
  setCursor(Qt::PointingHandCursor);
  connect(&skins_, &SkinStore::changed, this, &WinBar::refresh);
  connect(&clock_, &QTimer::timeout, this, [this] {
    view_.seconds = static_cast<int>(elapsed_.elapsed() / 1000);
    update();
  });
  notice_.setSingleShot(true);
  connect(&notice_, &QTimer::timeout, this, [this] {
    view_.notice.clear();
    refresh();
  });
  fullscreenRecheck_.setSingleShot(true);
  connect(&fullscreenRecheck_, &QTimer::timeout, this,
          &WinBar::updateFullscreenState);
  taskbarCreatedMessage_ = RegisterWindowMessageW(L"TaskbarCreated");
  registerAppBar();
  connect(qApp, &QGuiApplication::screenRemoved, this, [this] {
    menu_.hide();
    restorePosition();
    updateFullscreenState();
  });
  connect(&trayMenu_, &QMenu::aboutToShow, this, &WinBar::populateTray);
  tray_.setContextMenu(&trayMenu_);
  connect(&tray_, &QSystemTrayIcon::activated, this, [this](auto reason) {
    if (reason == QSystemTrayIcon::Trigger)
      setUserHidden(!visibility_.userHidden);
  });
  connect(&updater_, &UpdateManager::updateAvailable, this,
          [this](const ReleaseInfo &info, bool) {
            if (controller_.mode() == HookMode::Idle) {
              updater_.showUpdateDialog(info, nullptr);
            } else if (tray_.isVisible()) {
              tray_.showMessage(
                  "VoiceType", QStringLiteral("有新版本 v%1").arg(info.version),
                  QSystemTrayIcon::Information);
            }
          });
  connect(&updater_, &UpdateManager::upToDate, this,
          [this](const QString &ver, bool silent) {
            if (silent)
              return;
            const QString msg = QStringLiteral("已是最新版 v%1").arg(ver);
            view_.notice = msg;
            notice_.start(2600);
            refresh();
            if (!isVisible() && tray_.isVisible())
              tray_.showMessage("VoiceType", msg, QSystemTrayIcon::Information);
          });
  connect(&updater_, &UpdateManager::checkFailed, this,
          [this](const QString &, bool silent) {
            if (!silent)
              showFailure("检查更新失败");
          });
  connect(&updater_, &UpdateManager::restartRequiredForUpdate, qApp,
          &QApplication::quit);
  cloud_.canApply = [this] {
    return controller_.mode() == HookMode::Idle &&
           (!settings_ || settings_->canApplySync());
  };
  connect(&cloud_, &WebDavSync::applied, this, &WinBar::reload);
  connect(&cloud_, &WebDavSync::finished, this,
          [this](const QString &error, const QString &warning) {
            const QString text = !error.isEmpty() ? error : warning;
            if (text.isEmpty()) {
              if (failure_.startsWith(QStringLiteral("云同步："))) {
                failure_.clear();
                if (view_.notice.startsWith(QStringLiteral("云同步："))) {
                  notice_.stop();
                  view_.notice.clear();
                }
                refresh();
              }
              return;
            }
            if (settings_)
              return;
            const QString msg = QStringLiteral("云同步：%1").arg(text);
            if (controller_.mode() == HookMode::Idle) {
              failure_ = msg;
              view_.notice = msg.left(26);
              notice_.start(5000);
              refresh();
            }
            if (tray_.isVisible())
              tray_.showMessage(QStringLiteral("VoiceType 云同步"), text,
                                QSystemTrayIcon::Warning);
          });
  reload();
  tray_.show();
#ifndef VOICETYPE_FIXTURE
  QTimer::singleShot(2000, this, [this] { cloud_.sync(); });
  if (prefs_.value("updates/autoCheck", true).toBool()) {
    QTimer::singleShot(5000, this, [this] { updater_.checkForUpdates(true); });
  }
#endif
}

WinBar::~WinBar() {
  unregisterAppBar();
  hook_.reset();
  controller_.stop();
  delete settings_.data();
}

void WinBar::reload() {
  pendingReload_ = controller_.mode() != HookMode::Idle;
  if (pendingReload_)
    return;
  const VoiceConfig config(dir_);
  const auto general = config.root["general"].toObject();
  const auto hotkeyText = general["hotkey"].toString("F8").trimmed();
  const auto key =
      vt::parseHotkey(hotkeyText.simplified().toUpper().toStdString());
  const auto mode = general["injection_mode"].toString("unicode");
  const auto previewPos =
      config.root["ui"].toObject()["preview_position"].toString("bar");
  failure_.clear();
  view_.notice.clear();
  if (!config.error.isEmpty() || !key ||
      (mode != "unicode" && mode != "clipboard") ||
      !VoiceConfig::validPreviewPosition(previewPos)) {
    hook_.reset();
    controller_.reload({}, false);
    ready_ = false;
    showFailure(config.error.isEmpty() ? "请检查快捷键、输入方式与实时预览设置"
                                       : config.error);
    return;
  }
  if (hook_) {
    hook_->configure(*key);
  } else {
    try {
      hook_ = std::make_unique<WinHotkeyHook>(handle(), hookMessage, monitor,
                                              hookMode, *key,
                                              foregroundMessage);
    } catch (const std::exception &exception) {
      ready_ = false;
      return showFailure(QString::fromUtf8(exception.what()));
    }
  }
  clipboard = mode == "clipboard";
  previewPosition_ = previewPos;
  captureAnchor = previewPosition_ == "caret";
  preview_.setPosition(parsePreviewPosition(previewPosition_.toStdString()));
  preview_.setHotkeyLabel(hotkeyText);
  ready_ = controller_.reload(general["audio_device"].toString().toStdString(),
                              general["audio_pre_roll"].toBool());
  skins_.reload();
  if (!ready_)
    showFailure("请在设置中检查语音引擎、密钥和麦克风");
}

void WinBar::wake(bool settings) {
  if (settings) {
    openSettings(SettingsDialog::GeneralPage);
    return;
  }
  const bool wasVisible = isVisible();
  setUserHidden(false);
  if (wasVisible && isVisible())
    restorePosition();
}

void WinBar::registerAppBar() {
  APPBARDATA abd{};
  abd.cbSize = sizeof(abd);
  abd.hWnd = handle();
  abd.uCallbackMessage = appBarMessage;
  if (SHAppBarMessage(ABM_NEW, &abd) != FALSE)
    appBarRegistered_ = true;
}

void WinBar::unregisterAppBar() {
  if (!appBarRegistered_)
    return;
  APPBARDATA abd{};
  abd.cbSize = sizeof(abd);
  abd.hWnd = handle();
  SHAppBarMessage(ABM_REMOVE, &abd);
  appBarRegistered_ = false;
}

void WinBar::setUserHidden(bool hidden) {
  visibility_.userHidden = hidden;
  if (!hidden) {
    visibility_.fullscreenHidden = monitorHasFullscreenWindow(
        MonitorFromWindow(handle(), MONITOR_DEFAULTTONEAREST),
        GetCurrentProcessId());
  }
  applyVisibility();
}

void WinBar::updateFullscreenState() {
  if (dragging_)
    return;
  const HMONITOR display =
      MonitorFromWindow(handle(), MONITOR_DEFAULTTONEAREST);
  const bool fullscreen =
      monitorHasFullscreenWindow(display, GetCurrentProcessId());
  if (visibility_.fullscreenHidden == fullscreen)
    return;
  visibility_.fullscreenHidden = fullscreen;
  applyVisibility();
}

void WinBar::applyVisibility() {
  const bool wantVisible = visibility_.shouldShow();
  if (wantVisible == isVisible())
    return;
  if (!wantVisible) {
    menu_.hide();
    hide();
    if (preview_.isVisible())
      preview_.reposition(handle(), false);
  } else {
    show();
    restorePosition();
  }
}

void WinBar::restorePosition() {
  const auto defaultDisplay =
      MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
  const auto area = monitorWorkArea(defaultDisplay);
  const auto point =
      prefs_
          .value("position",
                 QPoint((area.left + area.right) / 2 - 80,
                        area.bottom - monitorPixels(116, defaultDisplay)))
          .toPoint();
  POINT origin{point.x(), point.y()};
  place(origin, MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST));
  if (preview_.isVisible())
    preview_.reposition(handle(), isVisible());
}

void WinBar::refresh() {
  if (controller_.mode() == HookMode::Idle)
    view_.mode = ready_ ? "idle" : "offline";
  view_.polish = vt::readPolishEnabled(dir_).value_or(false);
  view_.profileLabel = view_.polish ? "未配置" : "原文";
  if (view_.polish)
    for (const auto &profile : vt::readQuickProfiles(dir_))
      if (profile.active)
        view_.profileLabel = compactProfileName(profile.name);
  row_ = skins_.current().layout(view_);
  setFixedSize(row_.size);
  preview_.setSkin(skins_.current());
  if (!dragging_)
    restorePosition();
  else if (preview_.isVisible())
    preview_.reposition(handle(), isVisible());
  const bool recording = view_.mode == "recording";
  tray_.setIcon(trayIcon(recording, !failure_.isEmpty()));
  tray_.setToolTip(failure_.isEmpty()
                       ? (recording ? "VoiceType · 正在录音" : "VoiceType")
                       : failure_);
  setAccessibleName(recording ? "停止听写" : "语音输入与 AI 润色");
  update();
}

void WinBar::showFailure(const QString &message) {
  failure_ = message;
  view_.notice = message.left(26);
  notice_.start(5000);
  refresh();
  if (!isVisible() && tray_.isVisible())
    tray_.showMessage("VoiceType", message, QSystemTrayIcon::Warning);
}

void WinBar::error(const std::string &reason) {
  showFailure(QString::fromStdString(reason));
}

void WinBar::postCore(CoreEvent event) {
  QMetaObject::invokeMethod(
      this,
      [this, event = std::move(event)]() mutable {
        controller_.handle(std::move(event));
      },
      Qt::QueuedConnection);
}

void WinBar::scheduleTimeout(uint64_t generation, uint64_t ms) {
  QTimer::singleShot(static_cast<int>(ms), this, [this, generation] {
    controller_.handle({generation, VT_EVENT_FALLBACK, "timeout"});
  });
}

void WinBar::changed(HookMode mode) {
  menu_.hide();
  notice_.stop();
  failure_.clear();
  view_.notice.clear();
  const bool wasIdle = view_.mode == "idle" || view_.mode == "offline";
  const bool recording =
      mode == HookMode::Holding || mode == HookMode::Continuous;
  view_.mode = recording                     ? "recording"
               : mode == HookMode::Polishing ? "polishing"
               : mode == HookMode::Finishing ? "finishing"
                                             : "idle";
  if (recording && !clock_.isActive()) {
    elapsed_.start();
    view_.seconds = 0;
    view_.peaks.fill(0);
    clock_.start(250);
  } else if (!recording) {
    clock_.stop();
  }
  if (mode == HookMode::Idle) {
    if (pendingReload_)
      QTimer::singleShot(0, this, &WinBar::reload);
    previewText_.clear();
    preview_.clearAndHide();
    preview_.setAnchor({});
  } else if (recording && wasIdle) {
    previewText_.clear();
  }
  refresh();
  if (mode != HookMode::Idle)
    preview_.showState(view_.mode, previewText_, handle(), isVisible());
}

void WinBar::preview(const std::string &text) {
  previewText_ = QString::fromStdString(text);
  if (controller_.mode() != HookMode::Idle)
    preview_.showState(view_.mode, previewText_, handle(), isVisible());
}

void WinBar::sessionAnchor(const AnchorRect &anchor) {
  preview_.setAnchor(anchor);
}

void WinBar::level(int value) {
  if (view_.mode != "recording")
    return;
  pushAudioLevel(view_, value);
  update();
}

void WinBar::delivered(const std::string &raw, const std::string &text,
                       const std::string &reason, uint64_t ms) {
#ifdef VOICETYPE_FIXTURE
  ++deliveries_;
#endif
  recent_ = RecentComparison::fromDelivery(QString::fromStdString(raw),
                                           QString::fromStdString(text),
                                           QString::fromStdString(reason), ms);
  if (settings_)
    settings_->setRecentComparison(recent_);
  if (reason != "raw" && view_.mode == "idle") {
    view_.notice = recent_.summary;
    notice_.start(recent_.polishFailed ? 6000 : 2600);
    refresh();
  }
}

void WinBar::openSettings(SettingsDialog::Page page) {
  menu_.hide();
  if (!settings_) {
    settings_ = new SettingsDialog(prefs_, dir_, {}, ready_, recent_);
    settings_->setAttribute(Qt::WA_DeleteOnClose);
    settings_->attachSync(cloud_);
    connect(settings_, &SettingsDialog::settingsApplied, this, &WinBar::reload);
    connect(settings_, &SettingsDialog::skinChanged, &skins_,
            &SkinStore::reload);
    connect(settings_, &SettingsDialog::comparisonCleared, this, [this] {
      recent_ = {};
      view_.notice.clear();
      refresh();
    });
    connect(settings_, &SettingsDialog::comparisonUpdated, this,
            [this](const RecentComparison &updated) { recent_ = updated; });
  }
  settings_->selectPage(page);
  settings_->showNormal();
  settings_->raise();
  settings_->activateWindow();
}

void WinBar::selectProfile(const QuickProfileItem &profile) {
  if (!profile.configured)
    return openSettings(SettingsDialog::PolishPage);
  QString problem;
  if (!vt::switchActivePolishProfile(dir_, profile.id, problem))
    return showFailure(problem);
  refresh();
}

void WinBar::selectPreviewPosition(const QString &mode) {
  VoiceConfig config(dir_);
  QString problem;
  if (!config.setUi(prefs_, "preview_position", mode, problem))
    return showFailure(problem);
  previewPosition_ = mode;
  captureAnchor = previewPosition_ == "caret";
  preview_.setPosition(parsePreviewPosition(previewPosition_.toStdString()));
  if (controller_.mode() != HookMode::Idle)
    preview_.showState(view_.mode, previewText_, handle(), isVisible());
}

void WinBar::togglePolish() {
  if (!view_.polish && !hasActiveProfile(dir_))
    return openSettings(SettingsDialog::PolishPage);
  QString problem;
  if (!vt::togglePolishEnabled(dir_, !view_.polish, problem))
    return showFailure(problem);
  refresh();
}

void WinBar::populateTray() {
  trayMenu_.clear();
  trayMenu_.addAction(visibility_.userHidden ? "显示悬浮条" : "隐藏悬浮条",
                      this, [this] { setUserHidden(!visibility_.userHidden); });
  auto *polish = trayMenu_.addAction("AI 润色", this, &WinBar::togglePolish);
  polish->setCheckable(true);
  polish->setChecked(view_.polish);
  auto *profiles = trayMenu_.addMenu("切换润色实例");
  for (const auto &p : vt::readQuickProfiles(dir_)) {
    auto *action =
        profiles->addAction(p.name, this, [this, p] { selectProfile(p); });
    action->setCheckable(true);
    action->setChecked(p.active);
  }
  if (profiles->isEmpty())
    profiles->addAction("配置实例…", this,
                        [this] { openSettings(SettingsDialog::PolishPage); });
  auto *previewMenu = trayMenu_.addMenu("实时预览字幕");
  for (const auto &[label, key] :
       std::initializer_list<std::pair<const char *, const char *>>{
           {"紧贴悬浮条（角落自动展开）", "bar"},
           {"屏幕底部居中（字幕条）", "bottom"},
           {"跟随输入框/光标（自动回退）", "caret"},
           {"关闭实时预览", "off"}}) {
    const QString mode = QString::fromLatin1(key);
    auto *action =
        previewMenu->addAction(QString::fromUtf8(label), this,
                               [this, mode] { selectPreviewPosition(mode); });
    action->setCheckable(true);
    action->setChecked(previewPosition_ == mode);
  }
  trayMenu_.addSeparator();
  trayMenu_.addAction("检查更新…", this,
                      [this] { updater_.checkForUpdates(false); });
  trayMenu_.addAction("打开设置", this, [this] { wake(true); });
  trayMenu_.addAction("退出", qApp, &QApplication::quit);
}

void WinBar::toggleMenu() {
  if (menu_.isVisible())
    return menu_.hide();
  if (!menu_.layout()) {
    auto *layout = new QVBoxLayout(&menu_);
    layout->setContentsMargins(0, 0, 0, 0);
  }
  if (auto *old = menu_.layout()->takeAt(0)) {
    old->widget()->hide();
    old->widget()->deleteLater();
    delete old;
  }
  menu_.setStyleSheet(vt::quickMenuStyleSheet(VoiceConfig(dir_).theme(prefs_)));
  menu_.setFont(vt::uiFont(10.0));
  vt::applyAppFont(*qApp);
  const auto book = readWordBookEnabled(dir_);
  auto *card =
      new QuickMenuPanel(menu_, {ready_, view_.polish, book,
                                 readQuickProfiles(dir_), recent_.summary});
  menu_.layout()->addWidget(card);
  connect(card, &QuickMenuPanel::closeRequested, &menu_, &QWidget::hide);
  connect(card, &QuickMenuPanel::polishRequested, this, [this] {
    menu_.hide();
    togglePolish();
  });
  connect(card, &QuickMenuPanel::wordBookRequested, this, [this, book] {
#ifdef VOICETYPE_FIXTURE
    ++menuActions_;
#endif
    menu_.hide();
    if (!book)
      return openSettings(SettingsDialog::WordBookPage);
    QString problem;
    if (!toggleWordBookEnabled(dir_, !*book, problem))
      showFailure(problem);
  });
  connect(card, &QuickMenuPanel::profileRequested, this,
          [this](const QuickProfileItem &p) {
            menu_.hide();
            selectProfile(p);
          });
  connect(card, &QuickMenuPanel::compareRequested, this,
          [this] { openSettings(SettingsDialog::ComparePage); });
  connect(card, &QuickMenuPanel::updateRequested, this, [this] {
    menu_.hide();
    updater_.checkForUpdates(false);
  });
  connect(card, &QuickMenuPanel::settingsRequested, this, [this] {
    menu_.hide();
    wake(true);
  });
  menu_.setFixedWidth(284);
  menu_.adjustSize();
  RECT bar{};
  GetWindowRect(handle(), &bar);
  const auto display = MonitorFromWindow(handle(), MONITOR_DEFAULTTONEAREST);
  const LONG above = bar.top - monitorPixels(menu_.height() + 8, display);
  menu_.place({bar.left, above < monitorWorkArea(display).top
                             ? bar.bottom + monitorPixels(8, display)
                             : above},
              display);
  menu_.show();
}

bool WinBar::nativeEvent(const QByteArray &type, void *message,
                         qintptr *result) {
  const auto *msg = static_cast<MSG *>(message);
  if (msg->message == hookMessage) {
    if (hook_)
      WinHotkeyHook::dispatch(controller_, msg->wParam, msg->lParam);
    *result = 0;
    return true;
  }
  if (msg->message == foregroundMessage ||
      (msg->message == appBarMessage && msg->wParam == ABN_FULLSCREENAPP)) {
    updateFullscreenState();
    fullscreenRecheck_.start(120);
    *result = 0;
    return true;
  }
  if (taskbarCreatedMessage_ != 0 && msg->message == taskbarCreatedMessage_) {
    registerAppBar();
    updateFullscreenState();
    fullscreenRecheck_.start(120);
  }
  return FloatingWindow::nativeEvent(type, message, result);
}

void WinBar::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  skins_.current().paint(painter, row_, view_);
}

void WinBar::mousePressEvent(QMouseEvent *e) {
  press_ = e->position().toPoint();
  pressedMode_ = view_.mode;
  dragging_ = false;
  if (e->button() == Qt::LeftButton) {
    GetCursorPos(&start_);
    SetCapture(handle());
  }
}

void WinBar::drag(POINT cursor) {
  const auto display = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
  place({cursor.x - monitorPixels(press_.x(), display),
         cursor.y - monitorPixels(press_.y(), display)},
        display);
  if (preview_.isVisible())
    preview_.reposition(handle(), isVisible());
}

void WinBar::mouseMoveEvent(QMouseEvent *e) {
  if (!(e->buttons() & Qt::LeftButton))
    return;
  POINT cursor{};
  GetCursorPos(&cursor);
  if (!dragging_ &&
      std::abs(cursor.x - start_.x) + std::abs(cursor.y - start_.y) <
          monitorPixels(QApplication::startDragDistance(),
                        MonitorFromWindow(handle(), MONITOR_DEFAULTTONEAREST)))
    return;
  dragging_ = true;
  menu_.hide();
  drag(cursor);
}

void WinBar::mouseReleaseEvent(QMouseEvent *e) {
  if (e->button() == Qt::RightButton && controller_.mode() == HookMode::Idle)
    return toggleMenu();
  if (e->button() != Qt::LeftButton)
    return;
  if (GetCapture() == handle())
    ReleaseCapture();
  if (dragging_) {
    dragging_ = false;
    POINT cursor{};
    GetCursorPos(&cursor);
    drag(cursor);
    RECT rect{};
    GetWindowRect(handle(), &rect);
    prefs_.setValue("position", QPoint(rect.left, rect.top));
    updateFullscreenState();
    return;
  }
  if (view_.mode != pressedMode_)
    return;
  if (row_.profile.contains(press_))
    return toggleMenu();
  menu_.hide();
  if (row_.settings.contains(press_))
    return wake(true);
  if (row_.notice.contains(press_))
    return openSettings(view_.notice.startsWith(QStringLiteral("云同步："))
                            ? SettingsDialog::SyncPage
                            : SettingsDialog::ComparePage);
  if (row_.polish.contains(press_))
    return togglePolish();
  if (row_.cancel.contains(press_))
    return controller_.stop();
  if (!ready_)
    return openSettings(SettingsDialog::AsrPage);
  controller_.toggle();
}

#ifdef VOICETYPE_FIXTURE
QJsonObject WinBar::control(const QJsonObject &request) {
  const auto cmd = request["cmd"].toString();
  if (cmd == "toggle" && ready_)
    controller_.toggle();
  else if (cmd == "cancel")
    controller_.stop();
  else if (cmd == "menu")
    toggleMenu();
  else if (cmd == "level")
    level(std::clamp(request["value"].toInt(), 0, 100));
  else if (cmd == "reload")
    reload();
  else if (cmd == "show")
    wake(false);
  else if (cmd == "move") {
    POINT cursor{request["x"].toInt(), request["y"].toInt()};
    press_ = {};
    drag(cursor);
  } else if (ready_ && (cmd == "press" || cmd == "release" || cmd == "finish" ||
                        cmd == "skip")) {
    const auto action = cmd == "press"     ? Action::Press
                        : cmd == "release" ? Action::ShortRelease
                        : cmd == "finish"  ? Action::Finish
                                           : Action::Skip;
    controller_.action(action, monitor.epoch(),
                       reinterpret_cast<uintptr_t>(GetForegroundWindow()));
  } else if (cmd == "quit")
    QTimer::singleShot(0, qApp, &QApplication::quit);
  else if (cmd != "status" && cmd != "focus")
    return {{"error", "unknown command"}};
  QJsonObject reply{
      {"mode", view_.mode},
      {"error", failure_},
      {"deliveries", deliveries_},
      {"reloadPending", pendingReload_},
      {"menuActions", menuActions_},
      {"summary", recent_.summary},
      {"menu", menu_.isVisible()},
      {"barVisible", isVisible()},
      {"fullscreenHidden", visibility_.fullscreenHidden},
      {"ready", ready_},
      {"hwnd", qint64(reinterpret_cast<uintptr_t>(handle()))},
      {"menuHwnd", qint64(reinterpret_cast<uintptr_t>(menu_.handle()))},
      {"previewHwnd", qint64(reinterpret_cast<uintptr_t>(preview_.handle()))},
      {"previewVisible", preview_.isVisible()},
      {"previewText", preview_.text()},
      {"previewPosition", previewPosition_},
      {"foreground",
       qint64(reinterpret_cast<uintptr_t>(GetForegroundWindow()))}};
  if (menu_.isVisible()) {
    auto *button = menu_.findChild<QPushButton *>("wordBookToggle");
    if (button && button->isVisible()) {
      const auto pt = button->mapTo(&menu_, button->rect().center());
      reply["toggleX"] = qRound(pt.x() * menu_.devicePixelRatioF());
      reply["toggleY"] = qRound(pt.y() * menu_.devicePixelRatioF());
    }
  }
  if (cmd == "focus") {
    const auto target = focus();
    reply["focusError"] = QString::fromStdString(target.error);
    reply["password"] = target.password;
    reply["elevated"] = target.elevated;
    reply["epoch"] = static_cast<qint64>(target.epoch);
  }
  return reply;
}
#endif
} // namespace vt
