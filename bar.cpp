#include <LayerShellQt/Window>
#include <QApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusServiceWatcher>
#include <QElapsedTimer>
#include <QFile>
#include <QStandardPaths>
#include <QMouseEvent>
#include <QPainter>
#include <QScreen>
#include <QSettings>
#include <QTimer>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include <array>
#include <cmath>

using Layer = LayerShellQt::Window;
static const QString service = QStringLiteral("org.fcitx.VoiceType");
static const QString path = QStringLiteral("/VoiceType");

class Bar : public QWidget {
    Q_OBJECT
    QDBusConnection bus = QDBusConnection::sessionBus();
    QDBusServiceWatcher watcher{service, bus, QDBusServiceWatcher::WatchForOwnerChange};
    QSettings settings;
    const QString config = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + "/VoiceType/";
    QFile enabled{config + "polish.enabled"};
    Layer *layer;
    QPoint position, press;
    bool dragging = false;
    QString mode = "offline";
    QElapsedTimer elapsed;
    QTimer clock, hint;
    std::array<int, 14> peaks{};

    void place(QPoint p) {
        const auto size = screen()->size();
        position = {std::clamp(p.x(), 0, std::max(0, size.width() - width())),
                    std::clamp(p.y(), 0, std::max(0, size.height() - height()))};
        layer->setMargins({position.x(), position.y(), 0, 0});
        update();
    }

    void request(const QString &method) {
        auto msg = QDBusMessage::createMethodCall(service, path, service, method);
        auto *pending = new QDBusPendingCallWatcher(bus.asyncCall(msg, 2000), this);
        connect(pending, &QDBusPendingCallWatcher::finished, this, [this, method, pending] {
            pending->deleteLater();
            if (pending->isError()) {
                state("offline");
            } else if (method == "State") {
                state(pending->reply().arguments().first().toString());
            } else if (method == "Toggle" && !pending->reply().arguments().first().toBool()) {
                state("focus");
                hint.start(1800);
            }
        });
    }

private slots:
    void state(const QString &next) {
        mode = next;
        hint.stop();
        if (mode == "recording") {
            elapsed.start();
            peaks.fill(0);
            clock.start(250);
        } else {
            clock.stop();
        }
        const bool compact = mode == "idle" || mode == "offline";
        setFixedSize(compact ? 99 : 210, 44);
        layer->setDesiredSize(size());
        place(settings.value("position", position).toPoint());
        setAccessibleName(mode == "recording" ? "停止语音输入" : mode == "polishing" ? "跳过润色，使用原文" : "语音输入与 AI 润色");
    }

    void message(const QString &text) {
        state(text);
        hint.start(1500);
    }
    void fallback() { message("已用原文"); }

