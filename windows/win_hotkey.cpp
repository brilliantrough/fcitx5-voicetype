#include "win_hotkey.h"
#ifdef _WIN32
#include "win_focus.h"
#include <future>
#include <stdexcept>
#endif

namespace vt {
namespace {
unsigned modifier(unsigned key) {
  switch (key) {
  case 0x12:
  case 0xa4:
  case 0xa5:
    return 1;
  case 0x11:
  case 0xa2:
  case 0xa3:
    return 2;
  case 0x10:
  case 0xa0:
  case 0xa1:
    return 4;
  case 0x5b:
  case 0x5c:
    return 8;
  default:
    return 0;
  }
}
} // namespace

void KeyState::foregroundChanged() {
  consumed_.reset();
  trigger_ = 0;
}

Decision KeyState::processKeyEvent(KeyEvent e, Hotkey hot,
                                   std::atomic<HookMode> &mode) {
  // AltGr synthesizes a fake left Ctrl with the 0x200 scan-code bit.
  if (e.injected || e.key > 255 || (e.key == 0xa2 && (e.scan & 0x200)))
    return {};
  const auto id =
      e.scan ? ((e.scan & 255) | (e.extended ? 256u : 0u)) : 512 + e.key;
  const bool repeat = down_[id];
  down_[id] = !e.up;
  auto state = mode.load();
  if (e.up) {
    modifiers_[e.key] = false;
    if (!consumed_[id])
      return {};
    consumed_[id] = false;
    if (id == trigger_ && state == HookMode::Holding) {
      trigger_ = 0;
      const bool tap = e.time - pressed_ < 300;
      if (mode.compare_exchange_strong(state, tap ? HookMode::Continuous
                                                  : HookMode::Finishing))
        return {true, tap ? Action::ShortRelease : Action::Finish};
    }
    return {true};
  }
  if (consumed_[id])
    return {true};
  unsigned mods = 0;
  for (unsigned k : {0x10u, 0x11u, 0x12u, 0x5bu, 0x5cu, 0xa0u, 0xa1u, 0xa2u,
                     0xa3u, 0xa4u, 0xa5u})
    if (modifiers_[k])
      mods |= modifier(k);
  const bool isModifier = modifier(e.key) != 0;
  if (isModifier)
    modifiers_[e.key] = true;
  const bool match = hot.key == e.key || (hot.key >= 0x10 && hot.key <= 0x12 &&
                                          modifier(hot.key) == modifier(e.key));
  Action action = Action::None;
  if (e.key == 0x1b && state != HookMode::Idle) {
    action = Action::Cancel;
  } else if (!repeat && match && hot.modifiers == mods) {
    if (state == HookMode::Idle &&
        mode.compare_exchange_strong(state, HookMode::Holding)) {
      pressed_ = e.time;
      trigger_ = id;
      action = Action::Press;
    } else if (state == HookMode::Polishing) {
      action = Action::Skip;
    } else if (state == HookMode::Continuous &&
               mode.compare_exchange_strong(state, HookMode::Finishing)) {
      action = Action::Finish;
    }
  } else if (!isModifier && state == HookMode::Continuous) {
    if (mode.compare_exchange_strong(state, HookMode::Finishing))
      action = Action::Finish;
  } else if (e.key != 0x0d ||
             (state != HookMode::Finishing && state != HookMode::Polishing)) {
    return {};
  }
  consumed_[id] = true;
  return {true, action};
}

#ifdef _WIN32
static thread_local WinHotkeyHook *active;
static_assert(sizeof(WPARAM) == 8 && std::atomic<Hotkey>::is_always_lock_free &&
              std::atomic<HookMode>::is_always_lock_free);

WinHotkeyHook::WinHotkeyHook(HWND owner, UINT message, WinFocusMonitor &focus,
                             std::atomic<HookMode> &mode, Hotkey hotkey,
                             UINT foregroundMessage)
    : owner_(owner), message_(message), foregroundMessage_(foregroundMessage),
      focus_(focus), mode_(mode), hotkey_(hotkey) {
  std::promise<DWORD> ready;
  auto started = ready.get_future();
  thread_ = std::thread([this, &ready] {
    active = this;
    MSG msg{};
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
    auto hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard,
                                  GetModuleHandleW(nullptr), 0);
    const bool ok = hook && focus_.install(focusChanged);
    ready.set_value(ok ? GetCurrentThreadId() : 0);
    while (ok && GetMessageW(&msg, nullptr, 0, 0) > 0) {
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    focus_.uninstall();
    if (hook)
      UnhookWindowsHookEx(hook);
    active = nullptr;
  });
  threadId_ = started.get();
  if (!threadId_) {
    thread_.join();
    throw std::runtime_error("无法注册听写按键或焦点监视器");
  }
}

WinHotkeyHook::~WinHotkeyHook() {
  PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
  thread_.join();
}

void WinHotkeyHook::configure(Hotkey hotkey) { hotkey_.store(hotkey); }

bool WinHotkeyHook::post(Action action) {
  const WPARAM code =
      (static_cast<WPARAM>(focus_.epoch()) << 8) | static_cast<WPARAM>(action);
  return PostMessageW(owner_, message_, code,
                      reinterpret_cast<LPARAM>(GetForegroundWindow())) != FALSE;
}

void WinHotkeyHook::dispatch(SessionController &controller, WPARAM code,
                             LPARAM window) {
  controller.action(static_cast<Action>(code & 255),
                    static_cast<uint32_t>(code >> 8),
                    static_cast<uintptr_t>(window));
}

void CALLBACK WinHotkeyHook::focusChanged(HWINEVENTHOOK, DWORD event, HWND,
                                          LONG, LONG, DWORD, DWORD) {
  active->focus_.invalidate();
  if (event == EVENT_SYSTEM_FOREGROUND) {
    active->keys_.foregroundChanged();
    if (active->foregroundMessage_)
      PostMessageW(active->owner_, active->foregroundMessage_, 0, 0);
  }
  if (active->mode_.load() != HookMode::Idle)
    active->post(Action::FocusChanged);
}

LRESULT CALLBACK WinHotkeyHook::keyboard(int code, WPARAM msg, LPARAM data) {
  if (code == HC_ACTION) {
    const auto &e = *reinterpret_cast<const KBDLLHOOKSTRUCT *>(data);
    const auto d = active->keys_.processKeyEvent(
        {e.vkCode, e.scanCode, e.time, (e.flags & LLKHF_UP) != 0,
         (e.flags & LLKHF_EXTENDED) != 0, (e.flags & LLKHF_INJECTED) != 0},
        active->hotkey_.load(), active->mode_);
    if (d.action == Action::Cancel)
      active->focus_.invalidate();
    if (d.action != Action::None && !active->post(d.action)) {
      active->focus_.invalidate();
      if (d.action == Action::Press)
        active->mode_.store(HookMode::Idle);
    }
    if (d.consume)
      return 1;
  }
  return CallNextHookEx(nullptr, code, msg, data);
}
#endif
} // namespace vt
