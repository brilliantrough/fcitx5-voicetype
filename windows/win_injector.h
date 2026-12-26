#pragma once

#include "win_focus.h"
#include <functional>
#include <string_view>

namespace vt {
// The L2 harness replaces clipboard calls, never the user's clipboard.
struct ClipboardApi {
  decltype(&OpenClipboard) open = OpenClipboard;
  decltype(&CloseClipboard) close = CloseClipboard;
  decltype(&EnumClipboardFormats) next = EnumClipboardFormats;
  decltype(&GetClipboardData) get = GetClipboardData;
  decltype(&EmptyClipboard) empty = EmptyClipboard;
  decltype(&SetClipboardData) set = SetClipboardData;
  decltype(&GetClipboardSequenceNumber) sequence = GetClipboardSequenceNumber;
  decltype(&GetClipboardOwner) owner = GetClipboardOwner;
};

class WinTextInjector {
public:
  static std::string inject(HWND owner, const WinFocusMonitor &focus,
                            const Target &target, std::string_view text,
                            bool clipboard = false);
  static std::wstring unicode(std::string_view text);
  static std::string paste(HWND owner, const std::wstring &text,
                           const std::function<std::string(DWORD)> &send,
                           const ClipboardApi &api);
};

// The Qt owner supplies the event queue, timer and presentation callbacks.
struct WinPlatform : IWinPlatform {
  explicit WinPlatform(HWND owner) : window(owner) {}
  Target focus(bool wantAnchor = false) override {
    return monitor.focus(wantAnchor && captureAnchor);
  }
  std::string injectText(const Target &target,
                         const std::string &text) override {
    return WinTextInjector::inject(window, monitor, target, text, clipboard);
  }
  HWND window;
  WinFocusMonitor monitor;
  bool clipboard = false;
  bool captureAnchor = false;
};
} // namespace vt
