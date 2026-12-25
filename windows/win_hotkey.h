#pragma once

#include "session_controller.h"
#include <bitset>
#ifdef _WIN32
#include <thread>
#include <windows.h>
#endif

namespace vt {
// Modifier bits are MOD_ALT/CONTROL/SHIFT/WIN; key is a Win32 virtual key.
struct Hotkey {
  unsigned key = 0x77; // F8
  unsigned modifiers = 0;
};
struct KeyEvent {
  unsigned key, scan;
  uint32_t time;
  bool up = false, extended = false, injected = false;
};
struct Decision {
  bool consume = false;
  Action action = Action::None;
};
class KeyState {
public:
  Decision processKeyEvent(KeyEvent event, Hotkey hotkey,
                           std::atomic<HookMode> &mode);
  void foregroundChanged();

private:
  std::bitset<768> consumed_, down_;
  std::bitset<256> modifiers_;
  unsigned trigger_ = 0;
  uint32_t pressed_ = 0;
};

#ifdef _WIN32
class WinFocusMonitor;
class WinHotkeyHook {
public:
  // The owner window forwards (WPARAM action | epoch << 8, LPARAM hwnd)
  // to dispatch() on the controller thread. Requires x64.
  WinHotkeyHook(HWND owner, UINT message, WinFocusMonitor &focus,
                std::atomic<HookMode> &mode, Hotkey hotkey = {});
  ~WinHotkeyHook();
  static void dispatch(SessionController &controller, WPARAM code,
                       LPARAM window);
  void configure(Hotkey hotkey);

private:
  static LRESULT CALLBACK keyboard(int code, WPARAM msg, LPARAM data);
  static void CALLBACK focusChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG,
                                    DWORD, DWORD);
  bool post(Action action);
  HWND owner_;
  UINT message_;
  WinFocusMonitor &focus_;
  std::atomic<HookMode> &mode_;
  std::atomic<Hotkey> hotkey_;
  KeyState keys_;
  DWORD threadId_ = 0;
  std::thread thread_;
};
#endif
} // namespace vt
