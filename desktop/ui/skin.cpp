#include "ui/skin.h"
#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#ifdef Q_OS_WIN
#include <QEvent>
#include <QWidget>
#include <dwmapi.h>
#include <windows.h>
#endif

static bool validRow(const QString &row, QStringList required,
                     const QStringList &optional = {}) {
  auto parts = row.split(' ', Qt::SkipEmptyParts);
  parts.removeOne("grip");
  for (const auto &opt : optional)
    parts.removeOne(opt);
  parts.sort();
  required.sort();
  return parts == required;
}

std::optional<Skin> Skin::load(const QString &fileName) {
  const QFileInfo info(fileName);
  QFile file(fileName);
  if (!info.isFile() || info.isSymLink() || !file.open(QIODevice::ReadOnly))
    return {};
  constexpr int maxBytes = 16 * 1024;
  const auto data = file.read(maxBytes + 1);
  if (data.size() > maxBytes || file.error() != QFile::NoError)
    return {};
  const auto obj = QJsonDocument::fromJson(data).object();
  Skin skin;
  skin.name = obj["name"].toString().trimmed();
  skin.idle = obj["idle"].toString();
  skin.recording = obj["recording"].toString();
  skin.busy = obj["busy"].toString();
  skin.glyph = obj["glyph"].toString();
  skin.waveStyle = obj["waveStyle"].toString();
  skin.height = obj["height"].toInt(-1);
  skin.spacing = obj["spacing"].toInt(-1);
  skin.radius = obj["radius"].toInt(-1);
  skin.buttonRadius = obj["buttonRadius"].toInt(-1);
  if (obj["version"].toInt() != 1 || skin.name.isEmpty() ||
      skin.name.size() > 24 || skin.name.contains('\n') ||
      !validRow(skin.idle, {"mic", "polish"}, {"profile", "settings"}) ||
      !validRow(skin.recording, {"mic", "timer", "wave", "cancel"}) ||
      !validRow(skin.busy, {"mic", "label", "cancel"}) ||
      (skin.glyph != "mic" && skin.glyph != "sound") ||
      (skin.waveStyle != "lines" && skin.waveStyle != "dots") ||
      skin.height < 28 || skin.height > 56 || skin.spacing < 0 ||
      skin.spacing > 8 || skin.radius < 0 || skin.radius > skin.height / 2 ||
      skin.buttonRadius < 0 || skin.buttonRadius > 16)
    return {};

  static const QRegularExpression hex(
      "\\A#(?:[0-9a-fA-F]{2})?[0-9a-fA-F]{6}\\z");
  for (auto [key, color] : {std::pair{"background", &skin.background},
                            {"border", &skin.border},
                            {"text", &skin.text},
                            {"muted", &skin.muted},
                            {"accent", &skin.accent},
                            {"live", &skin.live},
                            {"ink", &skin.ink}}) {
    const auto value = obj[key].toString();
    if (!hex.match(value).hasMatch())
      return {};
    *color = QColor(value);
    if (color != &skin.border && color->alpha() < 192)
      return {};
  }
  return skin;
}

