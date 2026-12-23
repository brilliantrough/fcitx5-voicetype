// Only linked into the isolated test addon, never into the installed module.
#include "../fcitx5/core_api.h"
#include <cstdlib>
#include <string>
#include <fstream>
struct Mic {};
Mic *vt_mic_new(const char *) { return new Mic; }
void vt_mic_free(Mic *mic) { delete mic; }
struct VtSession { VtCallback send; void *user; };
VtSession *vt_session_start(const VtConfig *, VtCallback send, void *user) {
    send(user, VT_LEVEL_BASE + 42, "");
    send(user, VT_EVENT_PARTIAL, "测试");
    return new VtSession{send, user};
}
void vt_session_finish(VtSession *s) {
    std::string action;
    std::ifstream(std::string(std::getenv("XDG_CONFIG_HOME")) + "/action") >> action;
    if (!action.empty()) s->send(s->user, VT_EVENT_POLISHING, "原文");
    if (action == "wait") return;
    if (action == "same") s->send(s->user, VT_EVENT_FINAL, "原文");
    else if (action == "fail") s->send(s->user, VT_EVENT_FALLBACK, "api");
    else if (action == "reject") s->send(s->user, VT_EVENT_FALLBACK, "rejected");
    else s->send(s->user, VT_EVENT_FINAL, "测试完成");
}
void vt_session_free(VtSession *s) { delete s; }
