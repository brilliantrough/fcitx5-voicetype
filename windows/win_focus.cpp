#include "win_focus.h"
#include <algorithm>
#include <cmath>
#include <future>
#include <ole2.h>
#include <optional>
#include <thread>
#include <uiautomation.h>
#include <wrl/client.h>

namespace vt {
bool WinFocusMonitor::install(WINEVENTPROC handler) {
  foreground_ =
      SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                      handler, 0, 0, WINEVENT_OUTOFCONTEXT);
  object_ = SetWinEventHook(EVENT_OBJECT_FOCUS, EVENT_OBJECT_FOCUS, nullptr,
                            handler, 0, 0, WINEVENT_OUTOFCONTEXT);
  return foreground_ && object_;
}

void WinFocusMonitor::uninstall() {
  if (foreground_)
    UnhookWinEvent(foreground_);
  if (object_)
    UnhookWinEvent(object_);
  foreground_ = object_ = nullptr;
}

namespace {
std::optional<DWORD> integrity(HANDLE process) {
  HANDLE token = nullptr;
  if (!OpenProcessToken(process, TOKEN_QUERY, &token))
    return {};
  alignas(TOKEN_MANDATORY_LABEL)
      BYTE buffer[sizeof(TOKEN_MANDATORY_LABEL) + SECURITY_MAX_SID_SIZE];
  DWORD size = 0;
  const BOOL ok = GetTokenInformation(token, TokenIntegrityLevel, buffer,
                                      sizeof(buffer), &size);
  CloseHandle(token);
  if (!ok)
    return {};
  auto sid = reinterpret_cast<TOKEN_MANDATORY_LABEL *>(buffer)->Label.Sid;
  return *GetSidSubAuthority(sid, *GetSidSubAuthorityCount(sid) - 1u);
}

std::string inspect(Target &target, bool wantAnchor) {
  auto window = reinterpret_cast<HWND>(target.hwnd);
  DWORD pid = 0;
  const DWORD tid = GetWindowThreadProcessId(window, &pid);
  HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
  auto theirs = process ? integrity(process) : std::nullopt;
  if (process)
    CloseHandle(process);
  auto ours = integrity(GetCurrentProcess());
  if (!theirs || !ours || *theirs > *ours) {
    target.elevated = true;
    return !theirs || !ours ? "UIPI：无法读取进程完整性级别"
                            : "UIPI：拒绝高权限窗口";
  }
  GUITHREADINFO info{};
  info.cbSize = sizeof(info);
  if (!tid || !GetGUIThreadInfo(tid, &info) || !info.hwndFocus ||
      GetAncestor(info.hwndFocus, GA_ROOT) != window)
    return "无法确认 Win32 输入焦点";
  wchar_t name[128]{};
  if (!GetClassNameW(info.hwndFocus, name, 128))
    return "无法识别输入控件";
  // ES_PASSWORD overlaps unrelated window styles. Only edit controls use it.
  const bool edit =
      _wcsicmp(name, L"Edit") == 0 || _wcsnicmp(name, L"RichEdit", 8) == 0;
  if (edit) {
    DWORD_PTR mask = 0;
    if (!SendMessageTimeoutW(info.hwndFocus, EM_GETPASSWORDCHAR, 0, 0,
                             SMTO_ABORTIFHUNG | SMTO_BLOCK, 50, &mask))
      return "检查密码掩码超时";
    if ((GetWindowLongPtrW(info.hwndFocus, GWL_STYLE) & ES_PASSWORD) || mask) {
      target.password = true;
      return "Win32 密码框禁止听写";
    }
  }
  Microsoft::WRL::ComPtr<IUIAutomation> automation;
  Microsoft::WRL::ComPtr<IUIAutomationElement> element;
  if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(automation.GetAddressOf()))) ||
      FAILED(automation->GetFocusedElement(element.GetAddressOf())) || !element)
    return "UIA 无法获取当前焦点";
  VARIANT value{};
  const HRESULT hr = element->GetCurrentPropertyValueEx(
      UIA_IsPasswordPropertyId, TRUE, &value);
  const bool known = SUCCEEDED(hr) && value.vt == VT_BOOL;
  target.password = known && value.boolVal != VARIANT_FALSE;
  VariantClear(&value);
  if (target.password)
    return "UIA 密码框禁止听写";
  if (FAILED(hr) || (!known && !edit))
    return FAILED(hr) ? "UIA 密码属性读取失败" : "UIA 密码属性 NotSupported";
  SAFEARRAY *ids = nullptr;
  if (FAILED(element->GetRuntimeId(&ids)) || !ids)
    return "UIA 缺少 RuntimeId";
  int *data = nullptr;
  if (SafeArrayGetDim(ids) == 1 && SafeArrayGetElemsize(ids) == sizeof(int) &&
      SUCCEEDED(SafeArrayAccessData(ids, reinterpret_cast<void **>(&data)))) {
    if (data)
      target.runtimeId.assign(data, data + ids->rgsabound[0].cElements);
    SafeArrayUnaccessData(ids);
  }
  SafeArrayDestroy(ids);
  if (target.runtimeId.empty())
    return "UIA RuntimeId 无效";
  if (!wantAnchor)
    return "";

  auto extractRangeRect = [](IUIAutomationTextRange *range, AnchorRect &out) {
    SAFEARRAY *rects = nullptr;
    if (FAILED(range->GetBoundingRectangles(&rects)) || !rects)
      return false;
    bool ok = false;
    double *coords = nullptr;
    if (SafeArrayGetDim(rects) == 1 &&
        SafeArrayGetElemsize(rects) == sizeof(double) &&
        rects->rgsabound[0].cElements >= 4 &&
        SUCCEEDED(SafeArrayAccessData(rects, reinterpret_cast<void **>(&coords)))) {
      if (coords) {
        const ULONG count = rects->rgsabound[0].cElements;
        const ULONG base = count - (count % 4) - 4;
        const double l = coords[base];
        const double t = coords[base + 1];
        const double w = coords[base + 2];
        const double h = coords[base + 3];
        if (std::isfinite(l) && std::isfinite(t) && std::isfinite(w) &&
            std::isfinite(h) && w >= 0.0 && h >= 4.0 && h <= 240.0) {
          out = {static_cast<int>(std::lround(l)),
                 static_cast<int>(std::lround(t)),
                 static_cast<int>(std::lround(l + std::max(w, 2.0))),
                 static_cast<int>(std::lround(t + h)), true};
          ok = true;
        }
      }
      SafeArrayUnaccessData(rects);
    }
    SafeArrayDestroy(rects);
    return ok;
  };

  RECT winRect{};
  const bool hasWinRect = GetWindowRect(window, &winRect) != FALSE;
  auto insideWindow = [&](int l, int t, int r, int b) {
    if (!hasWinRect)
      return true;
    constexpr int pad = 24;
    return r >= winRect.left - pad && l <= winRect.right + pad &&
           b >= winRect.top - pad && t <= winRect.bottom + pad;
  };

  // Tier 1a: UIA TextPattern2::GetCaretRange (Word, Chromium, UWP, Notepad).
  Microsoft::WRL::ComPtr<IUIAutomationTextPattern2> text2;
  if (SUCCEEDED(element->GetCurrentPatternAs(UIA_TextPattern2Id,
                                             IID_PPV_ARGS(&text2))) &&
      text2) {
    BOOL active = FALSE;
    Microsoft::WRL::ComPtr<IUIAutomationTextRange> range;
    if (SUCCEEDED(text2->GetCaretRange(&active, &range)) && range) {
      AnchorRect candidate;
      if (extractRangeRect(range.Get(), candidate) &&
          insideWindow(candidate.left, candidate.top, candidate.right,
                       candidate.bottom))
        target.anchor = candidate;
    }
  }
  // Tier 1b: UIA TextPattern::GetSelection.
  if (!target.anchor.valid) {
    Microsoft::WRL::ComPtr<IUIAutomationTextPattern> text1;
    if (SUCCEEDED(element->GetCurrentPatternAs(UIA_TextPatternId,
                                               IID_PPV_ARGS(&text1))) &&
        text1) {
      Microsoft::WRL::ComPtr<IUIAutomationTextRangeArray> ranges;
      int length = 0;
      if (SUCCEEDED(text1->GetSelection(&ranges)) && ranges &&
          SUCCEEDED(ranges->get_Length(&length)) && length > 0) {
        Microsoft::WRL::ComPtr<IUIAutomationTextRange> range;
        if (SUCCEEDED(ranges->GetElement(0, &range)) && range) {
          AnchorRect candidate;
          if (extractRangeRect(range.Get(), candidate) &&
              insideWindow(candidate.left, candidate.top, candidate.right,
                           candidate.bottom))
            target.anchor = candidate;
        }
      }
    }
  }
  // Tier 2: Win32 GUITHREADINFO caret (classic Edit / RichEdit).
  if (!target.anchor.valid && info.hwndCaret) {
    const LONG h = info.rcCaret.bottom - info.rcCaret.top;
    if (info.rcCaret.right >= info.rcCaret.left && h >= 4 && h <= 240) {
      POINT p1{info.rcCaret.left, info.rcCaret.top};
      POINT p2{std::max(info.rcCaret.right, info.rcCaret.left + 2L),
               info.rcCaret.bottom};
      if (ClientToScreen(info.hwndCaret, &p1) &&
          ClientToScreen(info.hwndCaret, &p2) &&
          insideWindow(p1.x, p1.y, p2.x, p2.y)) {
        target.anchor = {p1.x, p1.y, p2.x, p2.y, true};
      }
    }
  }
  // Tier 3: UIA focused control bounding box (e.g. QQ / WeChat chat input box).
  if (!target.anchor.valid) {
    RECT br{};
    if (SUCCEEDED(element->get_CurrentBoundingRectangle(&br)) &&
        br.right - br.left >= 20 && br.bottom - br.top >= 12 &&
        insideWindow(br.left, br.top, br.right, br.bottom)) {
      target.anchor = {br.left, br.top, br.right, br.bottom, true};
    }
  }
  return "";
}
} // namespace

