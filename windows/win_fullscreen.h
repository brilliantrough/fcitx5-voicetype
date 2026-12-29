#pragma once

#include <string_view>
#include <windows.h>

namespace vt {
struct FullscreenRect {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
};

struct FullscreenCandidate {
  FullscreenRect bounds;
  FullscreenRect monitor;
  FullscreenRect workArea;
  bool zoomed = false;
  bool hasCaption = false;
  bool hasThickFrame = false;
};

struct BarVisibility {
  bool userHidden = false;
  bool fullscreenHidden = false;
  bool shouldShow() const { return !userHidden && !fullscreenHidden; }
};

bool isIgnoredFullscreenClass(std::wstring_view className);
bool isFullscreenCandidate(const FullscreenCandidate &candidate);
bool monitorHasFullscreenWindow(HMONITOR monitor, DWORD ownPid);
} // namespace vt