    void level(int value) {
        if (mode != "recording") return;
        std::rotate(peaks.begin(), peaks.begin() + 1, peaks.end());
        peaks.back() = qRound(10 * std::sqrt(value / 100.0));
        update();
    }

public:
    Bar() : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus | Qt::Tool) {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setCursor(Qt::PointingHandCursor);
        winId();
        layer = Layer::get(windowHandle());
        layer->setScope("voicetype-bar");
        layer->setLayer(Layer::LayerOverlay);
        layer->setAnchors(Layer::Anchors(Layer::AnchorTop) | Layer::AnchorLeft);
        layer->setExclusiveZone(-1);
        layer->setKeyboardInteractivity(Layer::KeyboardInteractivityNone);
        position = {screen()->size().width() / 2 - 33, screen()->size().height() - 116};
        connect(screen(), &QScreen::geometryChanged, this, [this]{ place(position); });
        connect(&clock, &QTimer::timeout, this, qOverload<>(&Bar::update));
        hint.setSingleShot(true);
        connect(&hint, &QTimer::timeout, this, [this]{ request("State"); });
        connect(&watcher, &QDBusServiceWatcher::serviceOwnerChanged, this,
                [this]{ request("State"); });
        bus.connect(service, path, service, "Changed", this, SLOT(state(QString)));
        bus.connect(service, path, service, "Fallback", this, SLOT(fallback()));
        bus.connect(service, path, service, "Level", this, SLOT(level(int)));
        state("offline");
        request("State");
    }

    void mousePressEvent(QMouseEvent *e) override {
        press = e->pos();
        dragging = false;
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!(e->buttons() & Qt::LeftButton)) return;
        const QPoint delta = e->pos() - press;
        if (!dragging && delta.manhattanLength() < QApplication::startDragDistance()) return;
        dragging = true;
        place(position + delta);
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (e->button() != Qt::LeftButton) return;
        if (dragging) {
            settings.setValue("position", position);
        } else if (mode == "offline") {
            request("State");
        } else if (mode == "idle" && press.x() >= 62) {
            if (enabled.exists()) {
                if (!enabled.remove()) message("切换失败");
            } else if (!QFile::exists(config + "ark.json")) {
                message("请先配置方舟");
            } else if (enabled.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
                enabled.close();
            } else {
                message("切换失败");
            }
            update();
        } else if ((mode == "recording" || mode == "finishing" || mode == "polishing") && press.x() >= width() - 38) {
            request("Cancel");
        } else if (mode == "idle" || mode == "recording" || mode == "polishing") {
            request("Toggle");
        }
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor(255,255,255,65), 1));
        p.setBrush(QColor(27,31,41,242));
        p.drawRoundedRect(QRectF(rect()).adjusted(1,1,-1,-1), 21, 21);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#939bac"));
        for (int x : {12,17}) for (int y : {17,22,27}) p.drawEllipse(QPoint(x,y), 1, 1);
        const bool live = mode == "recording";
        p.setBrush(QColor(live ? "#ff696d" : mode == "offline" ? "#9199ab" : "#82ebcf"));
        p.drawEllipse(QPoint(42,22), 16,16);
        const QColor ink("#17202a");
        p.setBrush(ink);
        if (live) {
            p.drawRoundedRect(36,16,12,12,3,3);
        } else {
            p.drawRoundedRect(39,13,6,11,3,3);
            p.setPen(QPen(ink,1.8,Qt::SolidLine,Qt::RoundCap));
            p.drawArc(36,14,12,13,180*16,180*16);
            p.drawLine(42,27,42,30);
        }
        if (mode == "idle" || mode == "offline") {
            p.setPen(Qt::NoPen);
            p.setBrush(enabled.exists() ? QColor("#82ebcf") : QColor("#939bac"));
            auto star = [&](int x, int y, int r) {
                p.drawPolygon(QPolygon({{x,y-r},{x+r/3,y-r/3},{x+r,y},{x+r/3,y+r/3},
                                        {x,y+r},{x-r/3,y+r/3},{x-r,y},{x-r/3,y-r/3}}));
            };
            star(76,24,10);
            star(85,15,4);
            return;
        }
        p.setFont(QFont("Sans Serif", 10, QFont::Medium));
        p.setPen(Qt::white);
        if (live) {
            const int seconds = elapsed.elapsed() / 1000;
            p.drawText(66,0,50,44,Qt::AlignCenter,QString("%1:%2")
                       .arg(seconds/60,2,10,QChar('0')).arg(seconds%60,2,10,QChar('0')));
            p.setPen(QPen(QColor("#82ebcf"), 2.3, Qt::SolidLine, Qt::RoundCap));
            int x = 122;
            for (int h : peaks) { p.drawLine(x,21-h,x,23+h); x += 4; }
        } else {
            const QString label = mode == "focus" ? "请先点输入框" : mode == "polishing" ? "正在润色…" : mode == "finishing" ? "正在转写…" : mode;
            p.drawText(60,0,115,44,Qt::AlignCenter,label);
            if (mode != "finishing" && mode != "polishing") return;
        }
        p.setPen(QPen(Qt::white,1.8,Qt::SolidLine,Qt::RoundCap));
        p.drawLine(186,17,196,27);
        p.drawLine(186,27,196,17);
    }
};

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    app.setOrganizationName("VoiceType");
    app.setApplicationName("voicetype-bar");
    if (!app.platformName().startsWith("wayland")) return 1;
    if (!QDBusConnection::sessionBus().registerService("org.fcitx.VoiceType.Bar")) return 0;
    Bar bar;
    bar.show();
    return app.exec();
}
#include "bar.moc"
