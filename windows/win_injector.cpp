#include "win_injector.h"
#include <algorithm>
#include <climits>
#include <cstring>
#include <memory>

namespace vt {
namespace {
bool modifiersDown() {
  for (int key : {VK_SHIFT, VK_CONTROL, VK_MENU, VK_LWIN, VK_RWIN})
    if (GetAsyncKeyState(key) & 0x8000)
      return true;
  return false;
}

INPUT key(WORD vk, WORD scan, DWORD flags) {
  INPUT input{};
  input.type = INPUT_KEYBOARD;
  input.ki.wVk = vk;
  input.ki.wScan = scan;
  input.ki.dwFlags = flags;
  return input;
}

struct FreeGlobal {
  void operator()(void *data) const { GlobalFree(static_cast<HGLOBAL>(data)); }
};
struct Format {
  UINT id;
  std::unique_ptr<void, FreeGlobal> data;
};
using Formats = std::vector<Format>;

bool append(Formats &formats, UINT id, const void *data, SIZE_T size) {
  if (!id || !data || !size)
    return false;
  Format item{
      id, std::unique_ptr<void, FreeGlobal>(GlobalAlloc(GMEM_MOVEABLE, size))};
  auto handle = static_cast<HGLOBAL>(item.data.get());
  void *destination = handle ? GlobalLock(handle) : nullptr;
  if (!destination)
    return false;
  std::memcpy(destination, data, size);
  GlobalUnlock(handle);
  formats.push_back(std::move(item));
  return true;
}

bool backup(const ClipboardApi &api, Formats &saved) {
  UINT id = 0;
  for (;;) {
    SetLastError(ERROR_SUCCESS);
    id = api.next(id);
    if (!id)
      return GetLastError() == ERROR_SUCCESS;
    // Reject GDI objects, metafiles, private handles and owner-rendered data.
    if (id < 0xc000 && id != CF_TEXT && id != CF_OEMTEXT &&
        id != CF_UNICODETEXT && id != CF_LOCALE && id != CF_DIB &&
        id != CF_DIBV5 && id != CF_HDROP)
      return false;
    auto handle = static_cast<HGLOBAL>(api.get(id));
    if (!handle)
      return false;
    const void *data = GlobalLock(handle);
    if (!data)
      return false;
    const bool ok = append(saved, id, data, GlobalSize(handle));
    GlobalUnlock(handle);
    if (!ok)
      return false;
  }
}

bool publish(const ClipboardApi &api, Formats &formats, bool restoring) {
  bool success = true;
  for (auto &item : formats) {
    if (api.set(item.id, item.data.get()))
      item.data.release(); // ownership transferred to Windows
    else if (restoring)
      success = false; // try to recover every remaining format
    else
      return false;
  }
  return success;
}
} // namespace

std::wstring WinTextInjector::unicode(std::string_view text) {
  if (text.empty() || text.size() > INT_MAX)
    return {};
  const int length = static_cast<int>(text.size());
  const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                        text.data(), length, nullptr, 0);
  std::wstring output(static_cast<size_t>(count), L'\0');
  if (!count || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                     length, output.data(), count))
    return {};
  std::erase_if(output, [](wchar_t c) {
    return c < 32 || (c >= 0x7f && c <= 0x9f) || c == 0x2028 || c == 0x2029;
  });
  return output;
}

