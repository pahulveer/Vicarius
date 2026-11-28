#include "manga_osk.h"
#include "resource.h"
#include "win_utils.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
constexpr std::uint64_t kRepeatInitialMs = 300;
constexpr std::uint64_t kRepeatIntervalMs = 85;
constexpr std::uint64_t kDoubleTapCapsMs = 350;

std::filesystem::path FindExistingFont(const std::vector<std::filesystem::path>& candidates) {
    for (const auto& p : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) {
            return p;
        }
    }
    return {};
}

bool IsExtendedVkOsk(WORD vk) noexcept {
    switch (vk) {
        case VK_UP:
        case VK_DOWN:
        case VK_LEFT:
        case VK_RIGHT:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_INSERT:
        case VK_DELETE:
        case VK_RCONTROL:
        case VK_RMENU:
        case VK_LWIN:
        case VK_RWIN:
        case VK_DIVIDE:
        case VK_NUMLOCK:
            return true;
        default:
            return false;
    }
}

WORD ParseNamedKey(const std::string& token) noexcept {
    std::string up;
    up.reserve(token.size());
    for (char c : token) {
        up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
    }
    if (up == "TAB") return VK_TAB;
    if (up == "ENTER" || up == "RETURN") return VK_RETURN;
    if (up == "ESC" || up == "ESCAPE") return VK_ESCAPE;
    if (up == "SPACE") return VK_SPACE;
    if (up == "BKSP" || up == "BACKSPACE") return VK_BACK;
    if (up == "DEL" || up == "DELETE") return VK_DELETE;
    if (up == "INS" || up == "INSERT") return VK_INSERT;
    if (up == "HOME") return VK_HOME;
    if (up == "END") return VK_END;
    if (up == "PGUP") return VK_PRIOR;
    if (up == "PGDN") return VK_NEXT;
    if (up == "UP") return VK_UP;
    if (up == "DOWN") return VK_DOWN;
    if (up == "LEFT") return VK_LEFT;
    if (up == "RIGHT") return VK_RIGHT;
    if (up.size() >= 2 && up[0] == 'F') {
        int fn = 0;
        for (std::size_t i = 1; i < up.size(); ++i) {
            if (!std::isdigit(static_cast<unsigned char>(up[i]))) {
                fn = 0;
                break;
            }
            fn = fn * 10 + (up[i] - '0');
        }
        if (fn >= 1 && fn <= 12) {
            return static_cast<WORD>(VK_F1 + (fn - 1));
        }
    }
    if (up.size() == 1 && ((up[0] >= 'A' && up[0] <= 'Z') || (up[0] >= '0' && up[0] <= '9'))) {
        return static_cast<WORD>(up[0]);
    }
    return 0;
}
}  // namespace

MangaOsk::MangaOsk(
    HINSTANCE instance,
    VicariusConfig& config,
    ConfigChangedCallback onConfigChanged,
    ClosedCallback onClosed
)
    : instance_(instance),
      config_(config),
      onConfigChanged_(std::move(onConfigChanged)),
      onClosed_(std::move(onClosed)) {
    BuildLayouts();
}

MangaOsk::~MangaOsk() {
    if (imguiInitialized_) {
        ImGui::SetCurrentContext(imguiCtx_);
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext(imguiCtx_);
        imguiCtx_ = nullptr;
        imguiInitialized_ = false;
    }
    CleanupDeviceD3D();
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    UnregisterClassW(kWindowClassName, instance_);
}

bool MangaOsk::Initialize() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_CLASSDC | CS_DBLCLKS;
    wc.lpfnWndProc = &MangaOsk::WindowProc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kWindowClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const DWORD style = WS_POPUP;
    const DWORD exStyle = WS_EX_TOPMOST | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED;

    hwnd_ = CreateWindowExW(
        exStyle,
        kWindowClassName,
        L"VICARIUS // OSK",
        style,
        0, 0, kBaseWidth, kBaseHeight,
        nullptr,
        nullptr,
        instance_,
        this
    );
    if (hwnd_ == nullptr) {
        return false;
    }

    const UINT dpi = GetDpiForWindow(hwnd_);
    dpiScale_ = std::max(1.0f, static_cast<float>(dpi) / 96.0f);

    const MARGINS shadowMargins = {1, 1, 1, 1};
    DwmExtendFrameIntoClientArea(hwnd_, &shadowMargins);

    if (!CreateDeviceD3D()) {
        CleanupDeviceD3D();
        return false;
    }

    IMGUI_CHECKVERSION();
    imguiCtx_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(imguiCtx_);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;

    LoadFonts();
    ApplyMangaStyle();
    lastAppliedDarkTheme_ = config_.darkMangaTheme;
    lastAppliedScale_ = config_.osk.scale;

    if (!ImGui_ImplWin32_Init(hwnd_)) {
        return false;
    }
    if (!ImGui_ImplDX11_Init(d3dDevice_, d3dContext_)) {
        ImGui_ImplWin32_Shutdown();
        return false;
    }

    UpdateWindowSizeAndPosition(true);
    ApplyOpacity();

    imguiInitialized_ = true;
    visible_ = false;
    return true;
}

void MangaOsk::LaunchWindowsTabTip() {
    const wchar_t* tabTipPath = L"C:\\Program Files\\Common Files\\microsoft shared\\ink\\TabTip.exe";
    ShellExecuteW(nullptr, L"open", tabTipPath, nullptr, nullptr, SW_SHOWNORMAL);
}

void MangaOsk::Show() {
    if (config_.osk.engine == OskEngine::WindowsTabTip) {
        LaunchWindowsTabTip();
        return;
    }
    if (hwnd_ == nullptr) {
        return;
    }

    SyncAppearance();
    UpdateWindowSizeAndPosition(true);
    ApplyOpacity();

    ShowWindow(hwnd_, SW_SHOWNOACTIVATE);
    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    visible_ = true;
    prevPad_ = OskGamepadState{};
    heldNavDir_ = -1;
}

void MangaOsk::Hide() {
    if (!visible_) {
        return;
    }
    visible_ = false;
    draggingWindow_ = false;
    if (hwnd_ != nullptr) {
        ShowWindow(hwnd_, SW_HIDE);
    }
    if (onClosed_) {
        onClosed_();
    }
}

void MangaOsk::Toggle() {
    if (config_.osk.engine == OskEngine::WindowsTabTip) {
        LaunchWindowsTabTip();
        return;
    }
    if (visible_) {
        Hide();
    } else {
        Show();
    }
}

void MangaOsk::SyncAppearance() {
    if (!imguiInitialized_) {
        return;
    }
    if (lastAppliedDarkTheme_ != config_.darkMangaTheme) {
        ApplyMangaStyle();
        lastAppliedDarkTheme_ = config_.darkMangaTheme;
    }
    if (std::abs(lastAppliedScale_ - config_.osk.scale) > 0.001f) {
        UpdateWindowSizeAndPosition(false);
        lastAppliedScale_ = config_.osk.scale;
    }
    if (std::abs(lastAppliedOpacity_ - config_.osk.opacity) > 0.001f) {
        ApplyOpacity();
    }
}

void MangaOsk::ApplyOpacity() {
    if (hwnd_ == nullptr) {
        return;
    }
    const float clamped = std::clamp(config_.osk.opacity, 0.60f, 1.00f);
    const BYTE alpha = static_cast<BYTE>(std::lround(clamped * 255.0f));
    SetLayeredWindowAttributes(hwnd_, 0, alpha, LWA_ALPHA);
    lastAppliedOpacity_ = clamped;
}

