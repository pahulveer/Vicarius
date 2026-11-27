#include "win_utils.h"

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cwchar>

namespace win_utils {

namespace {
constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"Vicarius";
}  // namespace

std::wstring GetExecutablePath() {
    wchar_t buffer[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (len == 0 || len >= MAX_PATH) {
        return {};
    }
    return std::wstring(buffer, len);
}

bool IsRunAtStartupEnabled() {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_QUERY_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }

    DWORD type = 0;
    DWORD dataSize = 0;
    const LONG status = RegQueryValueExW(key, kRunValueName, nullptr, &type, nullptr, &dataSize);
    RegCloseKey(key);

    return status == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && dataSize > sizeof(wchar_t);
}

bool SetRunAtStartup(bool enabled) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKeyPath, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) {
        return false;
    }

    LONG status = ERROR_SUCCESS;
    if (enabled) {
        const std::wstring exePath = GetExecutablePath();
        if (exePath.empty()) {
            RegCloseKey(key);
            return false;
        }
        const std::wstring value = L"\"" + exePath + L"\" --minimized";
        const DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
        status = RegSetValueExW(
            key,
            kRunValueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(value.c_str()),
            bytes
        );
    } else {
        status = RegDeleteValueW(key, kRunValueName);
        if (status == ERROR_FILE_NOT_FOUND) {
            status = ERROR_SUCCESS;
        }
    }

    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

bool IsRunningAsAdministrator() {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
        return false;
    }

    TOKEN_ELEVATION elevation{};
    DWORD size = 0;
    const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
    CloseHandle(token);

    return ok == TRUE && elevation.TokenIsElevated != 0;
}

bool HasCommandLineFlag(const wchar_t* flag) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr) {
        return false;
    }

    bool found = false;
    for (int i = 1; i < argc; ++i) {
        if (std::wcscmp(argv[i], flag) == 0) {
            found = true;
            break;
        }
    }
    LocalFree(argv);
    return found;
}

std::string FormatKeyCombo(std::uint16_t vk, std::uint8_t modifiers) {
    if (vk == 0) {
        return "Unassigned";
    }

    std::string result;
    if ((modifiers & (1 << 0)) != 0) result += "Ctrl+";
    if ((modifiers & (1 << 1)) != 0) result += "Shift+";
    if ((modifiers & (1 << 2)) != 0) result += "Alt+";
    if ((modifiers & (1 << 3)) != 0) result += "Win+";

    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) {
        result.push_back(static_cast<char>(vk));
        return result;
    }

    if (vk >= VK_F1 && vk <= VK_F24) {
        char buf[8];
        std::snprintf(buf, sizeof(buf), "F%u", static_cast<unsigned>(vk - VK_F1 + 1));
        result += buf;
        return result;
    }

    switch (vk) {
        case VK_RETURN:   result += "Enter"; break;
        case VK_ESCAPE:   result += "Escape"; break;
        case VK_BACK:     result += "Backspace"; break;
        case VK_TAB:      result += "Tab"; break;
        case VK_SPACE:    result += "Space"; break;
        case VK_DELETE:   result += "Delete"; break;
        case VK_INSERT:   result += "Insert"; break;
        case VK_HOME:     result += "Home"; break;
        case VK_END:      result += "End"; break;
        case VK_PRIOR:    result += "PageUp"; break;
        case VK_NEXT:     result += "PageDown"; break;
        case VK_LEFT:     result += "Left"; break;
        case VK_RIGHT:    result += "Right"; break;
        case VK_UP:       result += "Up"; break;
        case VK_DOWN:     result += "Down"; break;
        case VK_LSHIFT:   result += "Left Shift"; break;
        case VK_RSHIFT:   result += "Right Shift"; break;
        case VK_LCONTROL: result += "Left Ctrl"; break;
        case VK_RCONTROL: result += "Right Ctrl"; break;
        case VK_LMENU:    result += "Left Alt"; break;
        case VK_RMENU:    result += "Right Alt"; break;
        case VK_CAPITAL:  result += "CapsLock"; break;
        case VK_SNAPSHOT: result += "PrintScreen"; break;
        case VK_OEM_PLUS:   result += "="; break;
        case VK_OEM_MINUS:  result += "-"; break;
        case VK_OEM_COMMA:  result += ","; break;
        case VK_OEM_PERIOD: result += "."; break;
        case VK_OEM_1:      result += ";"; break;
        case VK_OEM_2:      result += "/"; break;
        case VK_OEM_3:      result += "`"; break;
        case VK_OEM_4:      result += "["; break;
        case VK_OEM_5:      result += "\\"; break;
        case VK_OEM_6:      result += "]"; break;
        case VK_OEM_7:      result += "'"; break;
        default: {
            const UINT scanCode = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
            wchar_t keyName[64]{};
            if (scanCode != 0 && GetKeyNameTextW(static_cast<LONG>(scanCode << 16), keyName, 64) > 0) {
                char utf8[64]{};
                WideCharToMultiByte(CP_UTF8, 0, keyName, -1, utf8, sizeof(utf8), nullptr, nullptr);
                result += utf8;
            } else {
                char hex[16];
                std::snprintf(hex, sizeof(hex), "VK_0x%02X", static_cast<unsigned>(vk));
                result += hex;
            }
            break;
        }
    }
    return result;
}

}  // namespace win_utils
