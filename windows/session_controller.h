#pragma once

#include "../fcitx5/core_api.h"
#include <atomic>
#include <chrono>
#include <string>
#include <vector>

namespace vt {
enum class HookMode { Idle, Holding, Continuous, Finishing, Polishing };
enum class Action {
  None,
  Press,
  ShortRelease,
  Finish,
  Cancel,
  Skip,
  FocusChanged
};
struct AnchorRect {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
  bool valid = false;
};
struct Target {
  uintptr_t hwnd = 0;
  std::vector<int> runtimeId;
  uint32_t epoch = 0;
  bool elevated = false;
  bool password = false;
  std::string error;
  AnchorRect anchor;
  bool operator==(const Target &other) const {
    return hwnd == other.hwnd && runtimeId == other.runtimeId &&
           epoch == other.epoch && elevated == other.elevated &&
           password == other.password && error == other.error;
  }
};
struct CoreEvent {
  uint64_t generation;
  int kind;
  std::string text;
};

struct IWinPlatform {
  virtual ~IWinPlatform() = default;
  std::atomic<HookMode> hookMode{HookMode::Idle};
  virtual Target focus(bool wantAnchor = false) = 0;
  // Return a nonempty error on failure. Recheck focus after any modifier wait.
  virtual std::string injectText(const Target &, const std::string &) = 0;
  // Enqueue only, never dispatch on the Rust callback thread. The host owns
  // the queue and must discard pending events on controller destruction.
  virtual void postCore(CoreEvent) = 0;
  virtual void scheduleTimeout(uint64_t generation, uint64_t ms) = 0;
  virtual void error(const std::string &) = 0;
  virtual void delivered(const std::string &raw, const std::string &text,
                         const std::string &reason, uint64_t milliseconds) = 0;
  virtual void changed(HookMode) {}
  virtual void level(int) {}
  virtual void preview(const std::string &) {}
  virtual void sessionAnchor(const AnchorRect &) {}
};

class SessionController {
public:
  explicit SessionController(IWinPlatform &host) : host_(host) {}
  ~SessionController();
  SessionController(const SessionController &) = delete;
  SessionController &operator=(const SessionController &) = delete;
  bool reload(const std::string &device, bool preRoll);
  HookMode mode() const { return mode_; }
  void action(Action action, uint32_t epoch, uintptr_t hwnd);
  void toggle();
  void stop();
  void handle(CoreEvent event);

private:
  struct Context {
    IWinPlatform *host;
    uint64_t generation;
  } context_{nullptr, 0};
  static void callback(void *user, int kind, const char *text);
  void start(Target target, HookMode mode);
  void finish();
  void change(HookMode mode);
  void commit(std::string text, std::string reason = {});
  void reject(const std::string &error);
  IWinPlatform &host_;
  HookMode mode_ = HookMode::Idle;
  Target target_;
  Mic *mic_ = nullptr;
  VtSession *session_ = nullptr;
  std::string partial_, original_;
  std::chrono::steady_clock::time_point polishing_;
};
} // namespace vt