void MangaOsk::UpdateWindowSizeAndPosition(bool reposition) {
    if (hwnd_ == nullptr) {
        return;
    }

    const float scale = std::clamp(config_.osk.scale, 0.70f, 1.30f) * dpiScale_;
    const int baseH = kBaseHeight + (showQuickSettings_ ? kQuickSettingsExtraH : 0);
    const int winW = static_cast<int>(std::lround(kBaseWidth * scale));
    const int winH = static_cast<int>(std::lround(baseH * scale));

    if (!reposition) {
        SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, winW, winH, SWP_NOMOVE | SWP_NOACTIVATE);
        return;
    }

    POINT cursorPt{};
    GetCursorPos(&cursorPt);
    HMONITOR mon = MonitorFromPoint(cursorPt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT workArea{0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN)};
    if (GetMonitorInfoW(mon, &mi)) {
        workArea = mi.rcWork;
    }

    const int areaW = workArea.right - workArea.left;
    const int areaH = workArea.bottom - workArea.top;
    const int margin = static_cast<int>(std::lround(20.0f * dpiScale_));

    int x = workArea.left + (areaW - winW) / 2;
    int y = workArea.bottom - winH - margin;

    switch (config_.osk.dockPosition) {
        case OskDockPosition::BottomCenter:
            x = workArea.left + (areaW - winW) / 2;
            y = workArea.bottom - winH - margin;
            break;
        case OskDockPosition::TopCenter:
            x = workArea.left + (areaW - winW) / 2;
            y = workArea.top + margin;
            break;
        case OskDockPosition::Center:
            x = workArea.left + (areaW - winW) / 2;
            y = workArea.top + (areaH - winH) / 2;
            break;
        case OskDockPosition::LastDragged:
            if (config_.osk.posX >= 0 && config_.osk.posY >= 0) {
                const int virtL = GetSystemMetrics(SM_XVIRTUALSCREEN);
                const int virtT = GetSystemMetrics(SM_YVIRTUALSCREEN);
                const int virtR = virtL + GetSystemMetrics(SM_CXVIRTUALSCREEN);
                const int virtB = virtT + GetSystemMetrics(SM_CYVIRTUALSCREEN);
                x = std::clamp(config_.osk.posX, virtL, std::max(virtL, virtR - winW));
                y = std::clamp(config_.osk.posY, virtT, std::max(virtT, virtB - winH));
            }
            break;
    }

    SetWindowPos(hwnd_, HWND_TOPMOST, x, y, winW, winH, SWP_NOACTIVATE);
}

void MangaOsk::LoadFonts() {
    ImGuiIO& io = ImGui::GetIO();

    auto loadEmbeddedFont = [&io](int resourceId, float pixelSize, const ImFontConfig& baseCfg) -> ImFont* {
        const HMODULE module = GetModuleHandleW(nullptr);
        HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
        if (res == nullptr) return nullptr;
        HGLOBAL handle = LoadResource(module, res);
        if (handle == nullptr) return nullptr;
        void* data = LockResource(handle);
        const DWORD size = SizeofResource(module, res);
        if (data == nullptr || size == 0) return nullptr;
        ImFontConfig cfg = baseCfg;
        cfg.FontDataOwnedByAtlas = false;
        return io.Fonts->AddFontFromMemoryTTF(data, static_cast<int>(size), pixelSize, &cfg);
    };

    const std::filesystem::path exeDir = std::filesystem::path(win_utils::GetExecutablePath()).parent_path();
    const std::filesystem::path regPath = FindExistingFont({
        std::filesystem::path("assets/fonts/Agdasima-Regular.ttf"),
        exeDir / "assets/fonts/Agdasima-Regular.ttf",
        std::filesystem::path(R"(C:\Windows\Fonts\AGENCYR.TTF)"),
        std::filesystem::path(R"(C:\Windows\Fonts\segoeui.ttf)")
    });
    const std::filesystem::path boldPath = FindExistingFont({
        std::filesystem::path("assets/fonts/Agdasima-Bold.ttf"),
        exeDir / "assets/fonts/Agdasima-Bold.ttf",
        std::filesystem::path(R"(C:\Windows\Fonts\AGENCYB.TTF)")
    });
    const std::filesystem::path effectiveBold = boldPath.empty() ? regPath : boldPath;

    ImFontConfig cfg{};
    cfg.OversampleH = 2;
    cfg.OversampleV = 2;
    cfg.PixelSnapH = true;

    fontHeader_ = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 24.0f * dpiScale_, cfg);
    fontKey_    = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 20.0f * dpiScale_, cfg);
    fontSmall_  = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 14.0f * dpiScale_, cfg);

    if ((fontHeader_ == nullptr || fontKey_ == nullptr || fontSmall_ == nullptr) && !effectiveBold.empty()) {
        const std::string boldUtf8 = effectiveBold.string();
        if (fontHeader_ == nullptr) fontHeader_ = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 24.0f * dpiScale_, &cfg);
        if (fontKey_ == nullptr)    fontKey_    = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 20.0f * dpiScale_, &cfg);
        if (fontSmall_ == nullptr)  fontSmall_  = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 14.0f * dpiScale_, &cfg);
    }

    if (fontKey_ == nullptr) {
        fontKey_ = io.Fonts->AddFontDefault();
    }
    if (fontHeader_ == nullptr) fontHeader_ = fontKey_;
    if (fontSmall_ == nullptr) fontSmall_ = fontKey_;
    io.FontDefault = fontKey_;
}

void MangaOsk::ApplyMangaStyle() {
    ImGui::SetCurrentContext(imguiCtx_);
    const MangaPalette pal = GetMangaPalette(config_.darkMangaTheme);
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle{};
    style.WindowRounding = 0.0f;
    style.WindowBorderSize = 0.0f;
    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.Colors[ImGuiCol_Text] = ImGui::ColorConvertU32ToFloat4(pal.ink);
    style.Colors[ImGuiCol_WindowBg] = ImGui::ColorConvertU32ToFloat4(pal.paper);
}

