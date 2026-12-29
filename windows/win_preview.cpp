#include "ui/ui_style.h"
#include "win_preview.h"
#include <QFontMetricsF>
#include <QPainter>
#include <QTextLayout>
#include <QTextOption>
#include <algorithm>
#include <cmath>
#include <shellscalingapi.h>
#include <stdexcept>

namespace vt {
namespace {
constexpr int kPadX = 14;
constexpr int kPadY = 10;
constexpr int kHeaderHeight = 18;
constexpr int kHeaderGap = 6;
constexpr int kMinCardWidth = 232;
constexpr int kMaxCardWidth = 388;
constexpr int kMaxLines = 4;

int clampRange(int value, int low, int high) {
  return high < low ? low : std::clamp(value, low, high);
}

PreviewRect toPreviewRect(const RECT &r) {
  return {static_cast<int>(r.left), static_cast<int>(r.top),
          static_cast<int>(r.right), static_cast<int>(r.bottom)};
}
} // namespace

RECT monitorWorkArea(HMONITOR display) {
  MONITORINFO info{};
  info.cbSize = sizeof(info);
  GetMonitorInfoW(display, &info);
  return info.rcWork;
}

// Win32 cursor and monitor bounds are physical pixels; Qt layout is logical.
LONG monitorPixels(int logical, HMONITOR display) {
  UINT x = 96, y = 96;
  if (!display || FAILED(GetDpiForMonitor(display, MDT_EFFECTIVE_DPI, &x, &y)))
    x = 96;
  return MulDiv(logical, static_cast<int>(x), 96);
}

PreviewPosition parsePreviewPosition(std::string_view value) {
  if (value == "bottom")
    return PreviewPosition::Bottom;
  if (value == "caret")
    return PreviewPosition::Caret;
  if (value == "off")
    return PreviewPosition::Off;
  return PreviewPosition::Bar;
}

PreviewPoint computePreviewOrigin(const PreviewAnchorInput &in) {
  const auto &work = in.workArea;
  const int minX = work.left + in.edgeMarginPx;
  const int maxX = work.right - in.edgeMarginPx - in.cardWidthPx;
  const int minY = work.top + in.edgeMarginPx;
  const int maxY = work.bottom - in.edgeMarginPx - in.cardHeightPx;

  if (in.mode == PreviewPosition::Caret && in.targetAnchor.valid) {
    const int aboveY = in.targetAnchor.top - in.gapPx - in.cardHeightPx;
    const int belowY = in.targetAnchor.bottom + in.gapPx;
    int y = aboveY;
    if (aboveY < minY && belowY <= maxY)
      y = belowY;
    else if (aboveY < minY)
      y = (work.bottom - in.targetAnchor.bottom > in.targetAnchor.top - work.top)
              ? belowY
              : aboveY;
    return {clampRange(in.targetAnchor.left, minX, maxX),
            clampRange(y, minY, maxY)};
  }

  if ((in.mode == PreviewPosition::Bar || in.mode == PreviewPosition::Caret) &&
      in.barVisible) {
    const int barCx = (in.barRect.left + in.barRect.right) / 2;
    const int barCy = (in.barRect.top + in.barRect.bottom) / 2;
    const int workCy = (work.top + work.bottom) / 2;
    const int workW = work.width();

    const int aboveY = in.barRect.top - in.gapPx - in.cardHeightPx;
    const int belowY = in.barRect.bottom + in.gapPx;
    int y = aboveY;
    if (barCy >= workCy) {
      if (aboveY >= minY)
        y = aboveY;
      else if (belowY <= maxY)
        y = belowY;
      else
        y = (in.barRect.top - work.top >= work.bottom - in.barRect.bottom)
                ? aboveY
                : belowY;
    } else {
      if (belowY <= maxY)
        y = belowY;
      else if (aboveY >= minY)
        y = aboveY;
      else
        y = (work.bottom - in.barRect.bottom >= in.barRect.top - work.top)
                ? belowY
                : aboveY;
    }

    int x = barCx - in.cardWidthPx / 2;
    if (barCx >= work.left + (workW * 2) / 3)
      x = in.barRect.right - in.cardWidthPx;
    else if (barCx <= work.left + workW / 3)
      x = in.barRect.left;

    return {clampRange(x, minX, maxX), clampRange(y, minY, maxY)};
  }

  const int centerX = work.left + (work.width() - in.cardWidthPx) / 2;
  const int bottomY = work.bottom - in.bottomMarginPx - in.cardHeightPx;
  return {clampRange(centerX, minX, maxX), clampRange(bottomY, minY, maxY)};
}

FloatingWindow::FloatingWindow(bool clickThrough)
    : QWidget(nullptr, Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint |
                           Qt::Tool | Qt::WindowDoesNotAcceptFocus),
      clickThrough_(clickThrough) {
  setAttribute(Qt::WA_ShowWithoutActivating);
  setAttribute(Qt::WA_TranslucentBackground);
  if (clickThrough_)
    setAttribute(Qt::WA_TransparentForMouseEvents);
  winId();
  const LONG_PTR extra = WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_TOOLWINDOW |
                         (clickThrough_ ? WS_EX_TRANSPARENT : 0);
  const auto style = GetWindowLongPtrW(handle(), GWL_EXSTYLE);
  SetWindowLongPtrW(handle(), GWL_EXSTYLE, style | extra);
  if (!SetWindowPos(handle(), HWND_TOPMOST, 0, 0, 0, 0,
                    SWP_NOACTIVATE | SWP_NOMOVE | SWP_NOSIZE |
                        SWP_FRAMECHANGED) ||
      !(GetWindowLongPtrW(handle(), GWL_EXSTYLE) & WS_EX_NOACTIVATE))
    throw std::runtime_error("无法创建无焦点悬浮窗口");
}

bool FloatingWindow::nativeEvent(const QByteArray &type, void *message,
                                 qintptr *result) {
  const auto msg = static_cast<MSG *>(message)->message;
  if (msg == WM_MOUSEACTIVATE) {
    *result = MA_NOACTIVATE;
    return true;
  }
  if (clickThrough_ && msg == WM_NCHITTEST) {
    *result = HTTRANSPARENT;
    return true;
  }
  return QWidget::nativeEvent(type, message, result);
}

void FloatingWindow::place(POINT origin, HMONITOR display) {
  const auto area = monitorWorkArea(display);
  const LONG x = std::clamp(
      origin.x, area.left,
      std::max(area.left, area.right - monitorPixels(width(), display)));
  const LONG y = std::clamp(
      origin.y, area.top,
      std::max(area.top, area.bottom - monitorPixels(height(), display)));
  const UINT flags = SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOOWNERZORDER |
                     (isVisible() ? 0u : SWP_NOZORDER);
  SetWindowPos(handle(), isVisible() ? HWND_TOPMOST : nullptr, x, y, 0, 0,
               flags);
}

WinPreview::WinPreview() : FloatingWindow(true) {
  setAccessibleName("VoiceType 实时预览");
  if (auto classic = Skin::load(":/themes/classic.json"))
    skin_ = *classic;
}

void WinPreview::setSkin(const Skin &skin) {
  skin_ = skin;
  if (isVisible())
    update();
}

void WinPreview::setPosition(PreviewPosition position) {
  position_ = position;
  if (position_ == PreviewPosition::Off)
    clearAndHide();
}

void WinPreview::relayout() {
  visibleLines_.clear();
  truncatedTop_ = false;
  lastLineWidth_ = 0.0;

  const QFont bodyFont = vt::uiFont(10.5);
  const QFontMetricsF bodyMetrics(bodyFont);
  lineHeight_ = std::ceil(bodyMetrics.height() + 3.0);

  const qreal maxContentWidth = kMaxCardWidth - 2 * kPadX;
  qreal usedWidth = 0.0;

  if (!text_.isEmpty()) {
    QString normalized = text_;
    normalized.replace('\r', ' ');
    normalized.replace('\n', ' ');

    QTextLayout layout(normalized, bodyFont);
    QTextOption option(Qt::AlignLeft);
    option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    layout.setTextOption(option);
    layout.beginLayout();
    struct Slice {
      QString text;
      qreal width;
    };
    QList<Slice> allLines;
    while (true) {
      QTextLine line = layout.createLine();
      if (!line.isValid())
        break;
      line.setLineWidth(maxContentWidth);
      allLines.push_back(
          {normalized.mid(line.textStart(), line.textLength()),
           line.naturalTextWidth()});
    }
    layout.endLayout();

    const int start = std::max(0, static_cast<int>(allLines.size()) - kMaxLines);
    truncatedTop_ = start > 0;
    for (int i = start; i < allLines.size(); ++i) {
      visibleLines_.push_back(allLines[i].text);
      usedWidth = std::max(usedWidth, allLines[i].width);
    }
    if (!allLines.isEmpty())
      lastLineWidth_ = allLines.back().width;
  }

  const QFont headerFont = vt::uiFont(8.5, QFont::Medium);
  const QFontMetricsF headerMetrics(headerFont);
  const QString hintText =
      phase_ == "polishing"
          ? QStringLiteral("%1 上原文 · Esc 取消").arg(hotkeyLabel_)
          : (phase_ == "finishing" ? QString() : QStringLiteral("Esc 取消"));
  const int headerMinW =
      static_cast<int>(std::ceil(
          headerMetrics.horizontalAdvance(QStringLiteral("正在润色…")) +
          headerMetrics.horizontalAdvance(hintText))) +
      2 * kPadX + 28;
  const int extraCaret = (phase_ == "recording" && !visibleLines_.isEmpty()) ? 8 : 0;
  const int cardW = std::clamp(
      std::max(headerMinW,
               static_cast<int>(std::ceil(usedWidth)) + 2 * kPadX + extraCaret),
      kMinCardWidth, kMaxCardWidth);
  const int bodyH = visibleLines_.isEmpty()
                        ? 0
                        : kHeaderGap +
                              static_cast<int>(std::ceil(
                                  visibleLines_.size() * lineHeight_));
  const int cardH = kPadY * 2 + kHeaderHeight + bodyH;
  setFixedSize(cardW, cardH);
}

void WinPreview::reposition(HWND barHwnd, bool barVisible) {
  HMONITOR display = nullptr;
  if (position_ == PreviewPosition::Caret && anchor_.valid) {
    RECT r{anchor_.left, anchor_.top, anchor_.right, anchor_.bottom};
    display = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
  } else if ((position_ == PreviewPosition::Bar ||
              position_ == PreviewPosition::Caret) &&
             barVisible && barHwnd) {
    display = MonitorFromWindow(barHwnd, MONITOR_DEFAULTTONEAREST);
  } else if (anchor_.valid) {
    RECT r{anchor_.left, anchor_.top, anchor_.right, anchor_.bottom};
    display = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
  } else if (HWND fg = GetForegroundWindow()) {
    display = MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
  } else if (barHwnd) {
    display = MonitorFromWindow(barHwnd, MONITOR_DEFAULTTONEAREST);
  }
  if (!display)
    display = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);

