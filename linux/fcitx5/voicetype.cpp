#include "voicetype.h"

#include <algorithm>

#include <fcitx-config/iniparser.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/addonfactory.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/text.h>
#include <fcitx/userinterface.h>

using namespace fcitx;

static constexpr char CONF_PATH[] = "conf/voicetype.conf";

VoiceType::VoiceType(Instance *instance) : instance_(instance) {
  dispatcher_.attach(&instance_->eventLoop());
  reloadConfig();
  if (bus_.isOpen()) {
    bus_.attachEventLoop(&instance_->eventLoop());
    bus_.addObjectVTable("/VoiceType", "org.fcitx.VoiceType", *this);
    bus_.requestName("org.fcitx.VoiceType", dbus::RequestNameFlag::None);
  }
  handlers_.emplace_back(instance_->watchEvent(
      EventType::InputContextKeyEvent, EventWatcherPhase::PreInputMethod,
      [this](Event &event) { keyEvent(static_cast<KeyEvent &>(event)); }));
  handlers_.emplace_back(
      instance_->watchEvent(EventType::InputContextFocusOut,
                            EventWatcherPhase::Default, [this](Event &event) {
                              auto &e = static_cast<InputContextEvent &>(event);
                              if (e.inputContext() != ic_.get())
                                return;
                              consumed_.clear();
                              stop();
                            }));
  handlers_.emplace_back(instance_->watchEvent(
      EventType::InputContextCapabilityChanged, EventWatcherPhase::Default,
      [this](Event &event) {
        auto &e = static_cast<CapabilityChangedEvent &>(event);
        if (e.inputContext() == ic_.get() &&
            e.newFlags().testAny(CapabilityFlag::PasswordOrSensitive)) {
          stop();
        }
      }));
}

VoiceType::~VoiceType() {
  pendingReload_ = false;
  stop();
  vt_mic_free(mic_);
  releaseSlot();
  dispatcher_.detach();
}

void VoiceType::reloadConfig() {
  if (mode_ != Mode::Idle) {
    pendingReload_ = true;
    return;
  }
  pendingReload_ = false;
  readAsIni(config_, CONF_PATH);
  updateMicrophone();
  FCITX_INFO() << "voicetype: hotkeys " << Key::keyListToString(*config_.hotkey)
               << ", key configured: " << std::boolalpha << (mic_ != nullptr);
}

void VoiceType::setConfig(const RawConfig &raw) {
  config_.load(raw, true);
  safeSaveAsIni(config_, CONF_PATH);
  reloadConfig();
}

void VoiceType::updateMicrophone() {
  const bool enabled = vt_has_asr_config(config_.arkApiKey->c_str(),
                                         config_.speechApiKey->c_str());
  if (enabled && mic_ && device_ == *config_.audioDevice)
    return;
  vt_mic_free(mic_);
  device_ = *config_.audioDevice;
  mic_ = enabled ? vt_mic_new(device_.c_str()) : nullptr;
}

std::string VoiceType::state() const {
  if (mode_ == Mode::Idle)
    return "idle";
  if (mode_ == Mode::Polishing)
    return "polishing";
  return mode_ == Mode::Finishing ? "finishing" : "recording";
}

bool VoiceType::toggle() {
  if (!session_)
    return start(instance_->lastFocusedInputContext(), false);
  if (mode_ == Mode::Polishing)
    commit(partial_, "skipped");
  else if (mode_ != Mode::Finishing)
    finish();
  return true;
}