namespace vt {
namespace {
QStringList platformFontCandidates() {
#ifdef Q_OS_WIN
  return {QStringLiteral("Microsoft YaHei UI"),
          QStringLiteral("Microsoft YaHei"), QStringLiteral("Segoe UI")};
#else
  return {QStringLiteral("Noto Sans CJK SC"),
          QStringLiteral("Source Han Sans SC"),
          QStringLiteral("Source Han Sans CN"), QStringLiteral("思源黑体"),
          QStringLiteral("Noto Sans SC"),
          QStringLiteral("WenQuanYi Micro Hei")};
#endif
}

constexpr const char *kPerClassFontOverrides[] = {
    "QAbstractItemView", "QMenu", "QMenuBar", "QMessageBox", "QStatusBar"};

#ifdef Q_OS_WIN
class PopupPolishFilter final : public QObject {
public:
  explicit PopupPolishFilter(QObject *parent = nullptr) : QObject(parent) {}

protected:
  bool eventFilter(QObject *obj, QEvent *event) override {
    if (event->type() == QEvent::Show) {
      if (auto *widget = qobject_cast<QWidget *>(obj);
          widget &&
          (widget->windowFlags() & Qt::WindowType_Mask) == Qt::Popup &&
          !widget->testAttribute(Qt::WA_TranslucentBackground)) {
        if (const auto hwnd = reinterpret_cast<HWND>(widget->winId())) {
          const DWORD pref = 2 /* DWMWCP_ROUND */;
          DwmSetWindowAttribute(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */,
                                &pref, sizeof(pref));
        }
      }
    }
    return false;
  }
};
#endif

QString uiFontFamily() {
  static QString cached;
  if (!cached.isEmpty())
    return cached;
  const QStringList candidates = platformFontCandidates();
  if (!QGuiApplication::instance())
    return candidates.first();
  const QStringList families = QFontDatabase::families();
  for (const QString &candidate : candidates) {
    for (const QString &family : families) {
      if (family.compare(candidate, Qt::CaseInsensitive) == 0) {
        cached = family;
        return cached;
      }
    }
  }
  cached = candidates.first();
  return cached;
}
} // namespace

void configureHighDpi() {
  QGuiApplication::setHighDpiScaleFactorRoundingPolicy(
      Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
}

QFont uiFont(double pointSize, QFont::Weight weight) {
  QFont font(uiFontFamily());
  font.setPointSizeF(pointSize);
  font.setWeight(weight);
  // Disable GDI integer-pixel hinting so fractional DPI scaling (125%/150%)
  // renders CJK horizontal strokes cleanly via DirectWrite/FreeType AA.
  font.setHintingPreference(QFont::PreferNoHinting);
  font.setStyleStrategy(QFont::PreferAntialias);
  return font;
}

void applyAppFont(QApplication &app) {
  const QFont font = uiFont(10.0);
  app.setFont(font);
  for (const char *cls : kPerClassFontOverrides)
    app.setFont(font, cls);
#ifdef Q_OS_WIN
  if (!app.property("_vt_popup_filter_installed").toBool()) {
    app.installEventFilter(new PopupPolishFilter(&app));
    app.setProperty("_vt_popup_filter_installed", true);
  }
#endif
}

void applyWindowsTitlebar(QWidget *widget, bool dark) {
#ifdef Q_OS_WIN
  if (!widget)
    return;
  const auto hwnd = reinterpret_cast<HWND>(widget->winId());
  if (!hwnd)
    return;
  const BOOL useDark = dark ? TRUE : FALSE;
  DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &useDark,
                        sizeof(useDark));
  const COLORREF caption = dark ? RGB(0x11, 0x13, 0x18) : RGB(0xff, 0xff, 0xff);
  DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption,
                        sizeof(caption));
#else
  Q_UNUSED(widget);
  Q_UNUSED(dark);
#endif
}
} // namespace vt

static QFont barFont(int size = 10) { return vt::uiFont(size, QFont::Medium); }
static QFont profileFont() { return vt::uiFont(9.0, QFont::Medium); }

static QString clippedProfileLabel(const QString &raw, bool polishOn) {
  QString label = raw.trimmed();
  if (label.isEmpty())
    label = polishOn ? QStringLiteral("AI 润色") : QStringLiteral("快捷设置");
  if (label.size() > 8)
    label = label.left(7) + QStringLiteral("…");
  return label;
}

