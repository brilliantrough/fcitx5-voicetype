#pragma once

#include <QColor>
#include <QFont>
#include <QRect>
#include <QString>
#include <array>
#include <optional>

class QApplication;
class QPainter;
class QWidget;

namespace vt {
void configureHighDpi();
QFont uiFont(double pointSize = 10.0, QFont::Weight weight = QFont::Normal);
void applyAppFont(QApplication &app);
void applyWindowsTitlebar(QWidget *widget, bool dark);
} // namespace vt

// The renderer gets status information, never a session or a transcript.
struct BarView {
  QString mode = "offline";
  QString notice;
  QString profileLabel;
  bool polish = false;
  int seconds = 0;
  std::array<int, 14> peaks{};
};

struct BarLayout {
  QSize size;
  QRect grip, mic, polish, profile, settings, timer, wave, label, cancel, notice;
};

struct Skin {
  QString name, idle, recording, busy, glyph, waveStyle;
  int height, spacing, radius, buttonRadius;
  QColor background, border, text, muted, accent, live, ink;

  static std::optional<Skin> load(const QString &fileName);
  bool slim() const { return height < 38; }
  BarLayout layout(const BarView &view) const;
  void paint(QPainter &p, const BarLayout &row, const BarView &view) const;
};