void VoiceType::keyEvent(KeyEvent &event) {
  const auto key = event.key();
  const auto sym = key.sym();
  // Shift can change the keysym between press and release. Some clients omit
  // keycodes.
  const int id =
      event.rawKey().code() ? event.rawKey().code() : -static_cast<int>(sym);
  const bool owner = event.inputContext() == ic_.get();
  if (event.isRelease()) {
    if (!owner)
      return;
    auto held = consumed_.find(id);
    // Without a hardware code, pair the printable stop key even if Shift
    // changed.
    if (held == consumed_.end() && id < 0 && Key::keySymToUnicode(sym) >= ' ') {
      held = std::find_if(consumed_.begin(), consumed_.end(), [](int code) {
        return code < 0 &&
               Key::keySymToUnicode(static_cast<KeySym>(-code)) >= ' ';
      });
    }
    if (held == consumed_.end())
      return;
    const bool releasedTrigger = *held == trigger_;
    consumed_.erase(held);
    if (mode_ == Mode::Pressed && releasedTrigger) {
      if (now(CLOCK_MONOTONIC) - started_ < 300000) {
        mode_ = Mode::Continuous;
      } else {
        finish();
      }
    }
    event.filterAndAccept();
    return;
  }
  if (owner && consumed_.count(id)) {
    event.filterAndAccept(); // includes auto-repeat until physical release
    return;
  }
  const auto &keys = *config_.hotkey;
  const bool hot = std::any_of(keys.begin(), keys.end(), [&](const Key &k) {
    return k.isModifier() ? sym == k.sym() : key.check(k);
  });
  if (session_ && !owner)
    return;
  if (session_ && sym == FcitxKey_Escape) {
    stop();
  } else if (hot) {
    if (!session_) {
      if (!start(event.inputContext(), true))
        return;
      trigger_ = id;
    } else if (mode_ == Mode::Polishing) {
      commit(partial_, "skipped");
    } else if (mode_ == Mode::Continuous) {
      finish();
    }
  } else if (mode_ == Mode::Continuous && !key.isModifier()) {
    finish();
  } else if ((mode_ != Mode::Finishing && mode_ != Mode::Polishing) ||
             (sym != FcitxKey_Return && sym != FcitxKey_KP_Enter)) {
    return;
  }
  consumed_.insert(id);
  event.filterAndAccept();
}

bool VoiceType::start(InputContext *ic, bool pressed) {
  if (!mic_ || !ic || !ic->hasFocus() ||
      ic->capabilityFlags().testAny(CapabilityFlag::PasswordOrSensitive)) {
    return false;
  }
  if (ic != ic_.get())
    consumed_.clear();
  clearTimer_.reset();
  ic->reset();
  ic_ = ic->watch();
  partial_.clear();
  started_ = now(CLOCK_MONOTONIC);
  mode_ = pressed ? Mode::Pressed : Mode::Continuous;
  ctx_ = std::make_unique<Ctx>(Ctx{this, ++gen_});

  VtConfig cfg{config_.arkApiKey->c_str(), config_.speechApiKey->c_str(),
               config_.hotwords->c_str(), config_.context->c_str(), mic_};
  session_ = vt_session_start(&cfg, &VoiceType::onCoreEvent, ctx_.get());
  if (!session_) {
    mode_ = Mode::Idle;
    ctx_.reset();
    clearPanel();
    ic_ = {};
    changed(state());
    return false;
  }
  showStatus("🎙", false);
  changed(state());
  return true;
}

void VoiceType::finish() {
  mode_ = Mode::Finishing;
  changed(state());
  vt_session_finish(session_);
  showStatus("🎙 …", false);
}

void VoiceType::commit(std::string text, std::string reason) {
  const bool polishing = mode_ == Mode::Polishing;
  const auto ms = polishing ? (now(CLOCK_MONOTONIC) - started_) / 1000 : 0;
  std::string raw = polishing ? std::move(partial_) : text;
  if (reason.empty()) {
    reason = !polishing ? "raw" : (text == raw ? "unchanged" : "edited");
  }
  if (!original_.empty()) {
    if (text == raw)
      reason = "corrected:" + reason;
    else if (text == original_)
      reason = "unchanged";
    raw = std::move(original_);
  }
  auto *ic = ic_.get();
  stop();
  if (ic && ic->hasFocus() && !text.empty() &&
      !ic->capabilityFlags().testAny(CapabilityFlag::PasswordOrSensitive)) {
    ic->commitString(text);
    // Unicast only: a normal D-Bus signal would broadcast dictation.
    deliveredTo("org.fcitx.VoiceType.Bar", raw, text, reason,
                static_cast<uint32_t>(ms));
  }
}

// Releases the core session; safe to call when idle.
void VoiceType::stop() {
  if (!session_) {
    return;
  }
  vt_session_free(session_); // no callbacks after this returns
  session_ = nullptr;
  ctx_.reset();
  mode_ = Mode::Idle;
  if (pendingReload_)
    reloadConfig();
  changed(state());
  clearPanel();
  partial_.clear();
  original_.clear();
}

