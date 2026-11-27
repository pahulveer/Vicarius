#pragma once

#include <cstdint>
#include <string>

namespace win_utils {

[[nodiscard]] std::wstring GetExecutablePath();
[[nodiscard]] bool IsRunAtStartupEnabled();
bool SetRunAtStartup(bool enabled);
[[nodiscard]] bool IsRunningAsAdministrator();
[[nodiscard]] bool HasCommandLineFlag(const wchar_t* flag);
[[nodiscard]] std::string FormatKeyCombo(std::uint16_t vk, std::uint8_t modifiers);

}  // namespace win_utils
