#include "win_bar.h"
#include <QApplication>
#include <QFrame>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <shellscalingapi.h>
#include <stdexcept>

namespace vt {
namespace {
constexpr UINT hookMessage = WM_APP + 73;

RECT workArea(HMONITOR display) {
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  GetMonitorInfoW(display, &info);
  return info.rcWork;
}

// Win32 cursor and monitor bounds are physical pixels; Qt layout is logical.
LONG pixels(int logical, HMONITOR display) {
  UINT x = 96, y = 96;
  GetDpiForMonitor(display, MDT_EFFECTIVE_DPI, &x, &y);
  return MulDiv(logical, static_cast<int>(x), 96);
}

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

FloatingWindow::FloatingWindow()
    : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                           Qt::Tool | Qt::WindowDoesNotAcceptFocus) {
  setAttribute(Qt::WA_ShowWithoutActivating);
  setAttribute(Qt::WA_TranslucentBackground);
  winId();
  const auto style = GetWindowLongPtrW(handle(), GWL_EXSTYLE);
  SetWindowLongPtrW(handle(), GWL_EXSTYLE,
                    style | WS_EX_NOACTIVATE | WS_EX_TOPMOST |
                        WS_EX_TOOLWINDOW);
  if (!SetWindowPos(handle(), HWND_TOPMOST, 0, 0, 0, 0,
                    SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                        SWP_FRAMECHANGED) ||
      !(GetWindowLongPtrW(handle(), GWL_EXSTYLE) & WS_EX_NOACTIVATE))
    throw std::runtime_error("无法创建无焦点悬浮窗口");
}

bool FloatingWindow::nativeEvent(const QByteArray &type, void *message,
                                 qintptr *result) {
  if (static_cast<MSG *>(message)->message == WM_MOUSEACTIVATE) {
    *result = MA_NOACTIVATE;
    return true;
  }
  return QWidget::nativeEvent(type, message, result);
}

void FloatingWindow::place(POINT origin, HMONITOR display) {
  const auto area = workArea(display);
  const LONG x =
      std::clamp(origin.x, area.left,
                 std::max(area.left, area.right - pixels(width(), display)));
  const LONG y =
      std::clamp(origin.y, area.top,
                 std::max(area.top, area.bottom - pixels(height(), display)));
  SetWindowPos(handle(), HWND_TOPMOST, x, y, 0, 0, SWP_NOACTIVATE | SWP_NOSIZE);
}

WinBar::WinBar(const QString &dir)
    : WinPlatform(nullptr), dir_(dir), picker_(prefs_, dir + "/themes"),
      updater_(prefs_, this) {
  WinPlatform::window = handle();
  setCursor(Qt::PointingHandCursor);
  connect(&picker_, &SkinPicker::changed, this, &WinBar::refresh);
  connect(&clock_, &QTimer::timeout, this, [this] {
    view_.seconds = static_cast<int>(elapsed_.elapsed() / 1000);
    update();
  });
  notice_.setSingleShot(true);
  connect(&notice_, &QTimer::timeout, this, [this] {
    view_.notice.clear();
    refresh();
  });
  connect(qApp, &QGuiApplication::screenRemoved, this, [this] {
    menu_.hide();
    restorePosition();
  });
  connect(&trayMenu_, &QMenu::aboutToShow, this, &WinBar::populateTray);
  tray_.setContextMenu(&trayMenu_);
  connect(&tray_, &QSystemTrayIcon::activated, this, [this](auto reason) {
    if (reason == QSystemTrayIcon::Trigger) {
      menu_.hide();
      setVisible(!isVisible());
    }
  });
  connect(&updater_, &UpdateManager::updateAvailable, this,
          [this](const ReleaseInfo &info, bool) {
            if (controller_.mode() == HookMode::Idle) {
              updater_.showUpdateDialog(info, nullptr);
            } else if (tray_.isVisible()) {
              tray_.showMessage(
                  "VoiceType",
                  QStringLiteral("发现新版本 v%1，空闲时点击托盘「检查更新」升级")
                      .arg(info.version),
                  QSystemTrayIcon::Information);
            }
          });
  connect(&updater_, &UpdateManager::upToDate, this,
          [this](const QString &ver, bool silent) {
            if (silent)
              return;
            const QString msg =
                QStringLiteral("已是最新版本 v%1").arg(ver);
            view_.notice = msg;
            notice_.start(2600);
            refresh();
            if (!isVisible() && tray_.isVisible())
              tray_.showMessage("VoiceType", msg, QSystemTrayIcon::Information);
          });
  connect(&updater_, &UpdateManager::checkFailed, this,
          [this](const QString &err, bool silent) {
            if (!silent)
              showFailure(err);
          });
  connect(&updater_, &UpdateManager::restartRequiredForUpdate, qApp,
          &QApplication::quit);
  reload();
  tray_.show();
#ifndef VOICETYPE_FIXTURE
  if (prefs_.value("updates/autoCheck", true).toBool()) {
    QTimer::singleShot(5000, this, [this] { updater_.checkForUpdates(true); });
  }
#endif
}

WinBar::~WinBar() {
  hook_.reset();
  controller_.stop();
  delete settings_.data();
}

void WinBar::reload() {
  const VoiceConfig config(dir_);
  const auto general = config.root["general"].toObject();
  const auto key = VoiceConfig::hotkey(general["hotkey"].toString("F8"));
  const auto mode = general["injection_mode"].toString("unicode");
  failure_.clear();
  view_.notice.clear();
  if (!config.error.isEmpty() || !key ||
      (mode != "unicode" && mode != "clipboard")) {
    hook_.reset();
    controller_.reload({}, false);
    ready_ = false;
    showFailure(config.error.isEmpty() ? "请检查快捷键与文本输入方式"
                                       : config.error);
    return;
  }
  if (hook_) {
    hook_->configure(*key);
  } else {
    try {
      hook_ = std::make_unique<WinHotkeyHook>(handle(), hookMessage, monitor,
                                              hookMode, *key);
    } catch (const std::exception &exception) {
      ready_ = false;
      return showFailure(QString::fromUtf8(exception.what()));
    }
  }
  clipboard = mode == "clipboard";
  ready_ = controller_.reload(general["audio_device"].toString().toStdString(),
                              general["audio_pre_roll"].toBool());
  picker_.reload();
  if (!ready_)
    showFailure("请在设置中检查语音引擎、密钥和麦克风");
}

void WinBar::wake(bool settings) {
  if (settings)
    openSettings(SettingsDialog::GeneralPage);
  else {
    show();
    restorePosition();
  }
}

void WinBar::restorePosition() {
  const auto defaultDisplay =
      MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
  const auto area = workArea(defaultDisplay);
  const auto point =
      prefs_
          .value("position", QPoint((area.left + area.right) / 2 - 80,
                                    area.bottom - pixels(116, defaultDisplay)))
          .toPoint();
  POINT origin{point.x(), point.y()};
  place(origin, MonitorFromPoint(origin, MONITOR_DEFAULTTONEAREST));
}

void WinBar::refresh() {
  if (controller_.mode() == HookMode::Idle)
    view_.mode = ready_ ? "idle" : "offline";
  view_.polish = SettingsDialog::readPolishEnabled(dir_).value_or(false);
  view_.profileLabel = view_.polish ? "未配置" : "原文";
  if (view_.polish)
    for (const auto &profile : SettingsDialog::readQuickProfiles(dir_))
      if (profile.active)
        view_.profileLabel = QString(profile.name).remove("（默认）");
  row_ = picker_.current().layout(view_);
  setFixedSize(row_.size);
  if (!dragging_)
    restorePosition();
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
  refresh();
}

void WinBar::level(int value) {
  if (view_.mode != "recording")
    return;
  auto &peaks = view_.peaks;
  std::rotate(peaks.begin(), peaks.begin() + 1, peaks.end());
  peaks.back() = qRound(10 * std::sqrt(value / 100.0));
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
  view_.notice = recent_.summary;
  notice_.start(2600);
  refresh();
}

void WinBar::openSettings(SettingsDialog::Page page) {
  menu_.hide();
  if (!settings_) {
    settings_ = new SettingsDialog(prefs_, dir_, {}, ready_, recent_);
    settings_->setAttribute(Qt::WA_DeleteOnClose);
    connect(settings_, &SettingsDialog::settingsApplied, this, &WinBar::reload);
    connect(settings_, &SettingsDialog::skinChanged, &picker_,
            &SkinPicker::reload);
    connect(settings_, &SettingsDialog::comparisonCleared, this, [this] {
      recent_ = {};
      view_.notice.clear();
      refresh();
    });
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
  if (!SettingsDialog::switchActivePolishProfile(dir_, profile.id, problem))
    return showFailure(problem);
  refresh();
}

void WinBar::togglePolish() {
  if (!view_.polish) {
    const auto profiles = SettingsDialog::readQuickProfiles(dir_);
    if (std::none_of(profiles.begin(), profiles.end(),
                     [](const auto &p) { return p.active && p.configured; }))
      return openSettings(SettingsDialog::PolishPage);
  }
  QString problem;
  if (!SettingsDialog::togglePolishEnabled(dir_, !view_.polish, problem))
    return showFailure(problem);
  refresh();
}

void WinBar::populateTray() {
  trayMenu_.clear();
  trayMenu_.addAction(isVisible() ? "隐藏悬浮条" : "显示悬浮条", this, [this] {
    menu_.hide();
    setVisible(!isVisible());
  });
  auto *polish = trayMenu_.addAction("AI 润色", this, &WinBar::togglePolish);
  polish->setCheckable(true);
  polish->setChecked(view_.polish);
  auto *profiles = trayMenu_.addMenu("切换润色实例");
  for (const auto &p : SettingsDialog::readQuickProfiles(dir_)) {
    auto *action =
        profiles->addAction(p.name, this, [this, p] { selectProfile(p); });
    action->setCheckable(true);
    action->setChecked(p.active);
  }
  if (profiles->isEmpty())
    profiles->addAction("配置实例…", this,
                        [this] { openSettings(SettingsDialog::PolishPage); });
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
  menu_.setStyleSheet(
      SettingsDialog::quickMenuStyle(VoiceConfig(dir_), prefs_));
  menu_.setFont(vt::uiFont(10.0));
  vt::applyAppFont(*qApp);
  auto *card = new QFrame;
  menu_.layout()->addWidget(card);
  card->setObjectName("quickCard");
  auto *body = new QVBoxLayout(card);
  body->setSpacing(4);
  auto add = [this, body](const QString &title, auto callback) {
    auto *button = new QPushButton(title);
    button->setFocusPolicy(Qt::NoFocus);
    button->setProperty("menuRow", true);
    button->setCursor(Qt::PointingHandCursor);
    body->addWidget(button);
    connect(button, &QPushButton::clicked, this, [this, callback] {
      menu_.hide();
      callback();
    });
    return button;
  };
  auto *header = new QHBoxLayout;
  auto *title = new QLabel("VoiceType 快捷设置");
  title->setObjectName("menuTitle");
  header->addWidget(title, 1);
  auto *closeButton = new QPushButton("×");
  closeButton->setObjectName("closeBtn");
  closeButton->setFocusPolicy(Qt::NoFocus);
  connect(closeButton, &QPushButton::clicked, &menu_, &QWidget::hide);
  header->addWidget(closeButton);
  body->addLayout(header);
  add(view_.polish ? "AI 文本润色 · 已开启" : "AI 文本润色 · 已关闭",
      [this] { togglePolish(); });
  const auto book = SettingsDialog::readWordBookEnabled(dir_);
  add(!book ? "错词本配置异常"
            : (*book ? "本地错词本 · 已开启" : "本地错词本 · 已关闭"),
      [this, book] {
        QString problem;
        if (!SettingsDialog::toggleWordBookEnabled(dir_, !book.value_or(false),
                                                   problem))
          showFailure(problem);
      });
  auto *section = new QLabel("润色模型实例");
  section->setProperty("section", true);
  body->addWidget(section);
  for (const auto &p : SettingsDialog::readQuickProfiles(dir_)) {
    const auto label = p.name + " · " + (p.configured ? p.model : "未配置");
    add(fontMetrics().elidedText(label, Qt::ElideRight, 236), [this, p] {
      selectProfile(p);
    })->setProperty("active", p.active);
  }
  add("最近听写对比", [this] { openSettings(SettingsDialog::ComparePage); });
  add("检查更新…", [this] { updater_.checkForUpdates(false); });
  add("详细设置…", [this] { wake(true); })->setObjectName("openSettingsBtn");
  menu_.setFixedWidth(284);
  menu_.adjustSize();
  RECT bar{};
  GetWindowRect(handle(), &bar);
  const auto display = MonitorFromWindow(handle(), MONITOR_DEFAULTTONEAREST);
  const LONG above = bar.top - pixels(menu_.height() + 8, display);
  menu_.place({bar.left, above < workArea(display).top
                             ? bar.bottom + pixels(8, display)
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
  return FloatingWindow::nativeEvent(type, message, result);
}

void WinBar::paintEvent(QPaintEvent *) {
  QPainter painter(this);
  picker_.current().paint(painter, row_, view_);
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
  place({cursor.x - pixels(press_.x(), display),
         cursor.y - pixels(press_.y(), display)},
        display);
}

void WinBar::mouseMoveEvent(QMouseEvent *e) {
  if (!(e->buttons() & Qt::LeftButton))
    return;
  POINT cursor{};
  GetCursorPos(&cursor);
  if (!dragging_ &&
      std::abs(cursor.x - start_.x) + std::abs(cursor.y - start_.y) <
          pixels(QApplication::startDragDistance(),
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
    return openSettings(SettingsDialog::ComparePage);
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
      {"summary", recent_.summary},
      {"menu", menu_.isVisible()},
      {"ready", ready_},
      {"hwnd", qint64(reinterpret_cast<uintptr_t>(handle()))},
      {"menuHwnd", qint64(reinterpret_cast<uintptr_t>(menu_.handle()))},
      {"foreground",
       qint64(reinterpret_cast<uintptr_t>(GetForegroundWindow()))}};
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
