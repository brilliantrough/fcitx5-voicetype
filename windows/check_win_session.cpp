#include "session_controller.h"
#include "win_hotkey.h"
#ifdef _WIN32
#include "win_injector.h"
#include "win_secfile.h"
#include <aclapi.h>
#include <map>
#else
#include <cstdlib>
#include <fstream>
#endif
#include <algorithm>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <stdexcept>
#include <thread>

extern "C" const unsigned char VT_OFFLINE_FIXTURE;

namespace {
using namespace vt;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;
const auto file = fs::current_path() / "VoiceType" / "config.json";
const std::string raw = "打开蓝图，再打开蓝图",
                  fallback = "打开Blue，再打开Blue";

void require(bool ok, const std::string &message) {
  if (!ok)
    throw std::runtime_error(message);
}

#ifdef _WIN32
void checkPrivateAcl(const fs::path &path) {
  PACL acl = nullptr;
  PSID owner = nullptr;
  PSECURITY_DESCRIPTOR sd = nullptr;
  require(GetNamedSecurityInfoW(
              path.c_str(), SE_FILE_OBJECT,
              OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner,
              nullptr, &acl, nullptr, &sd) == ERROR_SUCCESS,
          "cannot inspect private configuration");
  void *entry = nullptr;
  const bool single = acl && acl->AceCount == 1 && GetAce(acl, 0, &entry);
  const auto ace = static_cast<ACCESS_ALLOWED_ACE *>(entry);
  const bool ownerOnly = single &&
                         ace->Header.AceType == ACCESS_ALLOWED_ACE_TYPE &&
                         EqualSid(owner, &ace->SidStart);
  LocalFree(sd);
  require(ownerOnly, "directory/file granted another SID access");
}
#endif

void configure(const std::string &name) {
  const std::string doc =
      R"({"schema_version":1,"general":{"hotwords":["Qt"],"context":"single-context"},
    "asr":{"volcengine":{"speech_api_key":"single-speech-)" +
      name + R"("}},
    "polish":{"enabled":)" +
      (name == "raw" || name == "commit_arm" ? "false" : "true") + R"(,"active_profile":"test",
      "profiles":[{"id":"test","api_key":"single-polish","timeout_base_sec":3,"model":")" +
      name + R"("}]},
    "corrections":{"enabled":true,"words":{"蓝图":"Blue","未命中":"private-term"}}})";
#ifdef _WIN32
  std::string error, bytes;
  require(writePrivateFileAtomic(file, doc, error), error);
  checkPrivateAcl(file.parent_path());
  checkPrivateAcl(file);
  require(verifyPrivateFile(file, error) &&
              readPrivateFile(file, bytes, error) && bytes == doc,
          "secure file roundtrip");
#else
  fs::create_directories(file.parent_path());
  std::ofstream(file) << doc;
  fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
#endif
}

void testKeys() {
  KeyState keys;
  std::atomic<HookMode> state{HookMode::Idle};
  require(!keys.processKeyEvent({0x77, 66, 0, false, false, true}, {}, state)
               .consume,
          "injected key");
  require(!keys.processKeyEvent({0xa2, 0x21d, 0}, {0xa2}, state).consume,
          "AltGr pseudo Ctrl");
  for (unsigned mask = 0; mask < 16; ++mask) {
    keys = {};
    state = HookMode::Idle;
    unsigned bit = 1;
    for (unsigned mod : {0xa4u, 0xa2u, 0xa0u, 0x5bu}) {
      if (mask & bit)
        require(!keys.processKeyEvent({mod, 0, 1}, {'K', mask}, state).consume,
                "modifier alone");
      bit <<= 1;
    }
    auto event = [&](bool up, uint32_t time) {
      return keys.processKeyEvent({'K', 37, time, up}, {'K', mask}, state);
    };
    require(event(false, 1).action == Action::Press &&
                event(false, 2).action == Action::None &&
                event(false, 3).consume &&
                event(true, 300).action == Action::ShortRelease,
            "chord, repeat or 299ms tap");
    require(!keys.processKeyEvent({0xa1, 54, 301}, {}, state).consume,
            "modifier must not stop");
    require(keys.processKeyEvent({'X', 45, 302}, {}, state).action ==
                Action::Finish,
            "continuous stop key");
    require(keys.processKeyEvent({13, 28, 303, false, true}, {}, state).consume,
            "synchronous Enter");
    state = HookMode::Idle;
    require(
        keys.processKeyEvent({13, 28, 304, true, true}, {}, state).consume &&
            keys.processKeyEvent({'X', 45, 305, true}, {}, state).consume,
        "paired release");
  }
  keys = {};
  require(
      keys.processKeyEvent({0xa3, 29, 1}, {0xa3}, state).action ==
              Action::Press &&
          keys.processKeyEvent({0xa3, 29, 301, true}, {0xa3}, state).action ==
              Action::Finish,
      "single modifier, 300ms hold");
  require(keys.processKeyEvent({13, 28, 302}, {}, state).consume,
          "finishing Enter");
  keys.foregroundChanged();
  require(!keys.processKeyEvent({13, 28, 303, true}, {}, state).consume,
          "clear on foreground change");
}