BarLayout Skin::layout(const BarView &view) const {
  const bool compact = view.mode == "idle" || view.mode == "offline";
  const auto &order = compact                    ? idle
                      : view.mode == "recording" ? recording
                                                 : busy;
  BarLayout row;
  int x = 0;
  auto add = [&](QRect &box, int width) {
    box = QRect(x, 0, width + spacing, height);
    x += box.width();
  };
  for (const auto &item : order.split(' ', Qt::SkipEmptyParts)) {
    if (item == "grip")
      add(row.grip, slim() ? 16 : 22);
    if (item == "mic")
      add(row.mic, slim() ? 32 : 40);
    if (item == "polish")
      add(row.polish, slim() ? 28 : 37);
    if (item == "profile") {
      const QString label = clippedProfileLabel(view.profileLabel, view.polish);
      const int textW = QFontMetrics(profileFont()).horizontalAdvance(label);
      add(row.profile, std::clamp(textW + (slim() ? 27 : 30), 56, 112));
    }
    if (item == "settings")
      add(row.settings, slim() ? 28 : 34);
    if (item == "timer")
      add(row.timer, slim() ? 46 : 50);
    if (item == "wave")
      add(row.wave, slim() ? 46 : 60);
    if (item == "label")
      add(row.label, slim() ? 94 : 110);
    if (item == "cancel" &&
        (view.mode == "recording" || view.mode == "finishing" ||
         view.mode == "polishing"))
      add(row.cancel, slim() ? 28 : 38);
  }
  if (compact && !view.notice.isEmpty())
    add(row.notice, QFontMetrics(barFont()).horizontalAdvance(view.notice) +
                        (slim() ? 12 : 19));
  row.size = {x, height};
  return row;
}

