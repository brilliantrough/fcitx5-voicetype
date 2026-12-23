#pragma once

// C ABI of the Rust core (src/lib.rs).
extern "C" {
struct Mic;
Mic *vt_mic_new(const char *device);
void vt_mic_free(Mic *mic);
struct VtConfig {
    const char *ark_api_key;
    const char *speech_api_key;
    const char *hotwords;
    const char *context;
    const Mic *mic;
};
struct VtSession;
using VtCallback = void (*)(void *user, int kind, const char *text);
VtSession *vt_session_start(const VtConfig *cfg, VtCallback cb, void *user);
void vt_session_finish(VtSession *s);
void vt_session_free(VtSession *s);
}
constexpr int VT_EVENT_PARTIAL = 0;
constexpr int VT_EVENT_FINAL = 1;
constexpr int VT_EVENT_ERROR = 2;
constexpr int VT_EVENT_POLISHING = 3;
constexpr int VT_EVENT_FALLBACK = 4;
constexpr int VT_LEVEL_BASE = 100; // + peak level, 0..100