struct Host final : IWinPlatform {
  Target target{1, {11, 22}, 1, false, false, {}};
  bool switchOnRecheck = false;
  std::function<void(bool)> onFocus;
  std::string failure, draft, result, reason;
  int injections = 0, deliveries = 0;
  uint64_t generation = 0;
  Clock::time_point deadline = Clock::time_point::max();
  std::deque<CoreEvent> events;
  std::mutex lock;
  std::condition_variable cv;
  Target focus(bool wantAnchor = false) override {
    if (onFocus)
      onFocus(wantAnchor);
    auto frozen = target;
    if (switchOnRecheck)
      ++target.epoch;
    return frozen;
  }
  std::string injectText(const Target &frozen,
                         const std::string &text) override {
    require(hookMode.load() == HookMode::Finishing && target == frozen,
            "must keep hook armed until delivery completes");
    ++injections;
    result = text;
    return {};
  }
  void delivered(const std::string &original, const std::string &text,
                 const std::string &why, uint64_t) override {
    require(original == raw && text == result, "comparison original");
    reason = why;
    ++deliveries;
  }
  void error(const std::string &message) override { failure = message; }
  void preview(const std::string &text) override { draft = text; }
  void postCore(CoreEvent event) override {
    std::lock_guard guard(lock);
    events.push_back(std::move(event));
    cv.notify_one();
  }
  void scheduleTimeout(uint64_t gen, uint64_t ms) override {
    require(ms == 3200, "timeout must count original Unicode scalar values");
    generation = gen;
    deadline = Clock::now() + std::chrono::milliseconds(ms);
  }
  void pump(SessionController &controller) {
    std::unique_lock guard(lock);
    CoreEvent event{};
    if (cv.wait_until(guard, std::min(deadline, Clock::now() + 6s),
                      [&] { return !events.empty(); })) {
      event = std::move(events.front());
      events.pop_front();
    } else {
      require(Clock::now() >= deadline, "loopback event timeout");
      event = {generation, VT_EVENT_FALLBACK, "timeout"};
    }
    guard
        .unlock(); // free() waits for Rust callbacks, which may also need lock.
    controller.handle(std::move(event));
  }
};