  RECT barRect{};
  if (barHwnd)
    GetWindowRect(barHwnd, &barRect);

  PreviewAnchorInput input;
  input.mode = position_;
  input.cardWidthPx = monitorPixels(width(), display);
  input.cardHeightPx = monitorPixels(height(), display);
  input.workArea = toPreviewRect(monitorWorkArea(display));
  input.barRect = toPreviewRect(barRect);
  input.barVisible = barVisible;
  input.targetAnchor = anchor_;
  input.gapPx = monitorPixels(8, display);
  input.edgeMarginPx = monitorPixels(8, display);
  input.bottomMarginPx = monitorPixels(24, display);

  const auto origin = computePreviewOrigin(input);
  SetWindowPos(handle(), HWND_TOPMOST, origin.x, origin.y, 0, 0,
               SWP_NOACTIVATE | SWP_NOSIZE | SWP_NOOWNERZORDER);
}

void WinPreview::showState(const QString &phase, const QString &text,
                           HWND barHwnd, bool barVisible) {
  if (position_ == PreviewPosition::Off)
    return clearAndHide();
  phase_ = phase;
  text_ = text;
  relayout();
  reposition(barHwnd, barVisible);
  if (!isVisible()) {
    show();
    reposition(barHwnd, barVisible);
  }
  update();
}