void Skin::paint(QPainter &p, const BarLayout &row, const BarView &view) const {
  p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
  p.setPen(QPen(border, 1));
  p.setBrush(background);
  p.drawRoundedRect(QRectF(QPointF(1, 1), row.size - QSize(2, 2)), radius,
                    radius);
  p.setPen(Qt::NoPen);
  p.setBrush(muted);
  const int y = height / 2;
  if (!row.grip.isEmpty()) {
    const int inset = slim() ? 2 : 4;
    const int center =
        row.grip.center().x() + (row.grip.left() == 0 ? inset : 1 - inset);
    for (int x : {center - 2, center + 3})
      for (int dy : {-5, 0, 5})
        p.drawEllipse(QPoint(x, y + dy), 1, 1);
  }
  const bool recordingNow = view.mode == "recording";
  const int cx = row.mic.x() + row.mic.width() / 2;
  // Scale artwork around its own center, not labels or click targets.
  auto scaleIcon = [&](int x, qreal scale) {
    p.save();
    if (slim()) {
      p.translate(x, y);
      p.scale(scale, scale);
      p.translate(-x, -y);
    }
  };
  scaleIcon(cx, (height - 8) / 32.0);
  p.setBrush(recordingNow ? live : view.mode == "offline" ? muted : accent);
  p.drawRoundedRect(cx - 16, y - 16, 32, 32, buttonRadius, buttonRadius);
  p.setBrush(ink);
  if (recordingNow) {
    p.drawRoundedRect(cx - 6, y - 6, 12, 12, 3, 3);
  } else if (glyph == "sound") {
    p.setPen(QPen(ink, 2.3, Qt::SolidLine, Qt::RoundCap));
    int x = cx - 8;
    for (int h : {2, 5, 8, 4, 2}) {
      p.drawLine(x, y - h, x, y + h);
      x += 4;
    }
  } else {
    p.drawRoundedRect(cx - 3, y - 9, 6, 11, 3, 3);
    p.setPen(QPen(ink, 1.8, Qt::SolidLine, Qt::RoundCap));
    p.drawArc(cx - 6, y - 8, 12, 13, 180 * 16, 180 * 16);
    p.drawLine(cx, y + 5, cx, y + 8);
  }
  p.restore();
  if (!row.polish.isEmpty()) {
    scaleIcon(row.polish.center().x(), 0.8);
    p.setPen(Qt::NoPen);
    p.setBrush(view.polish ? accent : muted);
    auto star = [&p](int x, int y, int r) {
      p.drawPolygon(QPolygon({{x, y - r},
                              {x + r / 3, y - r / 3},
                              {x + r, y},
                              {x + r / 3, y + r / 3},
                              {x, y + r},
                              {x - r / 3, y + r / 3},
                              {x - r, y},
                              {x - r / 3, y - r / 3}}));
    };
    star(row.polish.center().x() - 3, y + 2, 10);
    star(row.polish.center().x() + 6, y - 7, 4);
    p.restore();
  }
  if (!row.profile.isEmpty()) {
    const bool dark = background.lightness() < 128;
    const QRectF pill = QRectF(row.profile).adjusted(2, 4, -2, -4);
    QColor fill = dark ? QColor(255, 255, 255, 22) : QColor(15, 23, 42, 14);
    p.setPen(QPen(border, 0.8));
    p.setBrush(fill);
    p.drawRoundedRect(pill, pill.height() / 2.0, pill.height() / 2.0);

    const QString label = clippedProfileLabel(view.profileLabel, view.polish);
    p.setFont(profileFont());
    p.setPen(view.polish ? text : muted);
    const QRectF textRect = pill.adjusted(7, 0, -14, 0);
    const QString drawn =
        QFontMetrics(profileFont())
            .elidedText(label, Qt::ElideRight,
                        std::max(1, qRound(textRect.width())));
    p.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, drawn);

    // Subtle dropdown chevron
    const qreal chevronX = pill.right() - 8.5;
    const qreal cy = pill.center().y() + 0.5;
    p.setPen(QPen(muted, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawLine(QPointF(chevronX - 2.6, cy - 1.2), QPointF(chevronX, cy + 1.5));
    p.drawLine(QPointF(chevronX, cy + 1.5), QPointF(chevronX + 2.6, cy - 1.2));
  }
  if (!row.settings.isEmpty()) {
    const qreal scx = row.settings.center().x();
    const qreal scy = y;
    scaleIcon(row.settings.center().x(), 0.82);
    p.setPen(QPen(muted, 1.5, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawEllipse(QPointF(scx, scy), 4.2, 4.2);
    p.setPen(QPen(muted, 1.9, Qt::SolidLine, Qt::RoundCap));
    constexpr qreal kPi = 3.14159265358979323846;
    for (int i = 0; i < 6; ++i) {
      const qreal a = i * (kPi / 3.0);
      p.drawLine(QPointF(scx + 5.6 * std::cos(a), scy + 5.6 * std::sin(a)),
                 QPointF(scx + 7.2 * std::cos(a), scy + 7.2 * std::sin(a)));
    }
    p.restore();
  }
  p.setFont(barFont());
  p.setPen(text);
  if (!row.notice.isEmpty())
    p.drawText(row.notice, Qt::AlignCenter, view.notice);
  if (!row.label.isEmpty()) {
    const QString label = view.mode == "focus"       ? "请先点输入框"
                          : view.mode == "polishing" ? "正在润色…"
                          : view.mode == "finishing" ? "正在转写…"
                                                     : view.mode;
    p.drawText(row.label, Qt::AlignCenter, label);
  }
  if (recordingNow) {
    p.drawText(row.timer, Qt::AlignCenter,
               QString("%1:%2")
                   .arg(view.seconds / 60, 2, 10, QChar('0'))
                   .arg(view.seconds % 60, 2, 10, QChar('0')));
    scaleIcon(row.wave.center().x(), 0.75);
    p.setPen(QPen(accent, 2.3, Qt::SolidLine, Qt::RoundCap));
    int x = row.wave.center().x() - 26;
    for (int h : view.peaks) {
      if (waveStyle == "lines")
        p.drawLine(x, y - 1 - h, x, y + 1 + h);
      else
        for (int dy = -(h / 4) * 4; dy <= h; dy += 4)
          p.drawPoint(x, y + dy);
      x += 4;
    }
    p.restore();
  }
  if (!row.cancel.isEmpty()) {
    p.setPen(QPen(text, 1.8, Qt::SolidLine, Qt::RoundCap));
    const int x = row.cancel.center().x();
    p.drawLine(x - 5, y - 5, x + 5, y + 5);
    p.drawLine(x - 5, y + 5, x + 5, y - 5);
  }
}