void sessions() {
  Host host;
  SessionController controller(host);
  KeyState keys;
  auto key = [&](unsigned vk, bool up, uint32_t time, Hotkey hot = {}) {
    auto d = keys.processKeyEvent({vk, 0, time, up}, hot, host.hookMode);
    if (d.action != Action::None)
      controller.action(d.action, host.target.epoch, host.target.hwnd);
    return d.consume;
  };
  auto tap = [&](unsigned vk) {
    require(key(vk, false, 1) && key(vk, true, 2), "tap not consumed");
  };
  configure("raw");
  require(controller.reload("", false), "on-demand config");
  host.target.password = true;
  tap(0x77);
  require(host.failure.find("密码") != std::string::npos,
          "password before capture");
  host.target.password = false;
  host.target.elevated = true;
  tap(0x77);
  require(host.failure.find("UIPI") != std::string::npos,
          "UIPI before capture");
  host.target.elevated = false;
  host.switchOnRecheck = true;
  tap(0x77);
  require(host.failure.find("开麦前") != std::string::npos &&
              controller.mode() == HookMode::Idle,
          "focus changed before capture");
  host.switchOnRecheck = false;
  for (const std::string name : {"raw", "edited", "skip", "cancel", "timeout",
                                 "lost", "password", "uipi", "changed"}) {
    host.target = {1, {11, 22}, host.target.epoch, false, false, {}};
    host.failure.clear();
    host.draft.clear();
    host.reason.clear();
    host.result.clear();
    host.deadline = Clock::time_point::max();
    const auto before = host.injections;
    configure(name);
    require(controller.reload("", name == "edited"), "reload capture mode");
    const bool chord = name == "edited";
    const Hotkey hot = chord ? Hotkey{32, 3} : Hotkey{};
    if (chord) {
      require(!key(0xa2, false, 0, hot) && !key(0xa4, false, 0, hot),
              "Ctrl+Alt");
    }
    require(key(hot.key, false, 1, hot) && key(hot.key, false, 2, hot) &&
                controller.mode() == HookMode::Holding,
            name + ": press " + host.failure);
    controller.handle({host.generation, VT_EVENT_FINAL, "stale"});
    require(controller.mode() == HookMode::Holding, "old generation committed");
    host.pump(controller);
    require(host.draft == "draft", name + ": ASR partial " + host.failure);
    require(key(hot.key, true, chord ? 301 : 300, hot), "release");
    if (chord) {
      key(0xa2, true, 302, hot);
      key(0xa4, true, 302, hot);
    } else {
      require(controller.mode() == HookMode::Continuous,
              "tap should keep recording");
      tap(name == "raw" ? 'X' : 0x77);
    }
    require(controller.mode() == HookMode::Finishing, "finish");
    tap(13);
    while (controller.mode() == HookMode::Finishing)
      host.pump(controller);
    if (name != "raw") {
      require(controller.mode() == HookMode::Polishing &&
                  host.draft == fallback,
              name + ": missing polishing " + host.failure);
      if (name == "edited")
        host.target.anchor = {120, 240, 122, 260, true};
      tap(13);
      if (name == "skip" || name == "cancel") {
        while (!fs::exists(name + ".received") && Clock::now() < host.deadline)
          std::this_thread::sleep_for(5ms);
        require(fs::exists(name + ".received"), "missing HTTP request");
        tap(name == "skip" ? 0x77 : 27);
      } else if (name == "lost") {
        host.target.epoch += 2; // same HWND and RuntimeId after switching back
      } else if (name == "password") {
        host.target.password = true;
      } else if (name == "uipi") {
        host.target.elevated = true;
      } else if (name == "changed") {
        ++host.target.runtimeId.back();
      }
    }
    while (controller.mode() != HookMode::Idle)
      host.pump(controller);
    controller.handle({host.generation, VT_EVENT_FINAL, "late"});
    controller.handle({host.generation, VT_EVENT_FALLBACK, "timeout"});
    const bool commit = name == "raw" || name == "edited" || name == "skip" ||
                        name == "timeout";
    require(host.injections == before + (commit ? 1 : 0) &&
                host.deliveries == host.injections,
            name + ": wrong commit count " + host.failure);
    if (commit) {
      auto expected = name == "edited"
                          ? "edited"
                          : "corrected:" + (name == "skip" ? "skipped" : name);
      require(host.result == (name == "edited" ? "请打开蓝图。" : fallback) &&
                  host.reason == expected,
              name + ": wrong text/reason " + host.reason);
    } else if (name != "cancel") {
      std::string reason =
          name == "uipi" ? "UIPI" : (name == "password" ? "密码" : "焦点");
      require(host.failure.find(reason) != std::string::npos,
              name + ": missing refusal reason");
    }
    std::cout << "PASS: " << name << '\n';
  }
  // Verify hook stays armed (Enter swallowed, Esc cancels) during commit()'s final focus check.
  {
    host.target = {1, {11, 22}, host.target.epoch, false, false, {}};
    host.failure.clear();
    host.draft.clear();
    const int before = host.injections;
    int focusCalls = 0;
    bool enterConsumed = false, escCanceled = false;
    host.onFocus = [&](bool wantAnchor) {
      if (++focusCalls == 2) {
        require(wantAnchor, "start() should request anchor");
      } else if (focusCalls == 3) {
        require(!wantAnchor, "commit() must not trigger UIA anchor RPC");
        require(host.hookMode.load() == HookMode::Finishing,
                "commit focus check disarmed hook too early");
        enterConsumed = keys.processKeyEvent({13, 0, 10, false}, {}, host.hookMode).consume;
        keys.processKeyEvent({13, 0, 11, true}, {}, host.hookMode);
        auto esc = keys.processKeyEvent({27, 0, 12, false}, {}, host.hookMode);
        keys.processKeyEvent({27, 0, 13, true}, {}, host.hookMode);
        escCanceled = esc.consume && esc.action == Action::Cancel;
        if (escCanceled)
          ++host.target.epoch;
      }
    };
    configure("commit_arm");
    require(controller.reload("", false), "commit-arm reload");
    require(key(0x77, false, 1), "commit-arm press");
    host.pump(controller);
    require(host.draft == "draft", "commit-arm draft");
    require(key(0x77, true, 305), "commit-arm hold release");
    while (controller.mode() != HookMode::Idle)
      host.pump(controller);
    host.onFocus = nullptr;
    require(enterConsumed && escCanceled && host.injections == before &&
                controller.mode() == HookMode::Idle,
            "commit-arm regression failed");
    std::cout << "PASS: commit-arm Enter/Esc guard\n";
  }
}