// Runs on the core's worker thread: hop onto the fcitx event loop.
void VoiceType::onCoreEvent(void *user, int kind, const char *text) {
  auto *ctx = static_cast<Ctx *>(user);
  auto *self = ctx->self;
  self->dispatcher_.schedule(
      [self, gen = ctx->gen, kind, s = std::string(text ? text : "")] {
        self->handleEvent(gen, kind, s);
      });
}

void VoiceType::handleEvent(uint64_t gen, int kind, const std::string &text) {
  if (gen != gen_ || !session_) {
    return; // stale event from a session that was already stopped
  }
  if (kind >= VT_LEVEL_BASE) {
    if (mode_ != Mode::Finishing)
      level(kind - VT_LEVEL_BASE);
    return;
  }
  switch (kind) {
  case VT_EVENT_PARTIAL:
    partial_ = text;
    showPreedit(text);
    break;
  case VT_EVENT_ORIGINAL:
    original_ = text;
    break;
  case VT_EVENT_POLISHING: {
    const auto &raw = original_.empty() ? text : original_;
    partial_ = text;
    mode_ = Mode::Polishing;
    started_ = now(CLOCK_MONOTONIC);
    showPreedit(text);
    showStatus("正在润色…", false);
    // Bound the entire stage independently of file access and the HTTP worker.
    clearTimer_ = instance_->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC,
        started_ + vt_polish_timeout_ms(utf8::length(raw)) * 1000, 0,
        [this, gen](EventSourceTime *, uint64_t) {
          handleEvent(gen, VT_EVENT_FALLBACK, "timeout");
          return false;
        });
    changed(state());
    break;
  }
  case VT_EVENT_FINAL:
    commit(text.empty() ? partial_ : text, text.empty() ? "draft" : "");
    break;
  case VT_EVENT_FALLBACK:
  case VT_EVENT_ERROR:
    if (mode_ == Mode::Polishing) {
      commit(partial_, kind == VT_EVENT_FALLBACK ? text : "api");
      break;
    }
    FCITX_ERROR() << "voicetype: " << text;
    stop();
    showStatus("⚠ " + text, true);
    break;
  }
}

void VoiceType::showPreedit(const std::string &text) {
  auto *ic = ic_.get();
  if (!ic) {
    return;
  }
  Text preedit(text, TextFormatFlags(TextFormatFlag::Underline) |
                         TextFormatFlag::DontCommit);
  preedit.setCursor(text.size());
  auto &panel = ic->inputPanel();
  if (ic->capabilityFlags().test(CapabilityFlag::Preedit)) {
    panel.setClientPreedit(preedit);
  } else {
    panel.setPreedit(preedit);
  }
  ic->updatePreedit();
  ic->updateUserInterface(UserInterfaceComponent::InputPanel);
}

void VoiceType::showStatus(const std::string &text, bool autoClear) {
  auto *ic = ic_.get();
  if (!ic) {
    return;
  }
  ic->inputPanel().setAuxUp(Text(text));
  ic->updateUserInterface(UserInterfaceComponent::InputPanel);
  if (autoClear) {
    clearTimer_ = instance_->eventLoop().addTimeEvent(
        CLOCK_MONOTONIC, now(CLOCK_MONOTONIC) + 4000000, 0,
        [this](EventSourceTime *, uint64_t) {
          clearPanel();
          return true;
        });
  }
}

void VoiceType::clearPanel() {
  clearTimer_.reset();
  auto *ic = ic_.get();
  if (!ic) {
    return;
  }
  ic->inputPanel().reset();
  ic->updatePreedit();
  ic->updateUserInterface(UserInterfaceComponent::InputPanel);
}

class VoiceTypeFactory : public AddonFactory {
public:
  AddonInstance *create(AddonManager *manager) override {
    return new VoiceType(manager->instance());
  }
};

#ifdef FCITX_ADDON_FACTORY_V2
FCITX_ADDON_FACTORY_V2(voicetype, VoiceTypeFactory);
#else
FCITX_ADDON_FACTORY(VoiceTypeFactory);
#endif