void MangaOsk::BuildLayouts() {
    auto txt = [](const char* lbl, const char* shLbl, const char* t, const char* shT, float w = 1.0f) {
        return KeyDef{lbl, shLbl, w, KeyAction::Text, t, shT, 0, ModNone, -1, true};
    };
    auto ch = [](const char* lower, const char* upper, float w = 1.0f) {
        return KeyDef{lower, upper, w, KeyAction::Text, lower, upper, 0, ModNone, -1, true};
    };
    auto vk = [](const char* lbl, std::uint16_t code, float w = 1.0f, bool rep = true, std::uint8_t mods = ModNone) {
        return KeyDef{lbl, lbl, w, KeyAction::VirtualKey, {}, {}, code, mods, -1, rep};
    };

    // 0: ABC Layer (15.0u wide per row)
    layouts_[0] = {
        {
            txt("`", "~", "`", "~", 1.0f),
            txt("1", "!", "1", "!", 1.0f), txt("2", "@", "2", "@", 1.0f), txt("3", "#", "3", "#", 1.0f),
            txt("4", "$", "4", "$", 1.0f), txt("5", "%", "5", "%", 1.0f), txt("6", "^", "6", "^", 1.0f),
            txt("7", "&", "7", "&", 1.0f), txt("8", "*", "8", "*", 1.0f), txt("9", "(", "9", "(", 1.0f),
            txt("0", ")", "0", ")", 1.0f), txt("-", "_", "-", "_", 1.0f), txt("=", "+", "=", "+", 1.0f),
            vk("Backspace", VK_BACK, 2.0f, true)
        },
        {
            vk("Tab", VK_TAB, 1.5f, false),
            ch("q", "Q"), ch("w", "W"), ch("e", "E"), ch("r", "R"), ch("t", "T"),
            ch("y", "Y"), ch("u", "U"), ch("i", "I"), ch("o", "O"), ch("p", "P"),
            txt("[", "{", "[", "{", 1.0f), txt("]", "}", "]", "}", 1.0f),
            txt("\\", "|", "\\", "|", 1.5f)
        },
        {
            KeyDef{"Caps", "CAPS", 1.75f, KeyAction::CapsLock, {}, {}, 0, ModNone, -1, false},
            ch("a", "A"), ch("s", "S"), ch("d", "D"), ch("f", "F"), ch("g", "G"),
            ch("h", "H"), ch("j", "J"), ch("k", "K"), ch("l", "L"),
            txt(";", ":", ";", ":", 1.0f), txt("'", "\"", "'", "\"", 1.0f),
            vk("Enter", VK_RETURN, 2.25f, false)
        },
        {
            KeyDef{"Shift", "SHIFT", 2.0f, KeyAction::Shift, {}, {}, 0, ModNone, -1, false},
            ch("z", "Z"), ch("x", "X"), ch("c", "C"), ch("v", "V"), ch("b", "B"),
            ch("n", "N"), ch("m", "M"),
            txt(",", "<", ",", "<", 1.0f), txt(".", ">", ".", ">", 1.0f), txt("/", "?", "/", "?", 1.0f),
            KeyDef{"Shift", "SHIFT", 2.0f, KeyAction::Shift, {}, {}, 0, ModNone, -1, false},
            vk("\xE2\x96\xB2", VK_UP, 1.0f, true)
        },
        {
            vk("Esc", VK_ESCAPE, 1.25f, false),
            vk("Tab", VK_TAB, 1.25f, false),
            vk("Win", VK_LWIN, 1.25f, false),
            txt("SPACE", "SPACE", " ", " ", 7.0f),
            vk("Del", VK_DELETE, 1.25f, true),
            vk("\xE2\x97\x80", VK_LEFT, 1.0f, true),
            vk("\xE2\x96\xBC", VK_DOWN, 1.0f, true),
            vk("\xE2\x96\xB6", VK_RIGHT, 1.0f, true)
        }
    };

    // 1: 123 Layer (Numpad + F1-F12 + Navigation, 15.0u wide)
    layouts_[1] = {
        {
            vk("F1", VK_F1, 1.0f, false), vk("F2", VK_F2, 1.0f, false), vk("F3", VK_F3, 1.0f, false),
            vk("F4", VK_F4, 1.0f, false), vk("F5", VK_F5, 1.0f, false), vk("F6", VK_F6, 1.0f, false),
            vk("F7", VK_F7, 1.0f, false), vk("F8", VK_F8, 1.0f, false), vk("F9", VK_F9, 1.0f, false),
            vk("F10", VK_F10, 1.0f, false), vk("F11", VK_F11, 1.0f, false), vk("F12", VK_F12, 1.0f, false),
            vk("DEL", VK_DELETE, 1.5f, true), vk("BKSP", VK_BACK, 1.5f, true)
        },
        {
            vk("ESC", VK_ESCAPE, 1.5f, false), vk("HOME", VK_HOME, 1.75f, false), vk("END", VK_END, 1.75f, false),
            txt("7", "7", "7", "7", 1.5f), txt("8", "8", "8", "8", 1.5f), txt("9", "9", "9", "9", 1.5f),
            txt("/", "/", "/", "/", 1.25f), txt("*", "*", "*", "*", 1.25f),
            txt("(", "(", "(", "(", 1.5f), txt(")", ")", ")", ")", 1.5f)
        },
        {
            vk("TAB", VK_TAB, 1.5f, false), vk("PGUP", VK_PRIOR, 1.75f, false), vk("PGDN", VK_NEXT, 1.75f, false),
            txt("4", "4", "4", "4", 1.5f), txt("5", "5", "5", "5", 1.5f), txt("6", "6", "6", "6", 1.5f),
            txt("-", "-", "-", "-", 1.25f), txt("+", "+", "+", "+", 1.25f),
            vk("ENTER", VK_RETURN, 3.0f, false)
        },
        {
            vk("INS", VK_INSERT, 1.5f, false), vk("PRTSC", VK_SNAPSHOT, 1.75f, false), vk("\xE2\x96\xB2", VK_UP, 1.75f, true),
            txt("1", "1", "1", "1", 1.5f), txt("2", "2", "2", "2", 1.5f), txt("3", "3", "3", "3", 1.5f),
            txt("%", "%", "%", "%", 1.25f), txt("=", "=", "=", "=", 1.25f),
            txt("SPACE", "SPACE", " ", " ", 3.0f)
        },
        {
            vk("\xE2\x97\x80", VK_LEFT, 1.75f, true), vk("\xE2\x96\xBC", VK_DOWN, 1.75f, true), vk("\xE2\x96\xB6", VK_RIGHT, 1.5f, true),
            txt("0", "0", "0", "0", 3.0f), txt(".", ".", ".", ".", 1.5f), txt(",", ",", ",", ",", 1.5f),
            txt(":", ":", ":", ":", 1.25f), txt(";", ";", ";", ";", 1.25f),
            vk("BKSP", VK_BACK, 1.5f, true)
        }
    };

    // 2: SYM Layer (15.0u wide)
    layouts_[2] = {
        {
            txt("!", "!", "!", "!", 1.0f), txt("@", "@", "@", "@", 1.0f), txt("#", "#", "#", "#", 1.0f),
            txt("$", "$", "$", "$", 1.0f), txt("%", "%", "%", "%", 1.0f), txt("^", "^", "^", "^", 1.0f),
            txt("&", "&", "&", "&", 1.0f), txt("*", "*", "*", "*", 1.0f), txt("(", "(", "(", "(", 1.0f),
            txt(")", ")", ")", ")", 1.0f), txt("_", "_", "_", "_", 1.0f), txt("+", "+", "+", "+", 1.0f),
            txt("~", "~", "~", "~", 1.0f), vk("BKSP", VK_BACK, 2.0f, true)
        },
        {
            vk("TAB", VK_TAB, 1.5f, false),
            txt("[", "[", "[", "[", 1.0f), txt("]", "]", "]", "]", 1.0f), txt("{", "{", "{", "{", 1.0f),
            txt("}", "}", "}", "}", 1.0f), txt("\\", "\\", "\\", "\\", 1.0f), txt("|", "|", "|", "|", 1.0f),
            txt(";", ";", ";", ";", 1.0f), txt(":", ":", ":", ":", 1.0f), txt("'", "'", "'", "'", 1.0f),
            txt("\"", "\"", "\"", "\"", 1.0f), txt("<", "<", "<", "<", 1.0f), txt(">", ">", ">", ">", 1.0f),
            txt("?", "?", "?", "?", 1.5f)
        },
        {
            vk("ESC", VK_ESCAPE, 1.75f, false),
            txt("-", "-", "-", "-", 1.0f), txt("=", "=", "=", "=", 1.0f), txt("/", "/", "/", "/", 1.0f),
            txt(",", ",", ",", ",", 1.0f), txt(".", ".", ".", ".", 1.0f), txt("`", "`", "`", "`", 1.0f),
            txt("=>", "=>", "=>", "=>", 1.25f), txt("->", "->", "->", "->", 1.25f), txt("::", "::", "::", "::", 1.25f),
            txt("!=", "!=", "!=", "!=", 1.25f),
            vk("ENTER", VK_RETURN, 2.25f, false)
        },
        {
            txt("<= ", "<=", "<=", "<=", 1.0f),
            txt(">=", ">=", ">=", ">=", 1.0f),
            txt("&&", "&&", "&&", "&&", 1.0f),
            txt("||", "||", "||", "||", 1.0f),
            txt("==", "==", "==", "==", 1.0f),
            txt("/*", "/*", "/*", "/*", 1.0f),
            txt("*/", "*/", "*/", "*/", 1.0f),
            txt("//", "//", "//", "//", 1.0f),
            txt("\xC2\xAB", "\xC2\xAB", "\xC2\xAB", "\xC2\xAB", 1.0f),
            txt("\xC2\xBB", "\xC2\xBB", "\xC2\xBB", "\xC2\xBB", 1.0f),
            txt("\xC2\xB1", "\xC2\xB1", "\xC2\xB1", "\xC2\xB1", 1.0f),
            txt("\xC3\x97", "\xC3\x97", "\xC3\x97", "\xC3\x97", 1.0f),
            txt("\xC3\xB7", "\xC3\xB7", "\xC3\xB7", "\xC3\xB7", 1.0f),
            vk("UP", VK_UP, 2.0f, true)
        },
        {
            vk("ESC", VK_ESCAPE, 1.5f, false),
            txt("SPACE", "SPACE", " ", " ", 10.5f),
            vk("\xE2\x97\x80", VK_LEFT, 1.0f, true),
            vk("\xE2\x96\xBC", VK_DOWN, 1.0f, true),
            vk("\xE2\x96\xB6", VK_RIGHT, 1.0f, true)
        }
    };

    // 3: MACRO Layer (2 rows of 4 customizable macro cards + bottom utility row)
    layouts_[3] = {
        {
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 0, false},
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 1, false},
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 2, false},
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 3, false}
        },
        {
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 4, false},
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 5, false},
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 6, false},
            KeyDef{"", "", 3.75f, KeyAction::MacroSlot, {}, {}, 0, ModNone, 7, false}
        },
        {
            vk("ESC", VK_ESCAPE, 2.0f, false),
            vk("TAB", VK_TAB, 2.0f, false),
            txt("SPACE", "SPACE", " ", " ", 6.0f),
            vk("BKSP", VK_BACK, 2.5f, true),
            vk("ENTER", VK_RETURN, 2.5f, false)
        }
    };
}

