#include "skin.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QRegularExpression>

static bool validRow(const QString &row, QStringList required) {
  auto parts = row.split(' ');
  parts.removeOne("grip");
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
      !validRow(skin.idle, {"mic", "polish"}) ||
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

static QFont barFont() { return QFont("Sans Serif", 10, QFont::Medium); }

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
  for (const auto &item : order.split(' ')) {
    if (item == "grip")
      add(row.grip, slim() ? 16 : 22);
    if (item == "mic")
      add(row.mic, slim() ? 32 : 40);
    if (item == "polish")
      add(row.polish, slim() ? 28 : 37);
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
  p.setRenderHint(QPainter::Antialiasing);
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
    auto star = [&](int x, int y, int r) {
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

QString Skin::panelStyle() const {
  const bool dark = background.lightness() < 128;
  return QStringLiteral(
             "#card{background:%1;border:1px solid %2;border-radius:14px;}"
             "QLabel{color:%3;font-size:14px;} "
             "QLabel#title{color:%4;font-weight:600;}"
             "QPlainTextEdit,QListWidget{color:%3;background:%5;border:0;"
             "border-radius:8px;"
             "padding:8px;font-size:15px;selection-background-color:%4;"
             "selection-color:%6;}"
             "QPushButton{color:%3;background:%7;padding:6px "
             "12px;border-radius:6px;}"
             "QPushButton:hover,QListWidget::item:hover{background:%8;}"
             "QPushButton:pressed{background:%4;color:%6;}"
             "QListWidget::item{padding:7px;border:1px solid "
             "transparent;border-radius:7px;}"
             "QListWidget::item:selected{background:%1;color:%4;border-color:%"
             "4;}")
      .arg(background.name(), border.name(QColor::HexArgb), text.name(),
           accent.name(), dark ? "#252b37" : "#eaf0f5", ink.name(),
           dark ? "#343c49" : "#e2eaf1", dark ? "#495466" : "#d4dfeb");
}