bool WinFocusMonitor::current(const Target &target) const {
  return target.epoch == epoch() &&
         reinterpret_cast<uintptr_t>(GetForegroundWindow()) == target.hwnd;
}

Target WinFocusMonitor::focus(bool wantAnchor) const {
  Target target;
  target.epoch = epoch();
  target.hwnd = reinterpret_cast<uintptr_t>(GetForegroundWindow());
  // A hung provider may never return. Allow at most one outstanding MTA call;
  // no references to the host or detached future joins on the timeout path.
  static std::atomic_flag busy = ATOMIC_FLAG_INIT;
  if (busy.test_and_set()) {
    target.error = "UIA 上次检查仍未返回";
    return target;
  }
  std::promise<Target> result;
  auto done = result.get_future();
  std::thread([target, wantAnchor, result = std::move(result)]() mutable {
    if (SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
      target.error = inspect(target, wantAnchor);
      CoUninitialize();
    } else {
      target.error = "UIA MTA 初始化失败";
    }
    busy.clear();
    result.set_value(std::move(target));
  }).detach();
  if (done.wait_for(std::chrono::milliseconds(150)) !=
      std::future_status::ready)
    target.error = "UIA 焦点检查超时 (150 ms)";
  else
    target = done.get();
  if (!current(target))
    target.error = "检查时焦点已变化";
  return target;
}
} // namespace vt
