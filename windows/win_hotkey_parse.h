#pragma once
#include <optional>
#include <string_view>

namespace vt {
// Modifier bits are MOD_ALT/CONTROL/SHIFT/WIN; key is a Win32 virtual key.
struct Hotkey {
  unsigned key = 0x77; // F8
  unsigned modifiers = 0;
};
std::optional<Hotkey> parseHotkey(std::string_view text);
} // namespace vt