#ifdef _WIN32
namespace mock {
std::map<UINT, HANDLE> data;
DWORD sequence = 1;
UINT denied = 0;
bool dirty = false;
bool hijackOnClose = false;
HWND currentOwner = nullptr;
HWND openedBy = nullptr;
BOOL WINAPI open(HWND owner) {
  openedBy = owner;
  return TRUE;
}
BOOL WINAPI close() {
  if (dirty) {
    ++sequence;
    dirty = false;
  }
  if (hijackOnClose) {
    hijackOnClose = false;
    currentOwner = reinterpret_cast<HWND>(static_cast<uintptr_t>(2));
    ++sequence;
    for (const auto &entry : data)
      if (entry.second)
        GlobalFree(static_cast<HGLOBAL>(entry.second));
    data.clear();
    data[CF_OEMTEXT] = GlobalAlloc(GHND, 8);
  }
  return TRUE;
}
UINT WINAPI next(UINT previous) {
  auto iter = data.upper_bound(previous);
  SetLastError(ERROR_SUCCESS);
  return iter == data.end() ? 0 : iter->first;
}
HANDLE WINAPI get(UINT id) { return data.at(id); }
BOOL WINAPI empty() {
  ++sequence;
  dirty = true;
  currentOwner = openedBy;
  for (const auto &entry : data)
    if (entry.second)
      GlobalFree(static_cast<HGLOBAL>(entry.second));
  data.clear();
  return TRUE;
}
HANDLE WINAPI set(UINT id, HANDLE handle) {
  if (id == denied)
    return nullptr;
  ++sequence;
  dirty = true;
  data[id] = handle;
  return handle;
}
DWORD WINAPI number() { return sequence; }
HWND WINAPI owner() { return currentOwner; }
} // namespace mock