const std::vector<std::vector<MangaOsk::KeyDef>>& MangaOsk::GetActiveRows() const noexcept {
    const int idx = std::clamp(static_cast<int>(activeLayer_), 0, 3);
    return layouts_[static_cast<std::size_t>(idx)];
}

void MangaOsk::ClampFocus() noexcept {
    const auto& rows = GetActiveRows();
    if (rows.empty()) {
        focusRow_ = 0;
        focusCol_ = 0;
        return;
    }
    focusRow_ = std::clamp(focusRow_, 0, static_cast<int>(rows.size()) - 1);
    const int cols = static_cast<int>(rows[static_cast<std::size_t>(focusRow_)].size());
    focusCol_ = (cols > 0) ? std::clamp(focusCol_, 0, cols - 1) : 0;
}

void MangaOsk::MoveFocus(int dRow, int dCol) {
    const auto& rows = GetActiveRows();
    if (rows.empty()) return;
    ClampFocus();

    const int numRows = static_cast<int>(rows.size());
    if (dCol != 0) {
        const int numCols = static_cast<int>(rows[static_cast<std::size_t>(focusRow_)].size());
        if (numCols > 0) {
            focusCol_ = (focusCol_ + dCol + numCols) % numCols;
        }
    }

    if (dRow != 0) {
        auto getCenterX = [&](int r, int c) -> float {
            const auto& row = rows[static_cast<std::size_t>(r)];
            float totalW = 0.0f;
            for (const auto& k : row) totalW += k.weight;
            float acc = 0.0f;
            for (int i = 0; i < c; ++i) acc += row[static_cast<std::size_t>(i)].weight;
            return (acc + row[static_cast<std::size_t>(c)].weight * 0.5f) / std::max(1.0f, totalW);
        };

        const float curCenterNorm = getCenterX(focusRow_, focusCol_);
        focusRow_ = (focusRow_ + dRow + numRows) % numRows;
        const auto& targetRow = rows[static_cast<std::size_t>(focusRow_)];
        int bestCol = 0;
        float bestDist = 1e9f;
        for (int c = 0; c < static_cast<int>(targetRow.size()); ++c) {
            const float dist = std::abs(getCenterX(focusRow_, c) - curCenterNorm);
            if (dist < bestDist) {
                bestDist = dist;
                bestCol = c;
            }
        }
        focusCol_ = bestCol;
    }
}

void MangaOsk::SendUnicodeText(const std::string& utf8) const {
    if (utf8.empty()) return;
    const int wideLen = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    if (wideLen <= 0) return;

    std::vector<wchar_t> wide(static_cast<std::size_t>(wideLen));
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), wide.data(), wideLen);

    std::vector<INPUT> inputs;
    inputs.reserve(static_cast<std::size_t>(wideLen) * 2);
    for (wchar_t ch : wide) {
        INPUT down{};
        down.type = INPUT_KEYBOARD;
        down.ki.wVk = 0;
        down.ki.wScan = static_cast<WORD>(ch);
        down.ki.dwFlags = KEYEVENTF_UNICODE;
        inputs.push_back(down);

        INPUT up = down;
        up.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        inputs.push_back(up);
    }
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

void MangaOsk::SendVirtualKey(std::uint16_t vk, std::uint8_t modifiers) const {
    if (vk == 0) return;
    const bool useScanCodes = config_.useHardwareScanCodes;

    auto pushKey = [&](WORD code, bool pressed) {
        INPUT inp{};
        inp.type = INPUT_KEYBOARD;
        const DWORD ext = IsExtendedVkOsk(code) ? KEYEVENTF_EXTENDEDKEY : 0;
        const DWORD up = pressed ? 0 : KEYEVENTF_KEYUP;
        if (useScanCodes) {
            const UINT sc = MapVirtualKeyW(code, MAPVK_VK_TO_VSC);
            if (sc != 0) {
                inp.ki.wVk = 0;
                inp.ki.wScan = static_cast<WORD>(sc);
                inp.ki.dwFlags = KEYEVENTF_SCANCODE | ext | up;
                SendInput(1, &inp, sizeof(INPUT));
                return;
            }
        }
        inp.ki.wVk = code;
        inp.ki.dwFlags = ext | up;
        SendInput(1, &inp, sizeof(INPUT));
    };

    if ((modifiers & ModCtrl) != 0) pushKey(VK_LCONTROL, true);
    if ((modifiers & ModShift) != 0) pushKey(VK_LSHIFT, true);
    if ((modifiers & ModAlt) != 0) pushKey(VK_LMENU, true);
    if ((modifiers & ModWin) != 0) pushKey(VK_LWIN, true);

    pushKey(vk, true);
    pushKey(vk, false);

    if ((modifiers & ModWin) != 0) pushKey(VK_LWIN, false);
    if ((modifiers & ModAlt) != 0) pushKey(VK_LMENU, false);
    if ((modifiers & ModShift) != 0) pushKey(VK_LSHIFT, false);
    if ((modifiers & ModCtrl) != 0) pushKey(VK_LCONTROL, false);
}

void MangaOsk::SendMacroText(const std::string& macroText) const {
    if (macroText.empty()) return;

    std::uint8_t mods = ModNone;
    std::size_t pos = 0;
    while (pos < macroText.size()) {
        if (macroText[pos] == '^') {
            mods |= ModCtrl;
            ++pos;
        } else if (macroText[pos] == '!') {
            mods |= ModAlt;
            ++pos;
        } else if (macroText[pos] == '+') {
            mods |= ModShift;
            ++pos;
        } else if (macroText[pos] == '#') {
            mods |= ModWin;
            ++pos;
        } else {
            break;
        }
    }

    if (mods != ModNone && pos < macroText.size()) {
        const WORD vk = ParseNamedKey(macroText.substr(pos));
        if (vk != 0) {
            SendVirtualKey(vk, mods);
            return;
        }
    }

    SendUnicodeText(macroText);
}

void MangaOsk::TriggerKey(const KeyDef& key) {
    switch (key.action) {
        case KeyAction::Text: {
            const bool upper = shiftActive_ ^ capsLock_;
            const std::string& out = upper ? key.shiftText : key.text;
            SendUnicodeText(out);
            if (shiftActive_) {
                shiftActive_ = false;
            }
            break;
        }
        case KeyAction::VirtualKey: {
            SendVirtualKey(key.vk, key.modifiers);
            if (key.vk == VK_RETURN && config_.osk.autoCloseOnEnter) {
                Hide();
            }
            break;
        }
        case KeyAction::Shift: {
            if (capsLock_) {
                capsLock_ = false;
                shiftActive_ = false;
            } else {
                shiftActive_ = !shiftActive_;
            }
            break;
        }
        case KeyAction::CapsLock: {
            capsLock_ = !capsLock_;
            shiftActive_ = false;
            break;
        }
        case KeyAction::MacroSlot: {
            if (key.macroIndex >= 0 && key.macroIndex < static_cast<int>(config_.osk.macros.size())) {
                SendMacroText(config_.osk.macros[static_cast<std::size_t>(key.macroIndex)].text);
            }
            break;
        }
    }
}

void MangaOsk::TriggerFocusedKey() {
    const auto& rows = GetActiveRows();
    if (rows.empty()) return;
    ClampFocus();
    lastPressedRow_ = focusRow_;
    lastPressedCol_ = focusCol_;
    keyPressFlash_ = 1.0f;
    TriggerKey(rows[static_cast<std::size_t>(focusRow_)][static_cast<std::size_t>(focusCol_)]);
}

