#include "win_hotkey_parse.h"
#include <charconv>
#include <map>
#include <string>
#include <windows.h>

namespace vt {
std::optional<Hotkey> parseHotkey(std::string_view text) {
  static const std::map<std::string_view, unsigned> mods{{"CTRL", MOD_CONTROL},
                                                         {"ALT", MOD_ALT},
                                                         {"SHIFT", MOD_SHIFT},
                                                         {"WIN", MOD_WIN}};
  static const std::map<std::string_view, unsigned> keys{
      {"SPACE", VK_SPACE},     {"TAB", VK_TAB},          {"ENTER", VK_RETURN},
      {"INSERT", VK_INSERT},   {"HOME", VK_HOME},        {"END", VK_END},
      {"PAUSE", VK_PAUSE},     {"CAPSLOCK", VK_CAPITAL}, {"CTRL", VK_CONTROL},
      {"CTRL_L", VK_LCONTROL}, {"CTRL_R", VK_RCONTROL},  {"ALT", VK_MENU},
      {"ALT_L", VK_LMENU},     {"ALT_R", VK_RMENU},      {"SHIFT", VK_SHIFT},
      {"SHIFT_L", VK_LSHIFT},  {"SHIFT_R", VK_RSHIFT},   {"SUPER_L", VK_LWIN},

      {"SUPER_R", VK_RWIN}};
  auto lookup = [](const auto &table, std::string_view name) {
    const auto it = table.find(name);
    return it == table.end() ? 0u : it->second;
  };
  std::string normalized(text);
  for (auto &ch : normalized)
    if (ch >= 'a' && ch <= 'z')
      ch = static_cast<char>(ch - 'a' + 'A');
  text = normalized;
  unsigned mask = 0;
  std::string_view key;
  for (;;) {
    const auto plus = text.find('+');
    key = text.substr(0, plus);
    constexpr auto ws = " \r\n\t\v\f";
    const auto begin = key.find_first_not_of(ws);
    if (begin == key.npos)
      return {};
    key = key.substr(begin, key.find_last_not_of(ws) - begin + 1);
    if (plus == text.npos)
      break;
    const auto flag = lookup(mods, key);
    if (!flag || (mask & flag))
      return {};
    mask |= flag;
    text.remove_prefix(plus + 1);
  }
  unsigned vk = lookup(keys, key);
  if (key.size() == 1 &&
      ((key >= "A" && key <= "Z") || (key >= "0" && key <= "9")))
    vk = static_cast<unsigned>(key.front());
  else if (key.starts_with('F') && key.size() > 1 && key[1] != '0') {
    unsigned n = 0;
    const auto end = key.data() + key.size();
    const auto result = std::from_chars(key.data() + 1, end, n);
    if (result.ec == std::errc{} && result.ptr == end && n > 0 && n <= 24)
      vk = VK_F1 + n - 1;
  }
  if (!vk || (mask & lookup(mods, key.substr(0, key.find('_')))) ||
      ((mask & MOD_WIN) && key.starts_with("SUPER_")))
    return {};
  return Hotkey{vk, mask};
}
} // namespace vt
