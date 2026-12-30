#include "config/quick_ops.h"
#include "linux/bar/bar_position.h"
#include "linux/bar/standalone_settings.h"
#include "settings/platform_hooks.h"
#include "settings/settings_dialog.h"
#include "ui/quick_menu_panel.h"
#include "ui/skin_store.h"
#include "ui/ui_style.h"
#include "updater/updater.h"
#include <LayerShellQt/Window>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QNetworkProxyFactory>
#include <QPainter>
#include <QPointer>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QWindow>
#include <algorithm>
using Layer = LayerShellQt::Window;
static const QString service = QStringLiteral("org.fcitx.VoiceType");
static const QString path = QStringLiteral("/VoiceType");

static bool fcitxIdle() {
  auto bus = QDBusConnection::sessionBus();
  QDBusReply<QString> state =
      bus.call(QDBusMessage::createMethodCall(service, path, service, "State"),
               QDBus::Block, 500);
  if (state.isValid())
    return state.value() == "idle";
  auto query = QDBusMessage::createMethodCall(
      "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
      "NameHasOwner");
  query << service;
  QDBusReply<bool> owner = bus.call(query, QDBus::Block, 500);
  return owner.isValid() && !owner.value();
}

class Bar : public QWidget {
  Q_OBJECT
  Q_CLASSINFO("D-Bus Interface", "org.fcitx.VoiceType.Bar")
  QDBusConnection bus = QDBusConnection::sessionBus();
  QDBusServiceWatcher watcher{service, bus,
                              QDBusServiceWatcher::WatchForOwnerChange};
  QSettings settings;
  const QString config =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
      "/VoiceType/";
  const QString fcitxConfig =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
      "/fcitx5/conf/voicetype.conf";
  QWidget preview{nullptr, Qt::FramelessWindowHint | Qt::Tool |
                               Qt::WindowDoesNotAcceptFocus |
                               Qt::WindowTransparentForInput};
  QPoint position, press;
  QString pressedMode;
  BarLayout row;
  BarView view;
  QElapsedTimer elapsed;
  QTimer clock, hint, notice;
  QString noticeText;
  RecentComparison recent;

  QWidget quickMenu{nullptr, Qt::FramelessWindowHint |
                                 Qt::WindowDoesNotAcceptFocus | Qt::Tool};

  SkinStore skins{settings, config};
  QPointer<SettingsDialog> activeSettings;
  WebDavSync cloud{config};
  vt::UpdateManager updater{settings, this};

  void syncBarLabels() {
    view.polish = vt::readPolishEnabled(config).value_or(false);
    const auto profiles = vt::readQuickProfiles(config);
    QString label;
    if (!view.polish) {
      label = QStringLiteral("原文");
    } else {
      for (const auto &p : profiles) {
        if (p.active) {
          label = compactProfileName(p.name);
          break;
        }
      }
      if (label.isEmpty())
        label = QStringLiteral("未配置");
    }
    view.profileLabel = label;
  }

  void resizeBar() {
    pressedMode.clear();
    preview.hide();
    syncBarLabels();
    view.notice = notice.isActive() ? noticeText : QString();
    row = skins.current().layout(view);
    setFixedSize(row.size);
    Layer::get(windowHandle())->setDesiredSize(size());
    position = place(
        *this, {screen(), settings.value("position", position).toPoint()});
  }

  void applyQuickMenuStyle() {
    quickMenu.setStyleSheet(
        vt::quickMenuStyleSheet(VoiceConfig(config).theme(settings)));
    quickMenu.setFont(vt::uiFont(10.0));
    vt::applyAppFont(*qApp);
  }