void MangaOsk::ProcessGamepad(const OskGamepadState& state, std::uint64_t nowMs) {
    if (!visible_) {
        prevPad_ = state;
        return;
    }

    // Navigation: D-Pad or Left Stick
    int navDir = -1;
    if (state.dpadUp || state.leftStickY < -0.45f) navDir = 0;
    else if (state.dpadDown || state.leftStickY > 0.45f) navDir = 1;
    else if (state.dpadLeft || state.leftStickX < -0.45f) navDir = 2;
    else if (state.dpadRight || state.leftStickX > 0.45f) navDir = 3;

    if (navDir >= 0) {
        const bool newlyPressed = (navDir != heldNavDir_);
        if (newlyPressed) {
            heldNavDir_ = navDir;
            navRepeatStartMs_ = nowMs;
            navLastRepeatMs_ = nowMs;
            MoveFocus(navDir == 0 ? -1 : (navDir == 1 ? 1 : 0), navDir == 2 ? -1 : (navDir == 3 ? 1 : 0));
        } else if ((nowMs - navRepeatStartMs_ >= kRepeatInitialMs) && (nowMs - navLastRepeatMs_ >= kRepeatIntervalMs)) {
            navLastRepeatMs_ = nowMs;
            MoveFocus(navDir == 0 ? -1 : (navDir == 1 ? 1 : 0), navDir == 2 ? -1 : (navDir == 3 ? 1 : 0));
        }
    } else {
        heldNavDir_ = -1;
    }

    // B = Close OSK
    if (state.buttonB && !prevPad_.buttonB) {
        prevPad_ = state;
        Hide();
        return;
    }

    // RB = Cycle Layer
    if (state.rightBumper && !prevPad_.rightBumper) {
        activeLayer_ = static_cast<Layer>((static_cast<int>(activeLayer_) + 1) % 4);
        ClampFocus();
    }

    // LB = Shift / Double-tap Caps Lock
    if (state.leftBumper && !prevPad_.leftBumper) {
        if (nowMs - lastLbTapMs_ <= kDoubleTapCapsMs) {
            capsLock_ = !capsLock_;
            shiftActive_ = false;
            lastLbTapMs_ = 0;
        } else {
            if (capsLock_) {
                capsLock_ = false;
                shiftActive_ = false;
            } else {
                shiftActive_ = !shiftActive_;
            }
            lastLbTapMs_ = nowMs;
        }
    }

    // A = Type focused key (with repeat on repeatable keys)
    if (state.buttonA) {
        if (!prevPad_.buttonA) {
            aRepeatStartMs_ = nowMs;
            aLastRepeatMs_ = nowMs;
            TriggerFocusedKey();
        } else {
            const auto& rows = GetActiveRows();
            ClampFocus();
            const bool repeatable = !rows.empty() &&
                rows[static_cast<std::size_t>(focusRow_)][static_cast<std::size_t>(focusCol_)].repeatable;
            if (repeatable && (nowMs - aRepeatStartMs_ >= kRepeatInitialMs) && (nowMs - aLastRepeatMs_ >= kRepeatIntervalMs)) {
                aLastRepeatMs_ = nowMs;
                TriggerFocusedKey();
            }
        }
    }

    // X = Backspace (hold-to-repeat)
    if (state.buttonX) {
        if (!prevPad_.buttonX) {
            xRepeatStartMs_ = nowMs;
            xLastRepeatMs_ = nowMs;
            SendVirtualKey(VK_BACK, ModNone);
        } else if ((nowMs - xRepeatStartMs_ >= kRepeatInitialMs) && (nowMs - xLastRepeatMs_ >= kRepeatIntervalMs)) {
            xLastRepeatMs_ = nowMs;
            SendVirtualKey(VK_BACK, ModNone);
        }
    }

    // Y = Space
    if (state.buttonY && !prevPad_.buttonY) {
        SendUnicodeText(" ");
    }

    // LT = Move caret Left
    if (state.leftTrigger) {
        if (!prevPad_.leftTrigger) {
            ltRepeatStartMs_ = nowMs;
            ltLastRepeatMs_ = nowMs;
            SendVirtualKey(VK_LEFT, ModNone);
        } else if ((nowMs - ltRepeatStartMs_ >= kRepeatInitialMs) && (nowMs - ltLastRepeatMs_ >= kRepeatIntervalMs)) {
            ltLastRepeatMs_ = nowMs;
            SendVirtualKey(VK_LEFT, ModNone);
        }
    }

    // RT = Move caret Right
    if (state.rightTrigger) {
        if (!prevPad_.rightTrigger) {
            rtRepeatStartMs_ = nowMs;
            rtLastRepeatMs_ = nowMs;
            SendVirtualKey(VK_RIGHT, ModNone);
        } else if ((nowMs - rtRepeatStartMs_ >= kRepeatInitialMs) && (nowMs - rtLastRepeatMs_ >= kRepeatIntervalMs)) {
            rtLastRepeatMs_ = nowMs;
            SendVirtualKey(VK_RIGHT, ModNone);
        }
    }

    // Start = Enter
    if (state.start && !prevPad_.start) {
        SendVirtualKey(VK_RETURN, ModNone);
        if (config_.osk.autoCloseOnEnter) {
            prevPad_ = state;
            Hide();
            return;
        }
    }

    prevPad_ = state;
}

void MangaOsk::Render() {
    if (!visible_ || !imguiInitialized_ || hwnd_ == nullptr || IsIconic(hwnd_)) {
        return;
    }

    SyncAppearance();

    ImGui::SetCurrentContext(imguiCtx_);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    RenderUI();

    const MangaPalette pal = GetMangaPalette(config_.darkMangaTheme);
    const ImVec4 clearVec = ImGui::ColorConvertU32ToFloat4(pal.paper);
    ImGui::Render();
    const float clearColor[4] = {clearVec.x, clearVec.y, clearVec.z, 1.0f};
    d3dContext_->OMSetRenderTargets(1, &mainRenderTargetView_, nullptr);
    d3dContext_->ClearRenderTargetView(mainRenderTargetView_, clearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

    swapChain_->Present(1, 0);
}

void MangaOsk::RenderUI() {
    const ImGuiIO& io = ImGui::GetIO();
    const MangaPalette pal = GetMangaPalette(config_.darkMangaTheme);
    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;
    const float sc = dpiScale_ * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    keyPressFlash_ = ExpSmooth(keyPressFlash_, 0.0f, 14.0f, io.DeltaTime);

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(io.DisplaySize);
    constexpr ImGuiWindowFlags rootFlags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    ImGui::Begin("VicariusMangaOskRoot", nullptr, rootFlags);

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(winW, winH), pal.paper);

    const float headerH = 44.0f * sc;
    const float quickH = showQuickSettings_ ? (44.0f * sc) : 0.0f;
    const float legendH = 34.0f * sc;
    const float bodyTop = headerH + quickH;
    const float bodyBot = winH - legendH;

    // Subtle Halftone Corners on Keyboard Body
    if (halftoneSRV_ != nullptr) {
        draw->PushClipRect(ImVec2(2.0f, bodyTop), ImVec2(winW - 2.0f, bodyBot), true);
        const float htSz = 110.0f * sc;
        DrawHalftoneCorner(draw, reinterpret_cast<ImTextureID>(halftoneSRV_), ImVec2(0.0f, bodyTop), ImVec2(htSz, bodyTop + htSz), 0, pal.halftone, 8.0f * sc);
        DrawHalftoneCorner(draw, reinterpret_cast<ImTextureID>(halftoneSRV_), ImVec2(winW - htSz, bodyTop), ImVec2(winW, bodyTop + htSz), 1, pal.halftone, 8.0f * sc);
        DrawHalftoneCorner(draw, reinterpret_cast<ImTextureID>(halftoneSRV_), ImVec2(winW - htSz, bodyBot - htSz), ImVec2(winW, bodyBot), 2, pal.halftone, 8.0f * sc);
        DrawHalftoneCorner(draw, reinterpret_cast<ImTextureID>(halftoneSRV_), ImVec2(0.0f, bodyBot - htSz), ImVec2(htSz, bodyBot), 3, pal.halftone, 8.0f * sc);
        draw->PopClipRect();
    }

    bool configChanged = false;
    RenderHeader(pal, winW, headerH, configChanged);
    if (showQuickSettings_) {
        RenderQuickSettings(pal, winW, headerH, quickH, configChanged);
    }
    RenderKeyGrid(pal, winW, bodyTop, bodyBot);
    RenderLegendBar(pal, winW, bodyBot, legendH);

    // Outer 2.5px ink border
    const float borderW = 2.5f * sc;
    draw->AddRect(
        ImVec2(borderW * 0.5f, borderW * 0.5f),
        ImVec2(winW - borderW * 0.5f, winH - borderW * 0.5f),
        pal.ink, 0.0f, 0, borderW
    );

    if (configChanged) {
        SanitizeConfig(config_);
        if (onConfigChanged_) {
            onConfigChanged_();
        }
    }

    ImGui::End();
}