void WinPreview::clearAndHide() {
  phase_.clear();
  text_.clear();
  visibleLines_.clear();
  truncatedTop_ = false;
  if (isVisible())
    hide();
}

void WinPreview::paintEvent(QPaintEvent *) {
  QPainter p(this);
  p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

  QColor bg = skin_.background;
  bg.setAlpha(std::max(bg.alpha(), 238));
  const QColor border = skin_.border;
  const QColor textCol = skin_.text;
  const QColor muted = skin_.muted;
  const QColor accent = skin_.accent;
  const QColor live = skin_.live;

  const QRectF cardRect = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
  p.setPen(QPen(border, 1.0));
  p.setBrush(bg);
  p.drawRoundedRect(cardRect, 11.0, 11.0);

  const bool polishing = phase_ == "polishing";
  const bool finishing = phase_ == "finishing";
  const QColor dotColor = (polishing || finishing) ? accent : live;
  const QString statusText =
      polishing   ? QStringLiteral("正在润色…")
      : finishing ? QStringLiteral("正在收尾…")
                  : (text_.isEmpty() ? QStringLiteral("正在聆听…")
                                     : QStringLiteral("实时识别"));
  const QString hintText =
      polishing ? QStringLiteral("%1 上原文 · Esc 取消").arg(hotkeyLabel_)
                : (finishing ? QString() : QStringLiteral("Esc 取消"));

  const qreal headerTop = kPadY;
  p.setPen(Qt::NoPen);
  p.setBrush(dotColor);
  p.drawEllipse(QPointF(kPadX + 3.5, headerTop + kHeaderHeight / 2.0), 3.2, 3.2);

  const QFont headerFont = vt::uiFont(8.5, QFont::Medium);
  p.setFont(headerFont);
  p.setPen(polishing ? accent : muted);
  const QRectF leftHeader(kPadX + 12, headerTop, width() - 2 * kPadX - 12,
                          kHeaderHeight);
  p.drawText(leftHeader, Qt::AlignLeft | Qt::AlignVCenter, statusText);

  if (!hintText.isEmpty()) {
    QColor hintColor = muted;
    hintColor.setAlphaF(0.82f);
    p.setPen(hintColor);
    const QRectF rightHeader(kPadX, headerTop, width() - 2 * kPadX,
                             kHeaderHeight);
    p.drawText(rightHeader, Qt::AlignRight | Qt::AlignVCenter, hintText);
  }

  if (!visibleLines_.isEmpty()) {
    const QFont bodyFont = vt::uiFont(10.5);
    p.setFont(bodyFont);
    qreal y = headerTop + kHeaderHeight + kHeaderGap;
    for (int i = 0; i < visibleLines_.size(); ++i) {
      QColor lineColor = textCol;
      if (i == 0 && truncatedTop_)
        lineColor.setAlphaF(0.55f);
      else if (polishing)
        lineColor.setAlphaF(0.84f);
      p.setPen(lineColor);
      const QRectF lineRect(kPadX, y, width() - 2 * kPadX, lineHeight_);
      p.drawText(lineRect, Qt::AlignLeft | Qt::AlignVCenter, visibleLines_[i]);
      y += lineHeight_;
    }
    if (phase_ == "recording") {
      const qreal lastY = headerTop + kHeaderHeight + kHeaderGap +
                          (visibleLines_.size() - 1) * lineHeight_;
      const qreal caretX =
          std::min<qreal>(kPadX + lastLineWidth_ + 3.0, width() - kPadX - 2.0);
      p.setPen(Qt::NoPen);
      p.setBrush(accent);
      p.drawRoundedRect(QRectF(caretX, lastY + 3.0, 2.0, lineHeight_ - 6.0),
                        1.0, 1.0);
    }
  }

  if (polishing) {
    QColor barColor = accent;
    barColor.setAlpha(185);
    p.setPen(Qt::NoPen);
    p.setBrush(barColor);
    p.drawRoundedRect(
        QRectF(kPadX, height() - 3.5, width() - 2 * kPadX, 2.0), 1.0, 1.0);
  }
}
} // namespace vt