  void setupQuickMenu() {
    quickMenu.setAttribute(Qt::WA_ShowWithoutActivating);
    quickMenu.setAttribute(Qt::WA_TranslucentBackground);
    auto *outer = new QVBoxLayout(&quickMenu);
    outer->setContentsMargins(0, 0, 0, 0);
    quickMenu.winId();
    auto *panel = Layer::get(quickMenu.windowHandle());
    panel->setScope("voicetype-menu");
    panel->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorLeft);
    panel->setLayer(Layer::LayerTop);
    panel->setExclusiveZone(-1);
    panel->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);

    connect(&skins, &SkinStore::changed, this, &Bar::resizeBar);
  }

  void togglePolishFlag() {
    const auto on = vt::readPolishEnabled(config);
    if (on && !*on && !vt::hasActiveProfile(config)) {
      openSettings(SettingsDialog::PolishPage);
      return;
    }
    QString error;
    if (!on || !vt::togglePolishEnabled(config, !*on, error)) {
      message("切换失败");
      return;
    }
    resizeBar();
    if (quickMenu.isVisible())
      QTimer::singleShot(0, this, [this] {
        if (quickMenu.isVisible())
          showQuickMenu();
      });
  }

  void populateQuickMenu() {
    if (auto *item = quickMenu.layout()->takeAt(0)) {
      item->widget()->hide();
      item->widget()->deleteLater();
      delete item;
    }
    applyQuickMenuStyle();
    const auto book = vt::readWordBookEnabled(config);
    auto *card = new vt::QuickMenuPanel(
        quickMenu, {view.mode != "offline", view.polish, book,
                    vt::readQuickProfiles(config), recent.summary});
    quickMenu.layout()->addWidget(card);
    connect(card, &vt::QuickMenuPanel::closeRequested, &quickMenu,
            &QWidget::hide);
    connect(card, &vt::QuickMenuPanel::polishRequested, this,
            &Bar::togglePolishFlag);
    connect(card, &vt::QuickMenuPanel::wordBookRequested, this, [this, book] {
      if (!book)
        return openSettings(SettingsDialog::WordBookPage);
      QString error;
      if (!vt::toggleWordBookEnabled(config, !*book, error))
        return message("错词本切换失败");
      showQuickMenu();
    });
    connect(card, &vt::QuickMenuPanel::profileRequested, this,
            [this](const QuickProfileItem &p) {
              if (!p.configured)
                return openSettings(SettingsDialog::PolishPage);
              QString error;
              if (!vt::switchActivePolishProfile(config, p.id, error))
                return message("切换实例失败");
              resizeBar();
              showQuickMenu();
            });
    connect(card, &vt::QuickMenuPanel::compareRequested, this,
            [this] { openSettings(SettingsDialog::ComparePage); });
    connect(card, &vt::QuickMenuPanel::updateRequested, this, [this] {
      quickMenu.hide();
      updater.checkForUpdates(false);
    });
    connect(card, &vt::QuickMenuPanel::settingsRequested, this,
            [this] { openSettings(SettingsDialog::GeneralPage); });
  }
  void showQuickMenu() {
    populateQuickMenu();
    constexpr int menuWidth = 284;
    quickMenu.setMinimumHeight(0);
    quickMenu.setMaximumHeight(QWIDGETSIZE_MAX);
    quickMenu.setFixedWidth(menuWidth);
    quickMenu.adjustSize();
    const QSize menuSize(menuWidth, quickMenu.sizeHint().height());
    quickMenu.setFixedSize(menuSize);
    Layer::get(quickMenu.windowHandle())->setDesiredSize(menuSize);

    int x = position.x();
    int y = position.y() - menuSize.height() - 8;
    if (y < 8)
      y = position.y() + height() + 8;
    place(quickMenu, {screen(), {x, y}});
    quickMenu.show();
  }

  void toggleQuickMenu() {
    if (quickMenu.isVisible())
      quickMenu.hide();
    else
      showQuickMenu();
  }

  static void setupBarWindow(QWidget &window) {
    window.setAttribute(Qt::WA_TranslucentBackground);
    window.setAttribute(Qt::WA_ShowWithoutActivating);
    window.winId();
    auto *layer = Layer::get(window.windowHandle());
    layer->setScope("voicetype-bar");
    layer->setLayer(Layer::LayerTop);
    layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorLeft);
    layer->setExclusiveZone(-1);
    layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
  }

  static QPoint place(QWidget &window, BarPosition target) {
    // Layer-shell binds the output at surface creation.
    const bool switching = window.screen() != target.screen;
    const bool remap = switching && window.isVisible();
    if (switching) {
      window.hide();
      window.setScreen(target.screen);
    }
    const QPoint p = target.bounded(window.size());
    auto *layer = Layer::get(window.windowHandle());
    layer->setMargins({p.x(), p.y(), 0, 0});
    if (remap)
      window.show();
    window.update();
    return p;
  }

  void request(const QString &method) {
    auto msg = QDBusMessage::createMethodCall(service, path, service, method);
    auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(msg, 2000), this);
    connect(pending, &QDBusPendingCallWatcher::finished, this,
            [this, method, pending] {
              pending->deleteLater();
              if (pending->isError()) {
                state("offline");
              } else if (method == "State") {
                state(pending->reply().arguments().first().toString());
              } else if (method == "Toggle" &&
                         !pending->reply().arguments().first().toBool()) {
                state("focus");
                hint.start(1800);
              }
            });
  }