void MangaOsk::RenderHeader(const MangaPalette& pal, float winW, float headerH, bool& configChanged) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float sc = dpiScale_ * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    // Top bar paper strip + bottom ink divider
    draw->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(winW, headerH), pal.card);
    draw->AddLine(ImVec2(0.0f, headerH), ImVec2(winW, headerH), pal.ink, 2.5f * sc);

    // Left slanted dark-ink trapezoid with "VICARIUS // OSK"
    const float trapTopW = 248.0f * sc;
    const float trapBotW = 228.0f * sc;
    const MangaQuad titleQuad{
        ImVec2(0.0f, 0.0f),
        ImVec2(trapTopW, 0.0f),
        ImVec2(trapBotW, headerH),
        ImVec2(0.0f, headerH)
    };
    DrawMangaPanel(draw, titleQuad, IM_COL32(14, 17, 23, 255), pal.ink, 2.0f * sc);

    const float titleFontSz = 23.0f * std::clamp(config_.osk.scale, 0.70f, 1.30f);
    const ImVec2 titleSz = fontHeader_->CalcTextSizeA(titleFontSz, 240.0f * sc, 0.0f, "VICARIUS // OSK");
    draw->AddText(
        fontHeader_, titleFontSz,
        ImVec2(18.0f * sc, (headerH - titleSz.y) * 0.5f),
        IM_COL32(255, 255, 255, 255),
        "VICARIUS // OSK"
    );

    // Center 4 slanted layer tabs: [ ABC ] [ 123 ] [ SYM ] [ MACRO ]
    static constexpr const char* kTabLabels[4] = {"ABC", "123", "SYM", "MACRO"};
    const float tabW = 78.0f * sc;
    const float tabH = 27.0f * sc;
    const float tabSlant = 10.0f * sc;
    const float tabGap = 6.0f * sc;
    const float tabY = (headerH - tabH) * 0.5f;
    float tabX = trapTopW + 14.0f * sc;
    const float tabFontSz = 16.0f * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    bool anyInteractiveHovered = false;
    for (int i = 0; i < 4; ++i) {
        const MangaQuad tQuad{
            ImVec2(tabX + tabSlant, tabY),
            ImVec2(tabX + tabSlant + tabW, tabY),
            ImVec2(tabX + tabW, tabY + tabH),
            ImVec2(tabX, tabY + tabH)
        };
        ImGui::SetCursorScreenPos(ImVec2(tabX, tabY));
        char tid[24];
        std::snprintf(tid, sizeof(tid), "##OskTab_%d", i);
        ImGui::InvisibleButton(tid, ImVec2(tabW + tabSlant, tabH));
        const bool hov = ImGui::IsItemHovered();
        if (hov) {
            anyInteractiveHovered = true;
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (ImGui::IsItemClicked()) {
            activeLayer_ = static_cast<Layer>(i);
            ClampFocus();
        }

        const bool isActive = (static_cast<int>(activeLayer_) == i);
        const ImU32 fillCol = isActive ? pal.amber : (hov ? pal.amberSoft : pal.paper);
        const ImU32 textCol = isActive ? IM_COL32(10, 12, 16, 255) : pal.ink;
        DrawMangaPanel(draw, tQuad, fillCol, pal.ink, 2.0f * sc);

        const ImVec2 lSz = fontSmall_->CalcTextSizeA(tabFontSz, tabW, 0.0f, kTabLabels[i]);
        draw->AddText(
            fontSmall_, tabFontSz,
            ImVec2(tabX + (tabW + tabSlant - lSz.x) * 0.5f, tabY + (tabH - lSz.y) * 0.5f),
            textCol, kTabLabels[i]
        );
        tabX += tabW + tabGap;
    }

    // Right 2 square warm-amber buttons: [ Gear ] and [ X ]
    const float btnSz = 27.0f * sc;
    const float btnGap = 6.0f * sc;
    const float btnY = (headerH - btnSz) * 0.5f;
    const float closeX = winW - 14.0f * sc - btnSz;
    const float gearX = closeX - btnGap - btnSz;

    // Gear button
    {
        const ImVec2 p0(gearX, btnY);
        const ImVec2 p1(gearX + btnSz, btnY + btnSz);
        ImGui::SetCursorScreenPos(p0);
        ImGui::InvisibleButton("##OskGear", ImVec2(btnSz, btnSz));
        const bool hov = ImGui::IsItemHovered();
        if (hov) {
            anyInteractiveHovered = true;
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (ImGui::IsItemClicked()) {
            showQuickSettings_ = !showQuickSettings_;
            UpdateWindowSizeAndPosition(false);
        }
        draw->AddRectFilled(p0, p1, showQuickSettings_ ? pal.amberSoft : (hov ? IM_COL32(255, 200, 64, 255) : pal.amber));
        draw->AddRect(p0, p1, pal.ink, 0.0f, 0, 2.0f * sc);

        const ImVec2 c(gearX + btnSz * 0.5f, btnY + btnSz * 0.5f);
        const float rOuter = btnSz * 0.30f;
        const float rInner = btnSz * 0.14f;
        for (int t = 0; t < 8; ++t) {
            const float ang = static_cast<float>(t) * 0.785398f;
            draw->AddLine(
                ImVec2(c.x + std::cos(ang) * (rOuter * 0.6f), c.y + std::sin(ang) * (rOuter * 0.6f)),
                ImVec2(c.x + std::cos(ang) * rOuter, c.y + std::sin(ang) * rOuter),
                IM_COL32(10, 12, 16, 255), 2.2f * sc
            );
        }
        draw->AddCircleFilled(c, rOuter * 0.70f, IM_COL32(10, 12, 16, 255), 16);
        draw->AddCircleFilled(c, rInner, pal.amber, 12);
    }

    // Close [X] button
    {
        const ImVec2 p0(closeX, btnY);
        const ImVec2 p1(closeX + btnSz, btnY + btnSz);
        ImGui::SetCursorScreenPos(p0);
        ImGui::InvisibleButton("##OskClose", ImVec2(btnSz, btnSz));
        const bool hov = ImGui::IsItemHovered();
        if (hov) {
            anyInteractiveHovered = true;
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        if (ImGui::IsItemClicked()) {
            Hide();
        }
        draw->AddRectFilled(p0, p1, hov ? IM_COL32(255, 200, 64, 255) : pal.amber);
        draw->AddRect(p0, p1, pal.ink, 0.0f, 0, 2.0f * sc);

        const ImVec2 c(closeX + btnSz * 0.5f, btnY + btnSz * 0.5f);
        const float r = btnSz * 0.24f;
        draw->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), IM_COL32(10, 12, 16, 255), 2.2f * sc);
        draw->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x - r, c.y + r), IM_COL32(10, 12, 16, 255), 2.2f * sc);
    }

    // Header drag-to-reposition (using Win32 SetWindowPos so focus is never stolen)
    if (!anyInteractiveHovered && ImGui::IsMouseHoveringRect(ImVec2(0.0f, 0.0f), ImVec2(winW, headerH))) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            draggingWindow_ = true;
            GetCursorPos(&dragStartCursor_);
            RECT wr{};
            GetWindowRect(hwnd_, &wr);
            dragStartWinPos_ = {wr.left, wr.top};
        }
    }
    if (draggingWindow_) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            POINT cur{};
            GetCursorPos(&cur);
            const int nx = dragStartWinPos_.x + (cur.x - dragStartCursor_.x);
            const int ny = dragStartWinPos_.y + (cur.y - dragStartCursor_.y);
            SetWindowPos(hwnd_, HWND_TOPMOST, nx, ny, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
        } else {
            draggingWindow_ = false;
            RECT wr{};
            GetWindowRect(hwnd_, &wr);
            config_.osk.posX = wr.left;
            config_.osk.posY = wr.top;
            config_.osk.dockPosition = OskDockPosition::LastDragged;
            configChanged = true;
        }
    }
}

