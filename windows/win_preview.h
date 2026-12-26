#pragma once

#include "ui/skin.h"
#include "session_controller.h"
#include <QString>
#include <QStringList>
#include <QWidget>
#include <string_view>
#include <windows.h>

namespace vt {
RECT monitorWorkArea(HMONITOR display);
LONG monitorPixels(int logical, HMONITOR display);

enum class PreviewPosition { Bar, Bottom, Caret, Off };

struct PreviewRect {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
  int width() const { return right - left; }
};

struct PreviewAnchorInput {
  PreviewPosition mode = PreviewPosition::Bar;
  int cardWidthPx = 0;
  int cardHeightPx = 0;
  PreviewRect workArea;
  PreviewRect barRect;
  bool barVisible = false;
  AnchorRect targetAnchor;
  int gapPx = 8;
  int edgeMarginPx = 8;
  int bottomMarginPx = 24;
};

struct PreviewPoint {
  int x = 0;
  int y = 0;
};

PreviewPosition parsePreviewPosition(std::string_view value);
PreviewPoint computePreviewOrigin(const PreviewAnchorInput &in);

class FloatingWindow : public QWidget {
public:
  explicit FloatingWindow(bool clickThrough = false);
  HWND handle() const { return reinterpret_cast<HWND>(effectiveWinId()); }
  void place(POINT origin, HMONITOR display);

protected:
  bool nativeEvent(const QByteArray &, void *, qintptr *) override;

private:
  bool clickThrough_ = false;
};

class WinPreview final : public FloatingWindow {
public:
  WinPreview();
  void setSkin(const Skin &skin);
  void setPosition(PreviewPosition position);
  void setHotkeyLabel(const QString &label) { hotkeyLabel_ = label; }
  void setAnchor(const AnchorRect &anchor) { anchor_ = anchor; }
  void showState(const QString &phase, const QString &text, HWND barHwnd,
                 bool barVisible);
  void reposition(HWND barHwnd, bool barVisible);
  void clearAndHide();
  QString text() const { return text_; }

protected:
  void paintEvent(QPaintEvent *) override;

private:
  void relayout();

  Skin skin_{};
  PreviewPosition position_ = PreviewPosition::Bar;
  AnchorRect anchor_;
  QString hotkeyLabel_ = QStringLiteral("F8");
  QString phase_;
  QString text_;
  QStringList visibleLines_;
  qreal lastLineWidth_ = 0.0;
  qreal lineHeight_ = 20.0;
  bool truncatedTop_ = false;
};
} // namespace vt