private slots:
  void state(const QString &next) {
    view.mode = next;
    hint.stop();
    notice.stop();
    quickMenu.hide();
    if (view.mode == "recording") {
      elapsed.start();
      view.peaks.fill(0);
      clock.start(250);
    } else {
      clock.stop();
    }
    resizeBar();
    setAccessibleName(view.mode == "recording"   ? "停止语音输入"
                      : view.mode == "polishing" ? "跳过润色，保留本地纠错"
                                                 : "语音输入与 AI 润色");
  }

  void message(const QString &text) {
    state(text);
    hint.start(1500);
  }

  void delivered(const QString &raw, const QString &text, const QString &reason,
                 uint ms) {
    recent = RecentComparison::fromDelivery(raw, text, reason, ms);
    if (activeSettings)
      activeSettings->setRecentComparison(recent);
    if (view.mode == "idle" && reason != "raw") {
      noticeText = recent.summary;
      notice.start(recent.polishFailed ? 6000 : 2600);
      resizeBar();
    }
  }

  void level(int value) {
    if (view.mode != "recording")
      return;
    pushAudioLevel(view, value);
    update();
  }

public:
  Bar()
      : QWidget(nullptr, Qt::FramelessWindowHint |
                             Qt::WindowDoesNotAcceptFocus | Qt::Tool) {
    setupBarWindow(*this);
    cloud.canApply = [this] {
      return fcitxIdle() && (!activeSettings || activeSettings->canApplySync());
    };
    connect(&cloud, &WebDavSync::applied, this, [this] {
      notifyFcitxReload();
      resizeBar();
    });
    connect(&cloud, &WebDavSync::finished, this,
            [this](const QString &error, const QString &warning) {
              const QString text = !error.isEmpty() ? error : warning;
              if (text.isEmpty()) {
                if (notice.isActive() &&
                    noticeText.startsWith(QStringLiteral("云同步："))) {
                  notice.stop();
                  noticeText.clear();
                  resizeBar();
                }
                return;
              }
              if (!activeSettings &&
                  (view.mode == "idle" || view.mode == "offline")) {
                noticeText = QStringLiteral("云同步：%1").arg(text).left(26);
                notice.start(5000);
                resizeBar();
              }
            });
    QTimer::singleShot(2000, this, [this] { cloud.sync(); });
    setCursor(Qt::PointingHandCursor);
    preview.installEventFilter(this);
    auto watchScreen = [this](QScreen *s) {
      connect(s, &QScreen::geometryChanged, this, [this, s] {
        if (s == screen())
          resizeBar();
      });
    };
    const auto output = settings.value("screen").toString();
    for (auto *s : qApp->screens()) {
      watchScreen(s);
      if (!output.isEmpty() && s->name() == output)
        setScreen(s);
    }
    position = {screen()->size().width() / 2 - 80,
                screen()->size().height() - 116};
    connect(qApp, &QGuiApplication::screenAdded, this, watchScreen);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) {
      if (s == screen() && qApp->primaryScreen()) {
        hide();
        quickMenu.hide();
        setScreen(qApp->primaryScreen());
        resizeBar();
        show();
      } else if (preview.isVisible()) {
        resizeBar();
      }
    });
    connect(&clock, &QTimer::timeout, this, qOverload<>(&Bar::update));
    setupQuickMenu();
    notice.setSingleShot(true);
    connect(&notice, &QTimer::timeout, this, &Bar::resizeBar);
    hint.setSingleShot(true);
    connect(&hint, &QTimer::timeout, this, [this] { request("State"); });
    connect(&watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
            [this] { request("State"); });
    bus.connect(service, path, service, "Changed", this, SLOT(state(QString)));
    bus.connect(service, path, service, "Delivered", this,
                SLOT(delivered(QString, QString, QString, uint)));
    bus.connect(service, path, service, "Level", this, SLOT(level(int)));
    connect(&updater, &vt::UpdateManager::updateAvailable, this,
            [this](const vt::ReleaseInfo &info, bool silent) {
              const bool busy = view.mode == "recording" ||
                                view.mode == "finishing" ||
                                view.mode == "polishing";
              if (busy) {
                if (!silent)
                  message(QStringLiteral("有新版本 v%1").arg(info.version));
                return;
              }
              if (silent && activeSettings)
                return;
              updater.showUpdateDialog(info, activeSettings.data());
            });
    connect(&updater, &vt::UpdateManager::upToDate, this,
            [this](const QString &ver, bool silent) {
              if (!silent)
                message(QStringLiteral("已是最新版 v%1").arg(ver));
            });
    connect(&updater, &vt::UpdateManager::checkFailed, this,
            [this](const QString &, bool silent) {
              if (!silent)
                message(QStringLiteral("检查更新失败"));
            });
    bus.registerObject("/Bar", this, QDBusConnection::ExportScriptableSlots);
    state("offline");
    request("State");
    if (settings.value("updates/autoCheck", true).toBool()) {
      QTimer::singleShot(5000, this, [this] { updater.checkForUpdates(true); });
    }
  }