void clipboard() {
  const ClipboardApi api{mock::open,  mock::close, mock::next,   mock::get,
                         mock::empty, mock::set,   mock::number, mock::owner};
  const auto owner = reinterpret_cast<HWND>(static_cast<uintptr_t>(1));
  const auto text =
      WinTextInjector::unicode("测试VoiceType🚀128（括号）\r\n\t");
  require(text == L"测试VoiceType🚀128（括号）",
          "surrogate or control filtering");
  int sends = 0;
  const UINT exclude =
      RegisterClipboardFormatW(L"ExcludeClipboardContentFromMonitorProcessing");
  const UINT history =
      RegisterClipboardFormatW(L"CanIncludeInClipboardHistory");
  auto send = [&](DWORD sequence) -> std::string {
    require(sequence == mock::sequence, "unexpected clipboard sequence");
    ++sends;
    require(mock::data.contains(exclude) && mock::data.contains(history) &&
                mock::data.contains(CF_UNICODETEXT),
            "missing privacy formats");
    return {};
  };
  mock::data[CF_UNICODETEXT] = nullptr;
  require(!WinTextInjector::paste(owner, text, send, api).empty() &&
              mock::sequence == 1 && !sends,
          "delayed rendering must not empty clipboard");
  mock::open(owner);
  mock::empty();
  mock::set(CF_TEXT, GlobalAlloc(GHND, 8));
  mock::set(CF_LOCALE, GlobalAlloc(GHND, 4));
  mock::denied = history;
  require(!WinTextInjector::paste(owner, text, send, api).empty() && !sends &&
              mock::data.size() == 2,
          "failed privacy marker must restore without paste");
  mock::denied = 0;
  require(WinTextInjector::paste(owner, text, send, api).empty() &&
              sends == 1 && mock::data.size() == 2 &&
              mock::data.contains(CF_TEXT) && mock::data.contains(CF_LOCALE),
          "all formats restored");
  auto concurrent = [&](DWORD sequence) {
    auto result = send(sequence);
    mock::open(reinterpret_cast<HWND>(static_cast<uintptr_t>(2)));
    mock::empty();
    mock::set(CF_OEMTEXT, GlobalAlloc(GHND, 8));
    return result;
  };
  require(WinTextInjector::paste(owner, text, concurrent, api).empty() &&
              mock::data.contains(CF_OEMTEXT),
          "concurrent clipboard overwritten");
  mock::open(owner);
  mock::empty();
  mock::set(CF_TEXT, GlobalAlloc(GHND, 8));
  mock::hijackOnClose = true;
  const int beforeHijack = sends;
  require(!WinTextInjector::paste(owner, text, send, api).empty() &&
              sends == beforeHijack && mock::data.contains(CF_OEMTEXT),
          "post-close concurrent takeover must abort without pasting or overwriting");
  mock::empty();
}
#endif
} // namespace

int main(int argc, char **argv) try {
  require(argc == 2 && VT_OFFLINE_FIXTURE == 1, "not an offline fixture");
  const auto root = fs::current_path();
  require(root.filename().string().starts_with("vt-offline-"),
          "requires isolated working directory");
#ifdef _WIN32
  require(GetProcAddress(GetModuleHandleW(nullptr), "VT_OFFLINE_FIXTURE") !=
              nullptr,
          "no PE marker");
  wchar_t appData[32768]{};
  require(GetEnvironmentVariableW(L"LOCALAPPDATA", appData, 32768) &&
              fs::equivalent(root, appData),
          "LOCALAPPDATA is not isolated");
  std::string error, bytes;
  if (std::string(argv[1]) == "--unsafe") {
    require(!vt::verifyPrivateFile(file, error) &&
                !vt::readPrivateFile(file, bytes, error) &&
                !vt::writePrivateFileAtomic(file, "{}", error) &&
                !vt_has_asr_config(nullptr, nullptr),
            "public DACL accepted");
    std::cout << "PASS: private DACL negative control\n";
    return 0;
  }
  const auto link = root / "junction";
  require(vt::hasReparsePoint(link) && vt::hasReparsePoint(link / "test") &&
              !vt::writePrivateFileAtomic(link, "{}", error) &&
              !vt::writePrivateFileAtomic(link / "test", "{}", error) &&
              !fs::exists(root / "destination" / "test"),
          "junction accepted");
  clipboard();
#else
  require(std::getenv("XDG_CONFIG_HOME") &&
              fs::equivalent(root, std::getenv("XDG_CONFIG_HOME")),
          "XDG_CONFIG_HOME is not isolated");
#endif
  require(std::string(argv[1]) == "--loopback" &&
              !fs::exists(file.parent_path()),
          "unsafe fixture root");
  testKeys();
  sessions();
  return 0;
} catch (const std::exception &error) {
  std::cerr << "FAIL: " << error.what() << '\n';
  return 1;
}
