#include "barposition.h"
#include "settingsdialog.h"
#include "skinpicker.h"
#include <LayerShellQt/Window>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QFile>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include <cmath>

using Layer = LayerShellQt::Window;
static const QString service = QStringLiteral("org.fcitx.VoiceType");
static const QString path = QStringLiteral("/VoiceType");

static QString compactProfileName(QString name) {
  name.remove(QStringLiteral("（默认）"));
  name.remove(QStringLiteral("(默认)"));
  return name.trimmed();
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
  QFile enabled{config + "polish.enabled"};
  QWidget preview{nullptr, Qt::FramelessWindowHint | Qt::Tool |
                               Qt::WindowDoesNotAcceptFocus |
                               Qt::WindowTransparentForInput};
  QPoint position, press;
  QString pressedMode;
  BarLayout row;
  BarView view;
  QElapsedTimer elapsed;
  QTimer clock, hint, notice;
  RecentComparison recent;

  QWidget quickMenu{nullptr, Qt::FramelessWindowHint |
                                 Qt::WindowDoesNotAcceptFocus | Qt::Tool};
  QVBoxLayout *quickMenuBody = nullptr;

  SkinPicker picker{settings, config + "themes"};
  QPointer<SettingsDialog> activeSettings;

  void syncBarLabels() {
    view.polish = enabled.exists();
    const auto profiles = SettingsDialog::readQuickProfiles(config);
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
    view.notice = notice.isActive() ? recent.summary : QString();
    row = picker.current().layout(view);
    setFixedSize(row.size);
    Layer::get(windowHandle())->setDesiredSize(size());
    position = place(
        *this, {screen(), settings.value("position", position).toPoint()});
  }

  void applyQuickMenuStyle() {
    const bool dark = SettingsDialog::resolveDarkTheme(settings);
    const QString bg = dark ? "#161920" : "#ffffff";
    const QString border = dark ? "#2a303d" : "#e2e6ec";
    const QString divider = dark ? "#232834" : "#eef0f4";
    const QString text = dark ? "#f4f4f5" : "#18181b";
    const QString muted = dark ? "#9ca3af" : "#64748b";
    const QString hover = dark ? "#212734" : "#f3f5f8";
    const QString accent = dark ? "#3b82f6" : "#2563eb";
    const QString accentSoft = dark ? "#172554" : "#eff6ff";
    const QString readyBg = dark ? "#052e16" : "#ecfdf5";
    const QString readyText = dark ? "#4ade80" : "#047857";
    const QString offBg = dark ? "#242936" : "#f1f5f9";

    quickMenu.setStyleSheet(QStringLiteral(
        "QFrame#quickCard{background:%1;border:1px solid %2;border-radius:12px;}"
        "QLabel{color:%4;background:transparent;font-family:'Inter','Noto Sans CJK SC','Sans Serif';font-size:12.5px;}"
        "QLabel#menuTitle{font-size:13px;font-weight:600;}"
        "QLabel[muted=\"true\"]{color:%5;font-size:11.5px;}"
        "QLabel[section=\"true\"]{color:%5;font-size:11px;font-weight:600;padding:2px 6px;}"
        "QLabel[pill=\"on\"]{background:%9;color:%10;border-radius:8px;padding:1px 7px;font-size:11px;font-weight:600;}"
        "QLabel[pill=\"off\"]{background:%11;color:%5;border-radius:8px;padding:1px 7px;font-size:11px;}"
        "QFrame#divider{background:%3;max-height:1px;min-height:1px;border:0;}"
        "QPushButton[menuRow=\"true\"]{background:transparent;color:%4;border:0;border-radius:8px;padding:6px 8px;text-align:left;font-size:12.5px;}"
        "QPushButton[menuRow=\"true\"]:hover{background:%6;}"
        "QPushButton[menuRow=\"true\"][active=\"true\"]{background:%8;color:%7;font-weight:600;}"
        "QPushButton#closeBtn{background:transparent;color:%5;border:0;border-radius:6px;padding:2px 6px;font-size:13px;}"
        "QPushButton#closeBtn:hover{background:%6;color:%4;}"
        "QPushButton#openSettingsBtn{background:%7;color:#ffffff;border:0;border-radius:8px;padding:7px 12px;font-size:12.5px;font-weight:600;}"
        "QPushButton#openSettingsBtn:hover{background:%12;}")
                                .arg(bg, border, divider, text, muted, hover,
                                     accent, accentSoft, readyBg)
                                .arg(readyText, offBg,
                                     dark ? "#60a5fa" : "#1d4ed8"));
  }

  void setupQuickMenu() {
    quickMenu.setAttribute(Qt::WA_ShowWithoutActivating);
    quickMenu.setAttribute(Qt::WA_TranslucentBackground);
    auto *outer = new QVBoxLayout(&quickMenu);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *card = new QFrame;
    card->setObjectName("quickCard");
    outer->addWidget(card);
    quickMenuBody = new QVBoxLayout(card);
    quickMenuBody->setContentsMargins(10, 10, 10, 10);
    quickMenuBody->setSpacing(4);

    quickMenu.winId();
    auto *panel = Layer::get(quickMenu.windowHandle());
    panel->setScope("voicetype-menu");
    panel->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorLeft);
    panel->setLayer(Layer::LayerOverlay);
    panel->setExclusiveZone(-1);
    panel->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);

    connect(&picker, &SkinPicker::changed, this, &Bar::resizeBar);
  }

  void addMenuDivider() {
    auto *line = new QFrame;
    line->setObjectName("divider");
    quickMenuBody->addWidget(line);
  }

  QPushButton *addToggleMenuRow(const QString &title, bool on,
                                const QString &stateText) {
    auto *btn = new QPushButton;
    btn->setProperty("menuRow", true);
    btn->setFocusPolicy(Qt::NoFocus);
    btn->setCursor(Qt::PointingHandCursor);
    btn->setMinimumHeight(32);
    auto *hl = new QHBoxLayout(btn);
    hl->setContentsMargins(8, 4, 8, 4);
    hl->setSpacing(8);
    auto *lbl = new QLabel(title);
    lbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *pill = new QLabel(stateText);
    pill->setProperty("pill", on ? "on" : "off");
    pill->setAttribute(Qt::WA_TransparentForMouseEvents);
    hl->addWidget(lbl, 1);
    hl->addWidget(pill);
    quickMenuBody->addWidget(btn);
    return btn;
  }

  void togglePolishFlag() {
    if (enabled.exists()) {
      if (!enabled.remove()) {
        message("切换失败");
        return;
      }
    } else if (!QFile::exists(config + "ark.json")) {
      openSettings(SettingsDialog::PolishPage);
      return;
    } else if (enabled.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
      enabled.close();
    } else {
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
    while (QLayoutItem *it = quickMenuBody->takeAt(0)) {
      if (auto *w = it->widget()) {
        w->hide();
        w->setParent(nullptr);
        w->deleteLater();
      }
      delete it;
    }
    applyQuickMenuStyle();

    // Header
    auto *headRow = new QWidget;
    auto *hl = new QHBoxLayout(headRow);
    hl->setContentsMargins(6, 2, 2, 4);
    hl->setSpacing(6);
    auto *title = new QLabel("VoiceType 快捷设置");
    title->setObjectName("menuTitle");
    auto *statusDot = new QLabel(view.mode == "offline" ? "离线" : "就绪");
    statusDot->setProperty("pill", view.mode == "offline" ? "off" : "on");
    auto *closeBtn = new QPushButton("×");
    closeBtn->setObjectName("closeBtn");
    closeBtn->setFocusPolicy(Qt::NoFocus);
    closeBtn->setCursor(Qt::PointingHandCursor);
    connect(closeBtn, &QPushButton::clicked, &quickMenu, &QWidget::hide);
    hl->addWidget(title);
    hl->addWidget(statusDot);
    hl->addStretch(1);
    hl->addWidget(closeBtn);
    quickMenuBody->addWidget(headRow);

    addMenuDivider();

    // Quick toggles
    const bool polishOn = enabled.exists();
    auto *polishRow =
        addToggleMenuRow("AI 文本润色", polishOn, polishOn ? "已开启" : "已关闭");
    connect(polishRow, &QPushButton::clicked, this, [this] {
      togglePolishFlag();
      QTimer::singleShot(0, this, [this] {
        if (quickMenu.isVisible())
          showQuickMenu();
      });
    });

    const auto wbState = SettingsDialog::readWordBookEnabled(config);
    const bool wbOn = wbState.value_or(false);
    auto *wbRow = addToggleMenuRow(
        "本地错词本", wbOn,
        !wbState ? "配置异常" : (wbOn ? "已开启" : "已关闭"));
    connect(wbRow, &QPushButton::clicked, this, [this, wbState, wbOn] {
      if (!wbState) {
        openSettings(SettingsDialog::WordBookPage);
        return;
      }
      QString err;
      if (!SettingsDialog::toggleWordBookEnabled(config, !wbOn, err))
        message("错词本切换失败");
      QTimer::singleShot(0, this, [this] {
        if (quickMenu.isVisible())
          showQuickMenu();
      });
    });

    // Quick polish instance switcher
    const QFontMetrics fm(font());
    const auto profiles = SettingsDialog::readQuickProfiles(config);
    if (!profiles.isEmpty()) {
      addMenuDivider();
      auto *sec = new QLabel("润色模型实例");
      sec->setProperty("section", true);
      quickMenuBody->addWidget(sec);
      for (const auto &p : profiles) {
        auto *btn = new QPushButton;
        btn->setProperty("menuRow", true);
        btn->setProperty("active", p.active);
        btn->setFocusPolicy(Qt::NoFocus);
        btn->setCursor(Qt::PointingHandCursor);
        btn->setMinimumHeight(30);
        const QString rawSub =
            p.configured ? p.model : QStringLiteral("未配置");
        btn->setToolTip(p.name + " · " + rawSub);
        auto *rowLayout = new QHBoxLayout(btn);
        rowLayout->setContentsMargins(8, 3, 8, 3);
        rowLayout->setSpacing(6);
        auto *mark = new QLabel(p.active ? "✓" : " ");
        mark->setFixedWidth(12);
        mark->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *name = new QLabel(fm.elidedText(p.name, Qt::ElideRight, 118));
        name->setAttribute(Qt::WA_TransparentForMouseEvents);
        auto *sub = new QLabel(fm.elidedText(rawSub, Qt::ElideRight, 102));
        sub->setProperty("muted", true);
        sub->setAttribute(Qt::WA_TransparentForMouseEvents);
        rowLayout->addWidget(mark);
        rowLayout->addWidget(name);
        rowLayout->addStretch(1);
        rowLayout->addWidget(sub);
        connect(btn, &QPushButton::clicked, this, [this, p] {
          if (!p.configured) {
            openSettings(SettingsDialog::PolishPage);
            return;
          }
          QString err;
          if (SettingsDialog::switchActivePolishProfile(config, p.id, err)) {
            resizeBar();
            QTimer::singleShot(0, this, [this] {
              if (quickMenu.isVisible())
                showQuickMenu();
            });
          } else {
            message("切换实例失败");
          }
        });
        quickMenuBody->addWidget(btn);
      }
    }

    addMenuDivider();

    // Recent dictation comparison shortcut -> opens unified SettingsDialog ComparePage
    auto *cmpBtn = new QPushButton;
    cmpBtn->setProperty("menuRow", true);
    cmpBtn->setFocusPolicy(Qt::NoFocus);
    cmpBtn->setCursor(Qt::PointingHandCursor);
    cmpBtn->setMinimumHeight(32);
    const QString rawSummary =
        recent.summary.isEmpty() ? QStringLiteral("暂无记录") : recent.summary;
    cmpBtn->setToolTip(rawSummary);
    auto *cmpLayout = new QHBoxLayout(cmpBtn);
    cmpLayout->setContentsMargins(8, 4, 8, 4);
    cmpLayout->setSpacing(8);
    auto *cmpLbl = new QLabel("最近听写对比");
    cmpLbl->setAttribute(Qt::WA_TransparentForMouseEvents);
    auto *cmpMeta = new QLabel(fm.elidedText(rawSummary, Qt::ElideRight, 138));
    cmpMeta->setProperty("muted", true);
    cmpMeta->setAttribute(Qt::WA_TransparentForMouseEvents);
    cmpLayout->addWidget(cmpLbl);
    cmpLayout->addStretch(1);
    cmpLayout->addWidget(cmpMeta);
    connect(cmpBtn, &QPushButton::clicked, this,
            [this] { openSettings(SettingsDialog::ComparePage); });
    quickMenuBody->addWidget(cmpBtn);

    // Primary button: unified modern SettingsDialog
    auto *settingsBtn = new QPushButton("详细设置…");
    settingsBtn->setObjectName("openSettingsBtn");
    settingsBtn->setFocusPolicy(Qt::NoFocus);
    settingsBtn->setCursor(Qt::PointingHandCursor);
    connect(settingsBtn, &QPushButton::clicked, this,
            [this] { openSettings(SettingsDialog::GeneralPage); });
    quickMenuBody->addWidget(settingsBtn);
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
    layer->setLayer(Layer::LayerOverlay);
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
    static const QHash<QString, QString> labels{
        {"edited", "润色完成"},     {"unchanged", "原文无需修改"},
        {"skipped", "跳过润色"},    {"raw", "原文模式"},
        {"draft", "仅收到草稿"},    {"timeout", "润色超时"},
        {"rejected", "未通过检查"}, {"config", "配置异常"},
        {"api", "接口异常"}};
    recent.raw = raw;
    recent.committed = text;
    const bool corrected = reason.startsWith("corrected:");
    const auto result = reason.section(':', -1);
    recent.summary = labels.value(result, "已用原文");
    if (corrected) {
      recent.summary = result == "raw" || result == "unchanged"
                           ? "错词已纠正"
                           : "已纠错 · " + recent.summary;
    }
    if (result != "raw" && result != "draft") {
      if (!corrected && result != "edited" && result != "unchanged")
        recent.summary += " · 已用原文";
      recent.summary += QString(" · %1 秒").arg(ms / 1000.0, 0, 'f', 2);
    }
    if (activeSettings)
      activeSettings->setRecentComparison(recent);
    if (view.mode == "idle" && reason != "raw") {
      notice.start(2600);
      resizeBar();
    }
  }

  void level(int value) {
    if (view.mode != "recording")
      return;
    auto &peaks = view.peaks;
    std::rotate(peaks.begin(), peaks.begin() + 1, peaks.end());
    peaks.back() = qRound(10 * std::sqrt(value / 100.0));
    update();
  }

public:
  Bar()
      : QWidget(nullptr, Qt::FramelessWindowHint |
                             Qt::WindowDoesNotAcceptFocus | Qt::Tool) {
    setupBarWindow(*this);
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
    bus.registerObject("/Bar", this, QDBusConnection::ExportScriptableSlots);
    state("offline");
    request("State");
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
    SettingsDialog dialog(settings, config, fcitxConfig,
                          view.mode != "offline", recent);
    activeSettings = &dialog;
    connect(&dialog, &SettingsDialog::skinChanged, &picker, &SkinPicker::reload);
    connect(&dialog, &SettingsDialog::comparisonCleared, this, [this] {
      recent = {};
      notice.stop();
      resizeBar();
    });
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
    } else if (view.mode == "offline") {
      request("State");
    } else if (pressedMode == "idle" && row.notice.contains(press)) {
      openSettings(SettingsDialog::ComparePage);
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
    view.polish = !row.polish.isEmpty() && enabled.exists();
    if (view.mode == "recording")
      view.seconds = elapsed.elapsed() / 1000;
    picker.current().paint(p, row, view);
  }
};

int main(int argc, char **argv) {
  QApplication app(argc, argv);
  app.setQuitOnLastWindowClosed(false);
  app.setOrganizationName("VoiceType");
  app.setApplicationName("voicetype-bar");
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
    dialog.exec();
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
