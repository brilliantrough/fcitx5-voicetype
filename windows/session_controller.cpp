#include "session_controller.h"
#include <algorithm>
#include <utility>

namespace vt {
namespace {
std::string refusal(const Target &target) {
  if (!target.error.empty())
    return target.error;
  if (target.elevated)
    return "UIPI：不能向高权限窗口输入";
  if (target.password)
    return "密码框禁止听写";
  if (!target.hwnd || target.runtimeId.empty())
    return "无法确认输入焦点";
  return {};
}
} // namespace

SessionController::~SessionController() {
  stop();
  vt_mic_free(mic_);
}

bool SessionController::reload(const std::string &device, bool preRoll) {
  stop();
  vt_mic_free(mic_);
  mic_ = vt_has_asr_config(nullptr, nullptr)
             ? vt_mic_new_with_mode(device.c_str(), preRoll ? 1 : 0)
             : nullptr;
  return mic_ != nullptr;
}

void SessionController::change(HookMode mode) {
  // Physical key transitions can already be ahead of the UI message queue.
  auto previous = mode_;
  mode_ = mode;
  if (mode == HookMode::Holding || mode == HookMode::Continuous)
    host_.hookMode.compare_exchange_strong(previous, mode);
  else
    host_.hookMode.store(mode);
  host_.changed(mode);
}

void SessionController::reject(const std::string &error) {
  stop();
  host_.error(error);
}

void SessionController::start(Target target, HookMode mode) {
  if (auto error = refusal(target); !error.empty())
    return reject(error);
  if (!mic_ || !vt_has_asr_config(nullptr, nullptr))
    return reject("请检查 VoiceType 配置和语音密钥");
  const auto current = host_.focus(true);
  if (auto error = refusal(current); !error.empty())
    return reject(error);
  if (current != target)
    return reject("开麦前焦点已变化");
  target_ = std::move(target);
  context_ = {&host_, context_.generation + 1};
  VtConfig config{nullptr, nullptr, nullptr, nullptr, mic_};
  session_ = vt_session_start(&config, callback, &context_);
  if (!session_)
    return reject("无法启动听写");
  host_.sessionAnchor(current.anchor);
  change(mode);
}

void SessionController::finish() {
  change(HookMode::Finishing);
  vt_session_finish(session_);
}

void SessionController::stop() {
  if (session_) {
    vt_session_free(session_);
    session_ = nullptr;
    partial_.clear();
    original_.clear();
    change(HookMode::Idle);
  } else {
    host_.hookMode.store(HookMode::Idle);
  }
}

void SessionController::toggle() {
  if (!session_)
    start(host_.focus(), HookMode::Continuous);
  else if (mode_ == HookMode::Polishing)
    commit(partial_, "skipped");
  else if (mode_ != HookMode::Finishing)
    finish();
}

void SessionController::action(Action action, uint32_t epoch, uintptr_t hwnd) {
  if (action == Action::Press && !session_ && mode_ == HookMode::Idle) {
    auto target = host_.focus();
    if (target.error.empty() && (target.epoch != epoch || target.hwnd != hwnd))
      return reject("触发后焦点已变化");
    start(std::move(target), HookMode::Holding);
  } else if (session_) {
    if (action == Action::Cancel)
      stop();
    else if (epoch != target_.epoch || hwnd != target_.hwnd)
      reject("焦点已变化，本次听写作废");
    else if (action == Action::ShortRelease && mode_ == HookMode::Holding)
      change(HookMode::Continuous);
    else if (action == Action::Finish &&
             (mode_ == HookMode::Holding || mode_ == HookMode::Continuous))
      finish();
    else if (action == Action::Skip && mode_ == HookMode::Polishing)
      commit(partial_, "skipped");
  }
}

void SessionController::commit(std::string text, std::string reason) {
  const bool polish = mode_ == HookMode::Polishing;
  const auto elapsed = std::chrono::steady_clock::now() - polishing_;
  const auto ms =
      std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
  std::string raw = polish ? partial_ : text;
  if (reason.empty())
    reason = !polish ? "raw" : (text == raw ? "unchanged" : "edited");
  if (!original_.empty()) {
    if (text == raw)
      reason = "corrected:" + reason;
    else if (text == original_)
      reason = "unchanged";
    raw = std::move(original_);
  }
  const auto target = target_;
  if (session_) {
    vt_session_free(session_);
    session_ = nullptr;
  }
  partial_.clear();
  original_.clear();
  if (text.empty()) {
    change(HookMode::Idle);
    return;
  }
  // Keep Enter interception and Esc cancellation armed until delivery returns,
  // then disarm to Idle before reporting error/delivered so UI notices stay visible.
  std::string deliveryError;
  {
    change(HookMode::Finishing);
    struct Disarm {
      SessionController *self;
      ~Disarm() { self->change(HookMode::Idle); }
    } disarm{this};
    const auto current = host_.focus();
    if (auto error = refusal(current); !error.empty())
      deliveryError = std::move(error);
    else if (current != target)
      deliveryError = "提交前焦点已变化";
    else
      deliveryError = host_.injectText(target, text);
  }
  if (!deliveryError.empty())
    return host_.error(deliveryError);
  host_.delivered(raw, text, reason, polish ? static_cast<uint64_t>(ms) : 0);
}

void SessionController::callback(void *user, int kind, const char *text) {
  const auto &ctx = *static_cast<Context *>(user);
  ctx.host->postCore({ctx.generation, kind, text ? text : ""});
}

void SessionController::handle(CoreEvent event) {
  if (!session_ || event.generation != context_.generation)
    return;
  if (event.kind >= VT_LEVEL_BASE) {
    if (mode_ != HookMode::Finishing)
      host_.level(event.kind - VT_LEVEL_BASE);
    return;
  }
  switch (event.kind) {
  case VT_EVENT_PARTIAL:
    partial_ = std::move(event.text);
    host_.preview(partial_);
    break;
  case VT_EVENT_ORIGINAL:
    original_ = std::move(event.text);
    break;
  case VT_EVENT_POLISHING: {
    partial_ = std::move(event.text);
    const auto &raw = original_.empty() ? partial_ : original_;
    const auto chars =
        std::count_if(raw.begin(), raw.end(),
                      [](unsigned char c) { return (c & 0xc0) != 0x80; });
    polishing_ = std::chrono::steady_clock::now();
    change(HookMode::Polishing);
    host_.preview(partial_);
    host_.scheduleTimeout(event.generation,
                          vt_polish_timeout_ms(static_cast<size_t>(chars)));
    break;
  }
  case VT_EVENT_FINAL:
    if (event.text.empty())
      commit(partial_, "draft");
    else
      commit(std::move(event.text));
    break;
  case VT_EVENT_FALLBACK:
  case VT_EVENT_ERROR:
    if (mode_ == HookMode::Polishing)
      commit(partial_, event.kind == VT_EVENT_FALLBACK ? event.text : "api");
    else
      reject(event.text);
    break;
  }
}
} // namespace vt