public slots:
  Q_SCRIPTABLE void OpenSettings() {
    QTimer::singleShot(0, this,
                       [this] { openSettings(SettingsDialog::GeneralPage); });
  }

private:
  void openSettings(SettingsDialog::Page page, const QString &picked = {}) {
    quickMenu.hide();
    if (activeSettings) {
      activeSettings->selectPage(page, picked);
      activeSettings->raise();
      activeSettings->activateWindow();
      return;
    }
    SettingsDialog dialog(settings, config, fcitxConfig, view.mode != "offline",
                          recent);
    activeSettings = &dialog;
    dialog.attachSync(cloud);
    connect(&dialog, &SettingsDialog::skinChanged, &skins, &SkinStore::reload);
    connect(&dialog, &SettingsDialog::comparisonCleared, this, [this] {
      recent = {};
      notice.stop();
      resizeBar();
    });
    connect(&dialog, &SettingsDialog::comparisonUpdated, this,
            [this](const RecentComparison &updated) { recent = updated; });
    connect(&dialog, &SettingsDialog::settingsApplied, this, [this] {
      resizeBar();
      request("State");
    });
    dialog.selectPage(page, picked);
    dialog.exec();
    activeSettings = nullptr;
    resizeBar();
  }

public:
  void mousePressEvent(QMouseEvent *e) override {
    if (preview.isVisible())
      return;
    press = e->pos();
    pressedMode = view.mode;
  }
  bool isDrag(QPoint point) const {
    return preview.isVisible() || (point - press).manhattanLength() >=
                                      QApplication::startDragDistance();
  }
  void mouseMoveEvent(QMouseEvent *e) override {
    if (!(e->buttons() & Qt::LeftButton) || pressedMode != view.mode ||
        !isDrag(e->pos()))
      return;
    quickMenu.hide();
    // Keep the source mapped and stationary for the implicit Wayland grab.
    if (!preview.isVisible()) {
      if (!preview.windowHandle())
        setupBarWindow(preview);
      preview.setFixedSize(size());
      Layer::get(preview.windowHandle())->setDesiredSize(size());
      update();
    }
    place(preview, BarPosition{screen(), position}.dragged(e->pos(), press));
    preview.show();
  }
  void mouseReleaseEvent(QMouseEvent *e) override {
    if (pressedMode != view.mode)
      return;
    const bool compact = view.mode == "idle" || view.mode == "offline";
    if (e->button() == Qt::RightButton && !preview.isVisible() && compact) {
      toggleQuickMenu();
      return;
    }
    if (e->button() != Qt::LeftButton)
      return;
    if (isDrag(e->pos())) {
      preview.hide();
      const auto drop =
          BarPosition{screen(), position}.dragged(e->pos(), press);
      position = place(*this, drop);
      settings.setValue("position", position);
      settings.setValue("screen", drop.screen->name());
    } else if (compact && row.settings.contains(press)) {
      openSettings(SettingsDialog::GeneralPage);
    } else if (compact && row.profile.contains(press)) {
      toggleQuickMenu();
    } else if (compact && row.notice.contains(press)) {
      openSettings(noticeText.startsWith(QStringLiteral("云同步："))
                       ? SettingsDialog::SyncPage
                       : SettingsDialog::ComparePage);
    } else if (view.mode == "offline") {
      request("State");
    } else if (pressedMode == "idle" && row.polish.contains(press)) {
      togglePolishFlag();
    } else if ((view.mode == "recording" || view.mode == "finishing" ||
                view.mode == "polishing") &&
               row.cancel.contains(press)) {
      request("Cancel");
    } else if (view.mode == "idle" || view.mode == "recording" ||
               view.mode == "polishing") {
      request("Toggle");
    }
  }

  bool eventFilter(QObject *watched, QEvent *event) override {
    if (watched == &preview && event->type() == QEvent::Paint) {
      paintBar(preview);
      return true;
    }
    return QWidget::eventFilter(watched, event);
  }
  void paintEvent(QPaintEvent *) override {
    if (preview.isVisible())
      preview.update();
    else
      paintBar(*this);
  }
  void paintBar(QWidget &window) {
    QPainter p(&window);
    if (view.mode == "recording")
      view.seconds = elapsed.elapsed() / 1000;
    skins.current().paint(p, row, view);
  }
};

