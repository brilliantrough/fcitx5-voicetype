#pragma once

#include <cstddef>
#include <cstdint>

// C ABI of the Rust core (src/lib.rs and src/polish.rs).
extern "C" {
struct Mic;
Mic *vt_mic_new(const char *device);
Mic *vt_mic_new_with_mode(const char *device, int pre_roll_enabled);
int vt_has_asr_config(const char *ark_key, const char *speech_key);
void vt_mic_free(Mic *mic);
struct VtConfig {
  const char *ark_api_key;
  const char *speech_api_key;
  const char *hotwords;
  const char *context;
  const Mic *mic;
};
struct VtSession;
// Copy text and dispatch asynchronously; never reenter vt_session_free here.
using VtCallback = void (*)(void *user, int kind, const char *text);
VtSession *vt_session_start(const VtConfig *cfg, VtCallback cb, void *user);
void vt_session_finish(VtSession *s);
void vt_session_free(VtSession *s);
uint64_t vt_polish_timeout_ms(std::size_t chars);
}
constexpr int VT_EVENT_PARTIAL = 0;
constexpr int VT_EVENT_FINAL = 1;
constexpr int VT_EVENT_ERROR = 2;
constexpr int VT_EVENT_POLISHING = 3;
constexpr int VT_EVENT_FALLBACK = 4;
// When local corrections apply, the original final sets the budget and
// comparison.
constexpr int VT_EVENT_ORIGINAL = 5;
constexpr int VT_LEVEL_BASE = 100; // + peak level, 0..100
