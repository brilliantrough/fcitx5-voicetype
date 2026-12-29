#include "win_fullscreen.h"
#include <algorithm>
#include <dwmapi.h>
#include <shellapi.h>

namespace vt {
namespace {
constexpr int kCoverTolerancePx = 1;
constexpr int kTaskbarMarginPx = 8;
constexpr int kMinObscuringWindowPx = 64;

bool asciiEqualsIgnoreCase(std::wstring_view a, std::wstring_view b) {
  if (a.size() != b.size())
    return false;
  for (size_t i = 0; i < a.size(); ++i) {
    auto ca = a[i];
    auto cb = b[i];
    if (ca >= L'A' && ca <= L'Z')
      ca = static_cast<wchar_t>(ca - L'A' + L'a');
    if (cb >= L'A' && cb <= L'Z')
      cb = static_cast<wchar_t>(cb - L'A' + L'a');
    if (ca != cb)
      return false;
  }
  return true;
}

FullscreenRect toFullscreenRect(const RECT &r) {
  return {static_cast<int>(r.left), static_cast<int>(r.top),
          static_cast<int>(r.right), static_cast<int>(r.bottom)};
}

bool coversRect(const FullscreenRect &outer, const FullscreenRect &inner) {
  return outer.left <= inner.left + kCoverTolerancePx &&
         outer.top <= inner.top + kCoverTolerancePx &&
         outer.right >= inner.right - kCoverTolerancePx &&
         outer.bottom >= inner.bottom - kCoverTolerancePx;
}

bool intersectsMeaningfully(const FullscreenRect &a, const FullscreenRect &b) {
  const int w = std::min(a.right, b.right) - std::max(a.left, b.left);
  const int h = std::min(a.bottom, b.bottom) - std::max(a.top, b.top);
  return w >= kMinObscuringWindowPx && h >= kMinObscuringWindowPx;
}
} // namespace

bool isIgnoredFullscreenClass(std::wstring_view className) {
  static constexpr std::wstring_view kIgnored[] = {
      L"Progman",
      L"WorkerW",
      L"Shell_TrayWnd",
      L"Shell_SecondaryTrayWnd",
      L"DV2ControlHost",
      L"Windows.UI.Core.CoreWindow",
      L"MultitaskingViewFrame",
      L"XamlExplorerHostIslandWindow",
  };
  for (const auto ignored : kIgnored) {
    if (asciiEqualsIgnoreCase(className, ignored))
      return true;
  }
  return false;
}

bool isFullscreenCandidate(const FullscreenCandidate &c) {
  if (c.monitor.right <= c.monitor.left || c.monitor.bottom <= c.monitor.top)
    return false;
  if (!coversRect(c.bounds, c.monitor))
    return false;
  const bool hasVisibleTaskbar =
      (c.workArea.left - c.monitor.left >= kTaskbarMarginPx) ||
      (c.workArea.top - c.monitor.top >= kTaskbarMarginPx) ||
      (c.monitor.right - c.workArea.right >= kTaskbarMarginPx) ||
      (c.monitor.bottom - c.workArea.bottom >= kTaskbarMarginPx);
  // On a monitor with an auto-hidden or absent taskbar, maximized desktop
  // windows cover rcMonitor too; keep them distinct from borderless fullscreen.
  if (!hasVisibleTaskbar && c.zoomed && c.hasCaption && c.hasThickFrame)
    return false;
  return true;
}

bool monitorHasFullscreenWindow(HMONITOR monitor, DWORD ownPid) {
  if (!monitor)
    return false;
  MONITORINFO mi{};
  mi.cbSize = sizeof(mi);
  if (!GetMonitorInfoW(monitor, &mi))
    return false;
  const FullscreenRect monRect = toFullscreenRect(mi.rcMonitor);
  const FullscreenRect workRect = toFullscreenRect(mi.rcWork);

  QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
  if (SUCCEEDED(SHQueryUserNotificationState(&state)) &&
      (state == QUNS_RUNNING_D3D_FULL_SCREEN ||
       state == QUNS_PRESENTATION_MODE)) {
    if (HWND fg = GetForegroundWindow()) {
      DWORD fgPid = 0;
      GetWindowThreadProcessId(fg, &fgPid);
      if (fgPid != ownPid &&
          MonitorFromWindow(fg, MONITOR_DEFAULTTONULL) == monitor)
        return true;
    }
  }

  for (HWND hwnd = GetTopWindow(nullptr); hwnd != nullptr;
       hwnd = GetWindow(hwnd, GW_HWNDNEXT)) {
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd))
      continue;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == ownPid)
      continue;
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) != 0 ||
        (exStyle & (WS_EX_LAYERED | WS_EX_TRANSPARENT)) ==
            (WS_EX_LAYERED | WS_EX_TRANSPARENT))
      continue;
    if ((exStyle & WS_EX_LAYERED) != 0) {
      BYTE alpha = 255;
      DWORD flags = 0;
      if (GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) &&
          (flags & LWA_ALPHA) != 0 && alpha == 0)
        continue;
    }
    DWORD cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked,
                                        sizeof(cloaked))) &&
        cloaked != 0)
      continue;
    wchar_t className[128]{};
    const int classLen = GetClassNameW(hwnd, className, 128);
    if (classLen > 0 &&
        isIgnoredFullscreenClass(
            std::wstring_view(className, static_cast<size_t>(classLen))))
      continue;
    RECT rawBounds{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS,
                                     &rawBounds, sizeof(rawBounds))) &&
        !GetWindowRect(hwnd, &rawBounds))
      continue;
    const FullscreenRect bounds = toFullscreenRect(rawBounds);
    if (bounds.right <= bounds.left || bounds.bottom <= bounds.top)
      continue;
    const bool sameMonitor =
        MonitorFromWindow(hwnd, MONITOR_DEFAULTTONULL) == monitor;
    const bool coversTarget = coversRect(bounds, monRect);
    if (!sameMonitor && !coversTarget)
      continue;
    if (!coversTarget && !intersectsMeaningfully(bounds, monRect))
      continue;

    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (isFullscreenCandidate({bounds, monRect, workRect,
                               IsZoomed(hwnd) != FALSE,
                               (style & WS_CAPTION) == WS_CAPTION,
                               (style & WS_THICKFRAME) != 0}))
      return true;
    // A normal non-topmost application window sits above any fullscreen window
    // behind it on this monitor, so the user is back on regular desktop UI.
    if ((exStyle & WS_EX_TOPMOST) == 0)
      return false;
  }
  return false;
}
} // namespace vt