int main(int argc, char **argv) {
  vt::configureHighDpi();
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  app.setOrganizationName("VoiceType");
  app.setApplicationName("voicetype-bar");
  vt::applyAppFont(app);
  QNetworkProxyFactory::setUseSystemConfiguration(true);
  const bool wantSettings = app.arguments().contains("--settings");
  if (wantSettings) {
    auto call = QDBusMessage::createMethodCall(
        "org.fcitx.VoiceType.Bar", "/Bar", "org.fcitx.VoiceType.Bar",
        "OpenSettings");
    const auto reply =
        QDBusConnection::sessionBus().call(call, QDBus::Block, 1000);
    if (reply.type() != QDBusMessage::ErrorMessage)
      return 0;
    const auto stateReply = QDBusConnection::sessionBus().call(
        QDBusMessage::createMethodCall(service, path, service, "State"),
        QDBus::Block, 500);
    const bool pluginUp = stateReply.type() != QDBusMessage::ErrorMessage;
    QSettings settings;
    const QString cfg =
        QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    SettingsDialog dialog(settings, cfg + "/VoiceType/",
                          cfg + "/fcitx5/conf/voicetype.conf", pluginUp);
    WebDavSync cloud(cfg + "/VoiceType/");
    cloud.canApply = fcitxIdle;
    QObject::connect(&cloud, &WebDavSync::applied, notifyFcitxReload);
    runStandaloneSettings(dialog, cloud);
    return 0;
  }
  if (!app.platformName().startsWith("wayland"))
    return 1;
  if (!QDBusConnection::sessionBus().registerService("org.fcitx.VoiceType.Bar"))
    return 0;
  Bar bar;
  bar.show();
  return app.exec();
}
#include "bar.moc"
