#include "barposition.h"
#include "skinpicker.h"
#include "wordbook.h"
#include <LayerShellQt/Window>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QStackedLayout>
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

class Bar : public QWidget {
  Q_OBJECT
  QDBusConnection bus = QDBusConnection::sessionBus();
  QDBusServiceWatcher watcher{service, bus,
                              QDBusServiceWatcher::WatchForOwnerChange};
  QSettings settings;
  const QString config =
      QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
      "/VoiceType/";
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
  QString summary;
  QWidget comparison{nullptr, Qt::FramelessWindowHint |
                                  Qt::WindowDoesNotAcceptFocus | Qt::Tool};
  QLabel title;
  Transcript before;
  QPlainTextEdit after;

  SkinPicker picker{settings, config + "themes"};
  QStackedLayout *pages;

  void resizeBar() {
    pressedMode.clear();
    preview.hide();
    view.notice = notice.isActive() ? summary : QString();
    row = picker.current().layout(view);
    setFixedSize(row.size);
    Layer::get(windowHandle())->setDesiredSize(size());
    position = place(
        *this, {screen(), settings.value("position", position).toPoint()});
  }

  void setupComparison() {
    comparison.setAttribute(Qt::WA_ShowWithoutActivating);
    comparison.setObjectName("comparison");
    auto *outer = new QVBoxLayout(&comparison);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *card = new QWidget;
    card->setObjectName("card");
    outer->addWidget(card);
    auto applySkin = [this] {
      comparison.setStyleSheet(picker.current().panelStyle());
      resizeBar();
    };
    connect(&picker, &SkinPicker::changed, this, applySkin);
    applySkin();
    card->setAttribute(Qt::WA_StyledBackground);
    comparison.setAttribute(Qt::WA_TranslucentBackground);
    pages = new QStackedLayout(card);
    auto *details = new QWidget;
    pages->addWidget(details);
    pages->addWidget(&picker);
    auto *layout = new QVBoxLayout(details);
    layout->setContentsMargins(18, 16, 18, 18);
    layout->setSpacing(9);
    auto *row = new QHBoxLayout;
    layout->addLayout(row);
    title.setObjectName("title");
    row->addWidget(&title, 1);
    auto *skins = new QPushButton("皮肤");
    row->addWidget(skins);
    connect(skins, &QPushButton::clicked, this, [this] {
      picker.reload();
      pages->setCurrentWidget(&picker);
    });
    connect(&picker, &SkinPicker::back, this,
            [this] { pages->setCurrentIndex(0); });
    auto *book = new QPushButton("错词本");
    row->addWidget(book);
    connect(book, &QPushButton::clicked, this, [this] {
      const auto picked = before.picked();
      before.setExtraSelections({});
      comparison.hide();
      WordBook editor(config, picked);
      editor.exec();
    });
    auto *clear = new QPushButton("清除");
    auto *close = new QPushButton("关闭");
    row->addWidget(clear);
    row->addWidget(close);
    connect(close, &QPushButton::clicked, &comparison, &QWidget::hide);
    connect(clear, &QPushButton::clicked, this, [this] {
      comparison.hide();
      summary.clear();
      before.setExtraSelections({});
      before.clear();
      after.clear();
      notice.stop();
      resizeBar();
    });
    for (auto *box : {static_cast<QPlainTextEdit *>(&before), &after}) {
      const QString name = box == &before
                               ? "语音识别原文 · 拖选错词后点「错词本」"
                               : "实际上屏文字";
      layout->addWidget(new QLabel(name));
      box->setReadOnly(true);
      box->setUndoRedoEnabled(false);
      box->setTextInteractionFlags(Qt::NoTextInteraction);
      box->setAccessibleName(name);
      layout->addWidget(box, 1);
    }
    comparison.setFixedSize(580, 420);
    comparison.winId();
    auto *panel = Layer::get(comparison.windowHandle());
    panel->setScope("voicetype-compare");
    panel->setAnchors(Layer::AnchorNone);
    panel->setDesiredSize(comparison.size());
    panel->setLayer(Layer::LayerOverlay);
    panel->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
  }

  void toggleComparison() {
    if (comparison.isVisible()) {
      comparison.hide();
    } else {
      pages->setCurrentIndex(0);
      title.setText(summary.isEmpty() ? "暂无听写记录" : summary);
      comparison.setScreen(screen());
      comparison.show();
    }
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
    comparison.hide();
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
    before.setExtraSelections({});
    before.setPlainText(raw);
    after.setPlainText(text);
    const bool corrected = reason.startsWith("corrected:");
    const auto result = reason.section(':', -1);
    summary = labels.value(result, "已用原文");
    if (corrected) {
      summary = result == "raw" || result == "unchanged"
                    ? "错词已纠正"
                    : "已纠错 · " + summary;
    }
    if (result != "raw" && result != "draft") {
      if (!corrected && result != "edited" && result != "unchanged")
        summary += " · 已用原文";
      summary += QString(" · %1 秒").arg(ms / 1000.0, 0, 'f', 2);
    }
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
    position = {screen()->size().width() / 2 - 33,
                screen()->size().height() - 116};
    connect(qApp, &QGuiApplication::screenAdded, this, watchScreen);
    connect(qApp, &QGuiApplication::screenRemoved, this, [this](QScreen *s) {
      if (s == screen() && qApp->primaryScreen()) {
        hide();
        setScreen(qApp->primaryScreen());
        resizeBar();
        show();
      } else if (preview.isVisible()) {
        resizeBar();
      }
    });
    connect(&clock, &QTimer::timeout, this, qOverload<>(&Bar::update));
    setupComparison();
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
    state("offline");
    request("State");
  }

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
    if (e->button() == Qt::RightButton && !preview.isVisible() &&
        (view.mode == "idle" || view.mode == "offline")) {
      toggleComparison();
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
    } else if (view.mode == "offline") {
      request("State");
    } else if (pressedMode == "idle" && row.notice.contains(press)) {
      toggleComparison();
    } else if (pressedMode == "idle" && row.polish.contains(press)) {
      if (enabled.exists()) {
        if (!enabled.remove())
          message("切换失败");
      } else if (!QFile::exists(config + "ark.json")) {
        message("请先配置方舟");
      } else if (enabled.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        enabled.close();
      } else {
        message("切换失败");
      }
      update();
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
  if (!app.platformName().startsWith("wayland"))
    return 1;
  if (!QDBusConnection::sessionBus().registerService("org.fcitx.VoiceType.Bar"))
    return 0;
  Bar bar;
  bar.show();
  return app.exec();
}
#include "bar.moc"
