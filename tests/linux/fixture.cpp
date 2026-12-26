// Only linked into the isolated test addon, never into the installed module.
#include <voicetype/core_api.h>
#include <cassert>
#include <cstdlib>
#include <fstream>
#include <string>

// Use a distinctive deadline to verify the plugin honors the core’s budget.
uint64_t vt_polish_timeout_ms(std::size_t chars) {
  assert(chars == 2 || chars == 4);
  return chars == 4 ? 6000
                    : 5000; // 识别错词 vs. the shorter local fallback 原文
}

struct Mic {};
Mic *vt_mic_new(const char *device) { return vt_mic_new_with_mode(device, 1); }
Mic *vt_mic_new_with_mode(const char *, int) { return new Mic; }
int vt_has_asr_config(const char *ark, const char *speech) {
  return (ark && *ark) || (speech && *speech);
}
void vt_mic_free(Mic *mic) { delete mic; }
struct VtSession {
  VtCallback send;
  void *user;
};
VtSession *vt_session_start(const VtConfig *, VtCallback send, void *user) {
  if (std::ifstream(std::string(std::getenv("XDG_CONFIG_HOME")) + "/no-start"))
    return nullptr;
  send(user, VT_LEVEL_BASE + 42, "");
  send(user, VT_EVENT_PARTIAL, "测试");
  return new VtSession{send, user};
}
void vt_session_finish(VtSession *s) {
  std::string action;
  std::ifstream(std::string(std::getenv("XDG_CONFIG_HOME")) + "/action") >>
      action;
  if (action.starts_with("correct-")) {
    s->send(s->user, VT_EVENT_ORIGINAL, "识别错词");
    action.erase(0, 8);
    if (action == "raw") {
      s->send(s->user, VT_EVENT_FINAL, "原文");
      return;
    }
  }
  if (!action.empty())
    s->send(s->user, VT_EVENT_POLISHING, "原文");
  if (action == "wait")
    return;
  if (action == "same")
    s->send(s->user, VT_EVENT_FINAL, "原文");
  else if (action == "keep")
    s->send(s->user, VT_EVENT_FINAL, "识别错词");
  else if (action == "fail")
    s->send(s->user, VT_EVENT_FALLBACK, "api");
  else if (action == "reject")
    s->send(s->user, VT_EVENT_FALLBACK, "rejected");
  else
    s->send(s->user, VT_EVENT_FINAL, "测试完成");
}
void vt_session_free(VtSession *s) { delete s; }