std::string
    WinTextInjector::paste(HWND owner, const std::wstring &text,
                           const std::function<std::string(DWORD)> &send,
                           const ClipboardApi &api) {
  Formats saved, replacement;
  const DWORD zero = 0;
  // Both privacy markers must be accepted before any plaintext is exposed.
  if (!append(replacement,
              RegisterClipboardFormatW(
                  L"ExcludeClipboardContentFromMonitorProcessing"),
              &zero, sizeof(zero)) ||
      !append(replacement,
              RegisterClipboardFormatW(L"CanIncludeInClipboardHistory"), &zero,
              sizeof(zero)) ||
      !append(replacement, CF_UNICODETEXT, text.c_str(),
              (text.size() + 1) * sizeof(wchar_t)))
    return "无法准备安全粘贴";
  if (!owner || !api.open(owner))
    return "无法打开剪贴板";
  if (!backup(api, saved) || !api.sequence() || !api.empty()) {
    api.close();
    return "剪贴板含延迟渲染或不可复制格式，未覆盖";
  }
  auto restore = [&] {
    const bool ok = api.empty() && publish(api, saved, true);
    return api.close() && ok;
  };
  if (!publish(api, replacement, false))
    return restore() ? "安全粘贴写入失败" : "剪贴板恢复失败";
  if (!api.close())
    return "无法关闭剪贴板";
  // Verify ownership after CloseClipboard() before adopting the post-close
  // sequence number so a concurrent copy is never pasted or overwritten.
  if (api.owner() != owner)
    return "剪贴板已变化，取消粘贴";
  const DWORD sequence = api.sequence();
  if (!sequence)
    return "剪贴板序号不可用";
  auto error = send(sequence);
  // SendInput only acknowledges queuing. Never retry an unconfirmed paste.
  Sleep(150);
  for (int attempt = 0; !api.open(owner); ++attempt) {
    if (attempt >= 20)
      return "剪贴板被占用，无法恢复";
    Sleep(10);
  }
  if (api.owner() != owner || api.sequence() != sequence) {
    api.close(); // retain concurrent user copy
    return error;
  }
  return restore() ? error : "剪贴板恢复失败";
}

std::string WinTextInjector::inject(HWND owner, const WinFocusMonitor &focus,
                                    const Target &target, std::string_view text,
                                    bool clipboard) {
  const auto wide = unicode(text);
  if (wide.empty())
    return "无有效输入文本";
  std::vector<INPUT> keys;
  if (clipboard) {
    wchar_t name[128]{};
    GetClassNameW(reinterpret_cast<HWND>(target.hwnd), name, 128);
    const bool terminal = _wcsicmp(name, L"CASCADIA_HOSTING_WINDOW_CLASS") == 0;
    keys.push_back(key(VK_CONTROL, 0, 0));
    if (terminal)
      keys.push_back(key(VK_SHIFT, 0, 0));
    keys.push_back(key('V', 0, 0));
    keys.push_back(key('V', 0, KEYEVENTF_KEYUP));
    if (terminal)
      keys.push_back(key(VK_SHIFT, 0, KEYEVENTF_KEYUP));
    keys.push_back(key(VK_CONTROL, 0, KEYEVENTF_KEYUP));
  } else {
    keys.reserve(wide.size() * 2);
    for (wchar_t unit : wide) {
      keys.push_back(key(0, unit, KEYEVENTF_UNICODE));
      keys.push_back(key(0, unit, KEYEVENTF_UNICODE | KEYEVENTF_KEYUP));
    }
  }
  for (int attempt = 0; modifiersDown(); ++attempt) {
    if (attempt >= 30)
      return "修饰键仍按住，已取消输入";
    Sleep(10);
  }
  auto send = [&](DWORD sequence) -> std::string {
    const auto current = focus.focus();
    if (!current.error.empty())
      return current.error;
    if (target != current || target.elevated || target.password ||
        !focus.current(target))
      return "目标输入框已变化或不安全";
    if (modifiersDown())
      return "修饰键仍按住，已取消输入";
    if (clipboard &&
        (GetClipboardOwner() != owner || GetClipboardSequenceNumber() != sequence))
      return "剪贴板已变化，取消粘贴";
    const auto count = static_cast<UINT>(keys.size());
    if (SendInput(count, keys.data(), sizeof(INPUT)) != count)
      return "SendInput 未完整发送，不重试";
    return {};
  };
  return clipboard ? paste(owner, wide, send, {}) : send(0);
}
} // namespace vt
