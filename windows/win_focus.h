#pragma once

#include "session_controller.h"
#include <windows.h>

namespace vt {
class WinFocusMonitor {
public:
  // Both calls belong to the hook thread, which keeps pumping while UIA runs.
  bool install(WINEVENTPROC handler);
  void uninstall();
  uint32_t epoch() const { return epoch_.load(); }
  void invalidate() { ++epoch_; }
  Target focus(bool wantAnchor = false) const;
  bool current(const Target &target) const;

private:
  std::atomic<uint32_t> epoch_{0};
  HWINEVENTHOOK foreground_ = nullptr, object_ = nullptr;
};
} // namespace vt