void MangaOsk::RenderQuickSettings(const MangaPalette& pal, float winW, float topY, float barH, bool& configChanged) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float sc = dpiScale_ * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    draw->AddRectFilled(ImVec2(0.0f, topY), ImVec2(winW, topY + barH), pal.cardAlt);
    draw->AddLine(ImVec2(0.0f, topY + barH), ImVec2(winW, topY + barH), pal.ink, 2.0f * sc);

    const float padX = 16.0f * sc;
    const float fontSz = 14.0f * std::clamp(config_.osk.scale, 0.70f, 1.30f);
    const float ctrlH = 24.0f * sc;
    const float ctrlY = topY + (barH - ctrlH) * 0.5f;

    ImGui::PushFont(fontSmall_);

    // Scale Slider
    float scalePct = config_.osk.scale * 100.0f;
    ImGui::SetCursorScreenPos(ImVec2(padX, ctrlY));
    ImGui::SetNextItemWidth(160.0f * sc);
    if (DrawMangaSliderFloat("##OskQuickScale", "SCALE", &scalePct, 70.0f, 130.0f, "%.0f%%", pal, sc * 0.9f)) {
        config_.osk.scale = std::clamp(scalePct / 100.0f, 0.70f, 1.30f);
        configChanged = true;
    }

    // Opacity Slider
    float opPct = config_.osk.opacity * 100.0f;
    ImGui::SetCursorScreenPos(ImVec2(padX + 245.0f * sc, ctrlY));
    ImGui::SetNextItemWidth(160.0f * sc);
    if (DrawMangaSliderFloat("##OskQuickOpacity", "OPACITY", &opPct, 60.0f, 100.0f, "%.0f%%", pal, sc * 0.9f)) {
        config_.osk.opacity = std::clamp(opPct / 100.0f, 0.60f, 1.00f);
        ApplyOpacity();
        configChanged = true;
    }

    // Dock Position Cycle Pill
    static constexpr const char* kDockLabels[4] = {"DOCK: BOT", "DOCK: TOP", "DOCK: CTR", "DOCK: FREE"};
    const int dIdx = std::clamp(static_cast<int>(config_.osk.dockPosition), 0, 3);
    const float dockW = 115.0f * sc;
    const ImVec2 dockPos(winW - padX - dockW, ctrlY);
    ImGui::SetCursorScreenPos(dockPos);
    if (DrawMangaButton("##OskQuickDock", kDockLabels[dIdx], ImVec2(dockW, ctrlH), pal.amber, IM_COL32(10, 12, 16, 255), pal, sc * 0.9f, false)) {
        config_.osk.dockPosition = static_cast<OskDockPosition>((dIdx + 1) % 4);
        UpdateWindowSizeAndPosition(true);
        configChanged = true;
    }
    (void)fontSz;
    ImGui::PopFont();
}

void MangaOsk::RenderKeyGrid(const MangaPalette& pal, float winW, float topY, float botY) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float sc = dpiScale_ * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    const float padX = 16.0f * sc;
    const float padY = 12.0f * sc;
    const float gapX = 6.0f * sc;
    const float gapY = 7.0f * sc;

    const auto& rows = GetActiveRows();
    if (rows.empty()) return;
    ClampFocus();

    const int numRows = static_cast<int>(rows.size());
    const float availW = winW - padX * 2.0f;
    const float availH = (botY - topY) - padY * 2.0f;
    const float keyH = (availH - gapY * static_cast<float>(numRows - 1)) / static_cast<float>(numRows);

    const float keyFontSz = 19.0f * std::clamp(config_.osk.scale, 0.70f, 1.30f);
    const float smallKeyFontSz = 14.0f * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    for (int r = 0; r < numRows; ++r) {
        const auto& row = rows[static_cast<std::size_t>(r)];
        float totalWeight = 0.0f;
        for (const auto& k : row) totalWeight += k.weight;
        const float rowNetW = availW - gapX * static_cast<float>(row.size() - 1);
        const float y0 = topY + padY + static_cast<float>(r) * (keyH + gapY);

        float curX = padX;
        for (int c = 0; c < static_cast<int>(row.size()); ++c) {
            const KeyDef& key = row[static_cast<std::size_t>(c)];
            const float kw = (rowNetW * key.weight) / std::max(1.0f, totalWeight);
            const ImVec2 baseMin(curX, y0);
            const ImVec2 baseMax(curX + kw, y0 + keyH);

            ImGui::SetCursorScreenPos(baseMin);
            char kid[32];
            std::snprintf(kid, sizeof(kid), "##OskK_%d_%d", r, c);
            ImGui::InvisibleButton(kid, ImVec2(kw, keyH));
            const bool hovered = ImGui::IsItemHovered();
            if (hovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            if (ImGui::IsItemClicked()) {
                focusRow_ = r;
                focusCol_ = c;
                lastPressedRow_ = r;
                lastPressedCol_ = c;
                keyPressFlash_ = 1.0f;
                TriggerKey(key);
            }

            const bool isFocused = (focusRow_ == r && focusCol_ == c);
            const bool isFlashing = (lastPressedRow_ == r && lastPressedCol_ == c && keyPressFlash_ > 0.05f);
            const bool isShiftOn = (key.action == KeyAction::Shift && shiftActive_) ||
                                   (key.action == KeyAction::CapsLock && capsLock_);

            // Pop upward-left when focused, depress when pressed
            float lift = isFocused ? (2.0f * sc) : (hovered ? (1.0f * sc) : 0.0f);
            if (isFlashing) {
                lift -= 2.5f * keyPressFlash_ * sc;
            }
            const ImVec2 kMin(baseMin.x - lift, baseMin.y - lift);
            const ImVec2 kMax(baseMax.x - lift, baseMax.y - lift);

            const float shadowOff = (isFocused ? 5.0f : 3.0f) * sc;
            const float rounding = 3.0f * sc;

            // Hard comic offset shadow
            draw->AddRectFilled(
                ImVec2(kMin.x + shadowOff, kMin.y + shadowOff),
                ImVec2(kMax.x + shadowOff, kMax.y + shadowOff),
                pal.ink, rounding
            );

            // Keycap fill
            ImU32 fillCol = pal.card;
            ImU32 txtCol = pal.ink;
            if (isFocused) {
                fillCol = pal.amber;
                txtCol = IM_COL32(10, 12, 16, 255);
            } else if (isShiftOn) {
                fillCol = pal.amberSoft;
            } else if (hovered) {
                fillCol = pal.cardAlt;
            }

            draw->AddRectFilled(kMin, kMax, fillCol, rounding);
            draw->AddRect(kMin, kMax, pal.ink, rounding, 0, (isFocused ? 2.5f : 2.0f) * sc);

            // Comic corner accent ticks on focused key (matching 'G' in reference)
            if (isFocused) {
                const float tick = 5.0f * sc;
                const float gap = 3.0f * sc;
                draw->AddLine(ImVec2(kMin.x - gap, kMin.y - gap), ImVec2(kMin.x - gap - tick, kMin.y - gap - tick * 0.6f), pal.ink, 1.8f * sc);
                draw->AddLine(ImVec2(kMax.x + gap, kMin.y - gap), ImVec2(kMax.x + gap + tick, kMin.y - gap - tick * 0.6f), pal.ink, 1.8f * sc);
                draw->AddLine(ImVec2(kMin.x - gap, kMax.y + gap), ImVec2(kMin.x - gap - tick, kMax.y + gap + tick * 0.6f), pal.ink, 1.8f * sc);
                draw->AddLine(ImVec2(kMax.x + gap, kMax.y + gap), ImVec2(kMax.x + gap + tick, kMax.y + gap + tick * 0.6f), pal.ink, 1.8f * sc);
            }

            // Determine label or draw crisp vector arrow for arrow keys
            const bool isArrowKey = (key.action == KeyAction::VirtualKey) &&
                                    (key.vk == VK_UP || key.vk == VK_DOWN || key.vk == VK_LEFT || key.vk == VK_RIGHT);
            if (isArrowKey) {
                const ImVec2 center(kMin.x + kw * 0.5f, kMin.y + keyH * 0.5f);
                const float r = std::min(kw, keyH) * 0.20f;
                if (key.vk == VK_UP) {
                    draw->AddTriangleFilled(
                        ImVec2(center.x, center.y - r),
                        ImVec2(center.x - r, center.y + r * 0.75f),
                        ImVec2(center.x + r, center.y + r * 0.75f),
                        txtCol
                    );
                } else if (key.vk == VK_DOWN) {
                    draw->AddTriangleFilled(
                        ImVec2(center.x, center.y + r),
                        ImVec2(center.x - r, center.y - r * 0.75f),
                        ImVec2(center.x + r, center.y - r * 0.75f),
                        txtCol
                    );
                } else if (key.vk == VK_LEFT) {
                    draw->AddTriangleFilled(
                        ImVec2(center.x - r, center.y),
                        ImVec2(center.x + r * 0.75f, center.y - r),
                        ImVec2(center.x + r * 0.75f, center.y + r),
                        txtCol
                    );
                } else {
                    draw->AddTriangleFilled(
                        ImVec2(center.x + r, center.y),
                        ImVec2(center.x - r * 0.75f, center.y - r),
                        ImVec2(center.x - r * 0.75f, center.y + r),
                        txtCol
                    );
                }
            } else {
                std::string displayLabel;
                if (key.action == KeyAction::MacroSlot && key.macroIndex >= 0 && key.macroIndex < 8) {
                    displayLabel = config_.osk.macros[static_cast<std::size_t>(key.macroIndex)].label;
                    if (displayLabel.empty()) displayLabel = "MACRO";
                } else {
                    const bool upper = shiftActive_ ^ capsLock_;
                    displayLabel = upper ? key.shiftLabel : key.label;
                }

                const bool useSmallFont = (displayLabel.size() > 2 && key.action != KeyAction::MacroSlot);
                const float fSz = useSmallFont ? smallKeyFontSz : keyFontSz;
                ImFont* fnt = useSmallFont ? fontSmall_ : fontKey_;
                const ImVec2 tSz = fnt->CalcTextSizeA(fSz, kw - 6.0f * sc, 0.0f, displayLabel.c_str());
                draw->AddText(
                    fnt, fSz,
                    ImVec2(kMin.x + (kw - tSz.x) * 0.5f, kMin.y + (keyH - tSz.y) * 0.5f),
                    txtCol, displayLabel.c_str()
                );
            }

            // Caps/Shift active amber indicator dot
            if (isShiftOn) {
                draw->AddCircleFilled(ImVec2(kMax.x - 7.0f * sc, kMin.y + 7.0f * sc), 3.0f * sc, pal.amber);
                draw->AddCircle(ImVec2(kMax.x - 7.0f * sc, kMin.y + 7.0f * sc), 3.0f * sc, pal.ink, 12, 1.2f * sc);
            }

            curX += kw + gapX;
        }
    }
}

void MangaOsk::RenderLegendBar(const MangaPalette& pal, float winW, float topY, float barH) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float sc = dpiScale_ * std::clamp(config_.osk.scale, 0.70f, 1.30f);

    draw->AddRectFilled(ImVec2(0.0f, topY), ImVec2(winW, topY + barH), IM_COL32(14, 17, 23, 255));
    draw->AddLine(ImVec2(0.0f, topY), ImVec2(winW, topY), pal.ink, 2.0f * sc);

    struct LegendItem {
        const char* badge;
        const char* text;
        ImU32 color;
    };
    const LegendItem items[] = {
        {"A",     "TYPE",  IM_COL32(246, 245, 240, 255)},
        {"X",     "BKSP",  IM_COL32(120, 185, 255, 255)},
        {"Y",     "SPACE", pal.amber},
        {"LB",    "SHIFT", pal.amber},
        {"RB",    "LAYER", IM_COL32(246, 245, 240, 255)},
        {"LT/RT", "CARET", IM_COL32(246, 245, 240, 255)},
        {"START", "ENTER", pal.amber},
        {"B",     "CLOSE", IM_COL32(255, 110, 96, 255)}
    };

    const float fontSz = 13.5f * std::clamp(config_.osk.scale, 0.70f, 1.30f);
    float totalW = 0.0f;
    for (const auto& it : items) {
        const ImVec2 bSz = fontSmall_->CalcTextSizeA(fontSz, 100.0f * sc, 0.0f, it.badge);
        const ImVec2 tSz = fontSmall_->CalcTextSizeA(fontSz, 100.0f * sc, 0.0f, it.text);
        totalW += bSz.x + 12.0f * sc + tSz.x + 18.0f * sc;
    }

    float curX = std::max(14.0f * sc, (winW - totalW) * 0.5f);
    const float pillH = 20.0f * sc;
    const float pillY = topY + (barH - pillH) * 0.5f;

    for (const auto& it : items) {
        const ImVec2 bSz = fontSmall_->CalcTextSizeA(fontSz, 100.0f * sc, 0.0f, it.badge);
        const ImVec2 tSz = fontSmall_->CalcTextSizeA(fontSz, 100.0f * sc, 0.0f, it.text);
        const float pillW = std::max(pillH, bSz.x + 10.0f * sc);

        draw->AddRect(
            ImVec2(curX, pillY),
            ImVec2(curX + pillW, pillY + pillH),
            it.color, 4.0f * sc, 0, 1.6f * sc
        );
        draw->AddText(
            fontSmall_, fontSz,
            ImVec2(curX + (pillW - bSz.x) * 0.5f, pillY + (pillH - bSz.y) * 0.5f),
            it.color, it.badge
        );
        draw->AddText(
            fontSmall_, fontSz,
            ImVec2(curX + pillW + 5.0f * sc, pillY + (pillH - tSz.y) * 0.5f),
            it.color, it.text
        );
        curX += pillW + tSz.x + 20.0f * sc;
    }
}

LRESULT CALLBACK MangaOsk::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    MangaOsk* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<MangaOsk*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<MangaOsk*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT MangaOsk::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_MOUSEACTIVATE) {
        return MA_NOACTIVATE;
    }

    if (imguiInitialized_ && imguiCtx_ != nullptr) {
        ImGui::SetCurrentContext(imguiCtx_);
        if (ImGui_ImplWin32_WndProcHandler(hwnd_, msg, wParam, lParam)) {
            return TRUE;
        }
    }

    switch (msg) {
        case WM_SIZE:
            if (d3dDevice_ != nullptr && wParam != SIZE_MINIMIZED) {
                CleanupRenderTarget();
                swapChain_->ResizeBuffers(0, static_cast<UINT>(LOWORD(lParam)), static_cast<UINT>(HIWORD(lParam)), DXGI_FORMAT_UNKNOWN, 0);
                CreateRenderTarget();
            }
            return 0;

        case WM_CLOSE:
            Hide();
            return 0;

        case WM_DESTROY:
            return 0;

        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}

bool MangaOsk::CreateDeviceD3D() {
    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel{};
    constexpr D3D_FEATURE_LEVEL featureLevelArray[2] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, createDeviceFlags,
        featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
        &swapChain_, &d3dDevice_, &featureLevel, &d3dContext_
    );
    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, createDeviceFlags,
            featureLevelArray, 2, D3D11_SDK_VERSION, &sd,
            &swapChain_, &d3dDevice_, &featureLevel, &d3dContext_
        );
    }
    if (FAILED(res)) {
        return false;
    }

    CreateRenderTarget();
    halftoneSRV_ = CreateHalftoneSRV(d3dDevice_);
    return true;
}

void MangaOsk::CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (halftoneSRV_ != nullptr) {
        halftoneSRV_->Release();
        halftoneSRV_ = nullptr;
    }
    if (swapChain_ != nullptr) {
        swapChain_->Release();
        swapChain_ = nullptr;
    }
    if (d3dContext_ != nullptr) {
        d3dContext_->Release();
        d3dContext_ = nullptr;
    }
    if (d3dDevice_ != nullptr) {
        d3dDevice_->Release();
        d3dDevice_ = nullptr;
    }
}

void MangaOsk::CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer = nullptr;
    if (SUCCEEDED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer))) && pBackBuffer != nullptr) {
        d3dDevice_->CreateRenderTargetView(pBackBuffer, nullptr, &mainRenderTargetView_);
        pBackBuffer->Release();
    }
}

void MangaOsk::CleanupRenderTarget() {
    if (mainRenderTargetView_ != nullptr) {
        mainRenderTargetView_->Release();
        mainRenderTargetView_ = nullptr;
    }
}
