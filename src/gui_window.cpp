#include "gui_window.h"
#include "resource.h"
#include "win_utils.h"

#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <dwmapi.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace {
std::string WideToUtf8(const std::wstring& wide) {
    if (wide.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), out.data(), len, nullptr, nullptr);
    return out;
}

bool IsModifierVk(WPARAM vk) noexcept {
    return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT ||
           vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ||
           vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU ||
           vk == VK_LWIN || vk == VK_RWIN;
}

float LerpF(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

std::string FormatShortAction(const ActionBinding& b) {
    switch (b.kind) {
        case BindingKind::Disabled:       return "DISABLED";
        case BindingKind::MouseLeft:      return "L-CLICK";
        case BindingKind::MouseRight:     return "R-CLICK";
        case BindingKind::MouseMiddle:    return "M-CLICK";
        case BindingKind::MouseX1:        return "MOUSE BACK";
        case BindingKind::MouseX2:        return "MOUSE FWD";
        case BindingKind::ScrollUp:       return "SCROLL UP";
        case BindingKind::ScrollDown:     return "SCROLL DN";
        case BindingKind::SniperMode:     return "SNIPER";
        case BindingKind::ShiftLayer:     return "SHIFT LAYER";
        case BindingKind::KeyCombo:       return win_utils::FormatKeyCombo(b.vk, b.modifiers);
        case BindingKind::MediaPlayPause: return "PLAY/PAUSE";
        case BindingKind::MediaNext:      return "NEXT TRACK";
        case BindingKind::MediaPrev:      return "PREV TRACK";
        case BindingKind::VolumeUp:       return "VOL +";
        case BindingKind::VolumeDown:     return "VOL -";
        case BindingKind::VolumeMute:     return "MUTE";
        case BindingKind::OpenStartMenu:  return "START MENU";
        default:                          return "--";
    }
}

std::filesystem::path FindExistingFont(const std::vector<std::filesystem::path>& candidates) {
    for (const auto& p : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec)) {
            return p;
        }
    }
    return {};
}
}  // namespace

GuiWindow::GuiWindow(HINSTANCE instance, InputHandler& inputHandler, VicariusConfig& config)
    : instance_(instance), inputHandler_(inputHandler), config_(config) {
    masterPillAnim_ = inputHandler_.IsPaused() ? 0.0f : 1.0f;
    modePillAnim_ = (inputHandler_.GetMode() == AppMode::Game) ? 1.0f : 0.0f;
    minTrayPillAnim_ = config_.startMinimizedToTray ? 1.0f : 0.0f;
    scanCodePillAnim_ = config_.useHardwareScanCodes ? 1.0f : 0.0f;
    themePillAnim_ = config_.darkMangaTheme ? 1.0f : 0.0f;
    oskAutoClosePillAnim_ = config_.osk.autoCloseOnEnter ? 1.0f : 0.0f;
}

GuiWindow::~GuiWindow() {
    if (configDirty_) {
        SaveConfigToIni(config_);
        configDirty_ = false;
    }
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

bool GuiWindow::Initialize() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.style = CS_CLASSDC | CS_DBLCLKS;
    wc.lpfnWndProc = &GuiWindow::WindowProc;
    wc.hInstance = instance_;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hIconSm = static_cast<HICON>(LoadImageW(
        instance_,
        MAKEINTRESOURCEW(IDI_APP_ICON),
        IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON),
        GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR
    ));
    wc.lpszClassName = kWindowClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    const DWORD style = WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;

    hwnd_ = CreateWindowExW(
        0,
        kWindowClassName,
        L"VICARIUS // MANGA CONTROLLER CONSOLE",
        style,
        CW_USEDEFAULT, CW_USEDEFAULT, kBaseWidth, kBaseHeight,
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

    const int winW = static_cast<int>(std::lround(kBaseWidth * dpiScale_));
    const int winH = static_cast<int>(std::lround(kBaseHeight * dpiScale_));
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);
    SetWindowPos(
        hwnd_,
        nullptr,
        std::max(0, (screenW - winW) / 2),
        std::max(0, (screenH - winH) / 2),
        winW,
        winH,
        SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED
    );

    // Subtle DWM shadow around borderless window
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

    if (!ImGui_ImplWin32_Init(hwnd_)) {
        return false;
    }
    if (!ImGui_ImplDX11_Init(d3dDevice_, d3dContext_)) {
        ImGui_ImplWin32_Shutdown();
        return false;
    }

    runAtStartup_ = win_utils::IsRunAtStartupEnabled();
    startupPillAnim_ = runAtStartup_ ? 1.0f : 0.0f;
    isAdmin_ = win_utils::IsRunningAsAdministrator();
    exePathUtf8_ = WideToUtf8(win_utils::GetExecutablePath());
    iniPathUtf8_ = WideToUtf8(GetIniFilePath().wstring());

    imguiInitialized_ = true;
    visible_ = false;
    return true;
}

void GuiWindow::LoadFonts() {
    ImGuiIO& io = ImGui::GetIO();

    auto loadEmbeddedFont = [&io](int resourceId, float pixelSize, const ImFontConfig& baseCfg) -> ImFont* {
        const HMODULE module = GetModuleHandleW(nullptr);
        HRSRC res = FindResourceW(module, MAKEINTRESOURCEW(resourceId), RT_RCDATA);
        if (res == nullptr) {
            return nullptr;
        }
        HGLOBAL handle = LoadResource(module, res);
        if (handle == nullptr) {
            return nullptr;
        }
        void* data = LockResource(handle);
        const DWORD size = SizeofResource(module, res);
        if (data == nullptr || size == 0) {
            return nullptr;
        }
        ImFontConfig cfg = baseCfg;
        cfg.FontDataOwnedByAtlas = false;
        return io.Fonts->AddFontFromMemoryTTF(data, static_cast<int>(size), pixelSize, &cfg);
    };

    const std::filesystem::path exeDir = std::filesystem::path(win_utils::GetExecutablePath()).parent_path();
    const std::filesystem::path regPath = FindExistingFont({
        std::filesystem::path("assets/fonts/Agdasima-Regular.ttf"),
        exeDir / "assets/fonts/Agdasima-Regular.ttf",
        std::filesystem::path(R"(C:\Windows\Fonts\AGENCYR.TTF)"),
        std::filesystem::path(R"(C:\Windows\Fonts\bahnschrift.ttf)"),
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

    // 1. Try embedded Agdasima RCDATA resources first.
    fontMasthead_ = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 38.0f * dpiScale_, cfg);
    fontTitle_    = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 24.0f * dpiScale_, cfg);
    fontNav_      = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 20.0f * dpiScale_, cfg);
    fontLabel_    = loadEmbeddedFont(IDR_FONT_AGDASIMA_BOLD, 14.0f * dpiScale_, cfg);
    fontCard_     = loadEmbeddedFont(IDR_FONT_AGDASIMA_REG,  20.0f * dpiScale_, cfg);

    // 2-3. Disk & system font fallbacks if any embedded weight failed to load.
    if ((fontMasthead_ == nullptr || fontTitle_ == nullptr || fontNav_ == nullptr || fontLabel_ == nullptr) && !effectiveBold.empty()) {
        const std::string boldUtf8 = effectiveBold.string();
        if (fontMasthead_ == nullptr) fontMasthead_ = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 38.0f * dpiScale_, &cfg);
        if (fontTitle_ == nullptr)    fontTitle_    = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 24.0f * dpiScale_, &cfg);
        if (fontNav_ == nullptr)      fontNav_      = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 20.0f * dpiScale_, &cfg);
        if (fontLabel_ == nullptr)    fontLabel_    = io.Fonts->AddFontFromFileTTF(boldUtf8.c_str(), 14.0f * dpiScale_, &cfg);
    }

    if (fontCard_ == nullptr && !regPath.empty()) {
        const std::string regUtf8 = regPath.string();
        fontCard_ = io.Fonts->AddFontFromFileTTF(regUtf8.c_str(), 20.0f * dpiScale_, &cfg);
    }

    if (fontCard_ == nullptr) {
        fontCard_ = io.Fonts->AddFontDefault();
    }
    if (fontMasthead_ == nullptr) fontMasthead_ = fontCard_;
    if (fontTitle_ == nullptr)    fontTitle_ = fontCard_;
    if (fontNav_ == nullptr)      fontNav_ = fontCard_;
    if (fontLabel_ == nullptr)    fontLabel_ = fontCard_;

    io.FontDefault = fontCard_;
}

void GuiWindow::ApplyMangaStyle() {
    if (imguiCtx_ != nullptr) {
        ImGui::SetCurrentContext(imguiCtx_);
    }
    const MangaPalette pal = GetMangaPalette(config_.darkMangaTheme);
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle{};

    style.WindowRounding = 0.0f;
    style.ChildRounding = 0.0f;
    style.FrameRounding = 0.0f;
    style.PopupRounding = 0.0f;
    style.ScrollbarRounding = 0.0f;
    style.GrabRounding = 0.0f;

    style.WindowBorderSize = 0.0f;
    style.ChildBorderSize = 0.0f;
    style.FrameBorderSize = 2.0f;
    style.PopupBorderSize = 2.0f;

    style.WindowPadding = ImVec2(0.0f, 0.0f);
    style.FramePadding = ImVec2(8.0f, 5.0f);
    style.ItemSpacing = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize = 10.0f;
    style.ScaleAllSizes(dpiScale_);

    auto toVec4 = [](ImU32 c) {
        return ImGui::ColorConvertU32ToFloat4(c);
    };

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = toVec4(pal.ink);
    colors[ImGuiCol_TextDisabled] = toVec4(pal.muted);
    colors[ImGuiCol_WindowBg] = toVec4(pal.paper);
    colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_PopupBg] = toVec4(pal.card);
    colors[ImGuiCol_Border] = toVec4(pal.ink);
    colors[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);

    colors[ImGuiCol_FrameBg] = toVec4(pal.card);
    colors[ImGuiCol_FrameBgHovered] = toVec4(pal.amberSoft);
    colors[ImGuiCol_FrameBgActive] = toVec4(pal.amber);

    colors[ImGuiCol_Button] = toVec4(pal.card);
    colors[ImGuiCol_ButtonHovered] = toVec4(pal.amberSoft);
    colors[ImGuiCol_ButtonActive] = toVec4(pal.amber);

    colors[ImGuiCol_Header] = toVec4(pal.amberSoft);
    colors[ImGuiCol_HeaderHovered] = toVec4(pal.amber);
    colors[ImGuiCol_HeaderActive] = toVec4(pal.amber);

    colors[ImGuiCol_ScrollbarBg] = toVec4(pal.paper);
    colors[ImGuiCol_ScrollbarGrab] = toVec4(pal.ink);
    colors[ImGuiCol_ScrollbarGrabHovered] = toVec4(pal.amber);
    colors[ImGuiCol_ScrollbarGrabActive] = toVec4(pal.amber);

    colors[ImGuiCol_TableHeaderBg] = toVec4(pal.cardAlt);
    colors[ImGuiCol_TableBorderLight] = toVec4(pal.gridLine);
    colors[ImGuiCol_TableBorderStrong] = toVec4(pal.ink);
    colors[ImGuiCol_TableRowBg] = toVec4(pal.card);
    colors[ImGuiCol_TableRowBgAlt] = toVec4(pal.paper);
}

void GuiWindow::Show() {
    if (hwnd_ == nullptr) return;
    runAtStartup_ = win_utils::IsRunAtStartupEnabled();
    visible_ = true;
    ShowWindow(hwnd_, SW_SHOW);
    if (IsIconic(hwnd_)) {
        ShowWindow(hwnd_, SW_RESTORE);
    }
    SetForegroundWindow(hwnd_);
}

void GuiWindow::ClearCapture() noexcept {
    captureTarget_ = CaptureTarget::None;
    captureSlot_ = -1;
}

void GuiWindow::Hide() {
    if (hwnd_ == nullptr) return;
    visible_ = false;
    ClearCapture();
    recordingChordIdx_ = -1;
    inputHandler_.SetSuppressChords(false);
    ShowWindow(hwnd_, SW_HIDE);
}

void GuiWindow::Render() {
    if (!visible_ || !imguiInitialized_ || hwnd_ == nullptr || IsIconic(hwnd_)) {
        return;
    }

    ImGui::SetCurrentContext(imguiCtx_);
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    if (captureTarget_ == CaptureTarget::None &&
        recordingChordIdx_ < 0 &&
        ImGui::IsKeyPressed(ImGuiKey_Escape) &&
        !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
        Hide();
    }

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

void GuiWindow::RenderUI() {
    const ImGuiIO& io = ImGui::GetIO();
    const MangaPalette pal = GetMangaPalette(config_.darkMangaTheme);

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

    ImGui::Begin("VicariusMangaRoot", nullptr, rootFlags);

    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;
    const float borderW = 3.0f * dpiScale_;

    // Header strip slightly tilted upward from left to right (matches reference image)
    const float headerYLeft = 58.0f * dpiScale_;
    const float headerYRight = 46.0f * dpiScale_;

    // Left dark-ink sidebar slanted inward from top to bottom
    const float sidebarTopW = 212.0f * dpiScale_;
    const float sidebarBotW = 174.0f * dpiScale_;

    ImDrawList* bgDraw = ImGui::GetWindowDrawList();
    bgDraw->AddRectFilled(ImVec2(0, 0), ImVec2(winW, winH), pal.paper);

    RenderTitlebar(pal, headerYLeft, headerYRight);
    RenderSidebar(pal, headerYLeft, headerYRight, sidebarTopW, sidebarBotW);

    bool configChanged = false;
    switch (activeTab_) {
        case NavTab::Overview:
            RenderOverviewTab(pal, sidebarTopW, sidebarBotW, headerYLeft, headerYRight, configChanged);
            break;
        case NavTab::Keymap:
            RenderKeymapTab(pal, sidebarTopW, sidebarBotW, headerYLeft, headerYRight, configChanged);
            break;
        case NavTab::Calibrate:
            RenderCalibrateTab(pal, sidebarTopW, sidebarBotW, headerYLeft, headerYRight, configChanged);
            break;
        case NavTab::System:
            RenderSystemTab(pal, sidebarTopW, sidebarBotW, headerYLeft, headerYRight, configChanged);
            break;
    }

    // Crisp 3px outer jet-black ink border
    bgDraw->AddRect(
        ImVec2(borderW * 0.5f, borderW * 0.5f),
        ImVec2(winW - borderW * 0.5f, winH - borderW * 0.5f),
        pal.ink,
        0.0f,
        0,
        borderW
    );

    if (configChanged) {
        SanitizeConfig(config_);
        inputHandler_.SetConfig(config_);
        configDirty_ = true;
        lastConfigEditTime_ = std::chrono::steady_clock::now();
    }

    if (configDirty_) {
        const auto now = std::chrono::steady_clock::now();
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastConfigEditTime_).count();
        const bool released = !ImGui::IsMouseDown(ImGuiMouseButton_Left);
        if ((released && !ImGui::IsAnyItemActive()) || (released && elapsedMs >= 300)) {
            SaveConfigToIni(config_);
            configDirty_ = false;
        }
    }

    ImGui::End();
}

void GuiWindow::RenderTitlebar(const MangaPalette& pal, float headerYLeft, float headerYRight) {
    const ImGuiIO& io = ImGui::GetIO();
    const float winW = io.DisplaySize.x;
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Wordmark on the left: VICARIUS (Agency FB Bold 38px)
    const float titleX = 22.0f * dpiScale_;
    const float titleY = 8.0f * dpiScale_;
    draw->AddText(fontMasthead_, fontMasthead_->FontSize, ImVec2(titleX, titleY), pal.ink, "VICARIUS");

    // Three square warm-amber buttons on the top-right
    const float btnSize = 26.0f * dpiScale_;
    const float btnGap = 6.0f * dpiScale_;
    const float btnY = 10.0f * dpiScale_;
    const float rightPad = 14.0f * dpiScale_;

    const float closeX = winW - rightPad - btnSize;
    const float maxX   = closeX - btnGap - btnSize;
    const float minX   = maxX - btnGap - btnSize;

    auto drawWinBtn = [&](const char* id, float x, int kind) -> bool {
        const ImVec2 p0(x, btnY);
        const ImVec2 p1(x + btnSize, btnY + btnSize);
        ImGui::SetCursorScreenPos(p0);
        ImGui::InvisibleButton(id, ImVec2(btnSize, btnSize));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);

        const ImU32 fill = hovered ? IM_COL32(255, 200, 64, 255) : pal.amber;
        draw->AddRectFilled(p0, p1, fill);
        draw->AddRect(p0, p1, pal.ink, 0.0f, 0, 2.0f * dpiScale_);

        const float cx = x + btnSize * 0.5f;
        const float cy = btnY + btnSize * 0.5f;
        const float r = btnSize * 0.24f;
        const float stroke = 2.0f * dpiScale_;

        if (kind == 0) {  // Minimize "_"
            draw->AddLine(ImVec2(cx - r, cy + r * 0.65f), ImVec2(cx + r, cy + r * 0.65f), pal.ink, stroke);
        } else if (kind == 1) {  // Maximize/Restore arrow
            draw->AddRect(ImVec2(cx - r, cy - r), ImVec2(cx + r, cy + r), pal.ink, 0.0f, 0, stroke * 0.85f);
            draw->AddLine(ImVec2(cx - r * 0.5f, cy + r * 0.5f), ImVec2(cx + r * 0.6f, cy - r * 0.6f), pal.ink, stroke * 0.85f);
            DrawArrowhead(draw, ImVec2(cx + r * 0.75f, cy - r * 0.75f), ImVec2(0.707f, -0.707f), 5.0f * dpiScale_, pal.ink);
        } else {  // Close "X" (Hide to System Tray)
            draw->AddLine(ImVec2(cx - r, cy - r), ImVec2(cx + r, cy + r), pal.ink, stroke);
            draw->AddLine(ImVec2(cx + r, cy - r), ImVec2(cx - r, cy + r), pal.ink, stroke);
        }
        return clicked;
    };

    if (drawWinBtn("##WinMin", minX, 0)) {
        ShowWindow(hwnd_, SW_MINIMIZE);
    }
    if (drawWinBtn("##WinMax", maxX, 1)) {
        ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
    }
    if (drawWinBtn("##WinClose", closeX, 2)) {
        Hide();
    }

    // Draggable header strip (excluding the 3 buttons)
    ImGui::SetCursorScreenPos(ImVec2(0.0f, 0.0f));
    ImGui::InvisibleButton("##TitleDragArea", ImVec2(minX - 10.0f * dpiScale_, headerYLeft));
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
        ReleaseCapture();
        SendMessageW(hwnd_, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }
    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
    }

    // Slightly tilted full-width black ink divider (3px thick)
    draw->AddLine(ImVec2(0.0f, headerYLeft), ImVec2(winW, headerYRight), pal.ink, 3.0f * dpiScale_);
}

void GuiWindow::RenderSidebar(
    const MangaPalette& pal,
    float headerYLeft,
    float headerYRight,
    float sidebarTopW,
    float sidebarBotW
) {
    const ImGuiIO& io = ImGui::GetIO();
    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;

    const float topRightY = LerpF(headerYLeft, headerYRight, sidebarTopW / std::max(1.0f, winW));
    const MangaQuad sideQuad{
        ImVec2(0.0f, headerYLeft),
        ImVec2(sidebarTopW, topRightY),
        ImVec2(sidebarBotW, winH),
        ImVec2(0.0f, winH)
    };

    ImDrawList* draw = ImGui::GetWindowDrawList();
    DrawMangaPanel(draw, sideQuad, pal.sidebar, pal.ink, 3.0f * dpiScale_);

    const float padX = 16.0f * dpiScale_;
    const float topY = headerYLeft + 16.0f * dpiScale_;

    // Top Block: Controller Icon Box + Status + Master Active/Paused Pill
    const bool connected = inputHandler_.IsControllerConnected();
    const float iconSize = 54.0f * dpiScale_;
    DrawControllerIconBox(draw, ImVec2(padX, topY), iconSize, connected, fontLabel_, pal, dpiScale_);

    const float statusX = padX + iconSize + 12.0f * dpiScale_;
    const char* statusStr = connected ? "CONNECTED" : "OFFLINE";
    const ImU32 statusCol = connected ? pal.emerald : pal.danger;
    draw->AddText(fontLabel_, fontLabel_->FontSize, ImVec2(statusX, topY + 1.0f * dpiScale_), statusCol, statusStr);

    // Master Active / Paused pill switch
    const bool active = !inputHandler_.IsPaused();
    const ImVec2 masterPos(statusX, topY + 20.0f * dpiScale_);
    const ImVec2 masterSize(48.0f * dpiScale_, 22.0f * dpiScale_);
    if (DrawMangaTogglePill(
            "##MasterActivePill",
            masterPos,
            masterSize,
            active,
            masterPillAnim_,
            IM_COL32(80, 28, 28, 255),
            pal.amber,
            pal.sidebarText,
            pal.ink,
            dpiScale_
        )) {
        inputHandler_.TogglePaused();
    }
    draw->AddText(
        fontLabel_,
        fontLabel_->FontSize,
        ImVec2(masterPos.x + masterSize.x + 8.0f * dpiScale_, masterPos.y + 3.0f * dpiScale_),
        active ? pal.sidebarText : pal.danger,
        active ? "ACTIVE" : "PAUSED"
    );

    // Device name + battery / WIRED telemetry badge under icon box
    const std::string gpName = inputHandler_.GetConnectedGamepadName();
    const bool gpConnected = inputHandler_.IsControllerConnected();
    const BatteryStatus batStatus = inputHandler_.GetBatteryStatus();
    const float devRowY = topY + iconSize * 0.72f + 8.0f * dpiScale_;
    const float rightLimitX = sidebarTopW - 14.0f * dpiScale_;
    float badgeReserveW = 0.0f;
    if (gpConnected) {
        if (batStatus.state == BatteryState::Charging || batStatus.state == BatteryState::Charged) {
            badgeReserveW = 84.0f * dpiScale_;
        } else if (batStatus.state == BatteryState::DongleOrWired) {
            badgeReserveW = 76.0f * dpiScale_;
        } else if (batStatus.state == BatteryState::OnBattery || batStatus.state == BatteryState::Wired) {
            badgeReserveW = 64.0f * dpiScale_;
        } else {
            badgeReserveW = 42.0f * dpiScale_;
        }
    }
    const float nameClipMaxX = rightLimitX - (gpConnected ? (badgeReserveW + 4.0f * dpiScale_) : 0.0f);

    draw->PushClipRect(ImVec2(padX, devRowY - 2.0f * dpiScale_), ImVec2(nameClipMaxX, topY + iconSize + 24.0f * dpiScale_), true);
    draw->AddText(
        fontLabel_,
        fontLabel_->FontSize,
        ImVec2(padX, devRowY),
        pal.sidebarMuted,
        gpName.c_str()
    );
    draw->PopClipRect();

    if (gpConnected) {
        const ImVec2 nameSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 200.0f, 0.0f, gpName.c_str());
        const float badgeX = std::min(padX + nameSz.x + 8.0f * dpiScale_, rightLimitX - badgeReserveW);
        if (DrawMangaBatteryBadge(
                draw,
                ImVec2(badgeX, devRowY),
                batStatus,
                fontLabel_,
                pal,
                dpiScale_
            )) {
            inputHandler_.ForceRefreshBattery();
        }
    }

    // Navigation Tabs
    struct NavItem {
        NavTab tab;
        const char* label;
    };
    const NavItem navItems[] = {
        {NavTab::Overview,  "OVERVIEW"},
        {NavTab::Keymap,    "KEYMAP"},
        {NavTab::Calibrate, "CALIBRATE"},
        {NavTab::System,    "SYSTEM"}
    };

    const float navStartY = topY + 92.0f * dpiScale_;
    const float navRowH = 44.0f * dpiScale_;
    const float targetIndicatorY = navStartY + static_cast<int>(activeTab_) * navRowH + navRowH * 0.5f;
    if (navIndicatorY_ < 0.0f) {
        navIndicatorY_ = targetIndicatorY;
    } else {
        navIndicatorY_ = ExpSmooth(navIndicatorY_, targetIndicatorY, 18.0f, io.DeltaTime);
    }

    // Sharp warm-amber triangle pointer along left edge
    const float triH = 9.0f * dpiScale_;
    const float triW = 11.0f * dpiScale_;
    draw->AddTriangleFilled(
        ImVec2(3.0f * dpiScale_, navIndicatorY_ - triH),
        ImVec2(3.0f * dpiScale_, navIndicatorY_ + triH),
        ImVec2(3.0f * dpiScale_ + triW, navIndicatorY_),
        pal.amber
    );

    for (int i = 0; i < 4; ++i) {
        const float rowY = navStartY + static_cast<float>(i) * navRowH;
        const bool selected = (activeTab_ == navItems[i].tab);

        ImGui::SetCursorScreenPos(ImVec2(padX, rowY));
        char btnId[32];
        std::snprintf(btnId, sizeof(btnId), "##Nav_%d", i);
        ImGui::InvisibleButton(btnId, ImVec2(sidebarBotW - padX * 1.4f, navRowH));
        const bool hovered = ImGui::IsItemHovered();
        if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) {
            activeTab_ = navItems[i].tab;
            ClearCapture();
            recordingChordIdx_ = -1;
            inputHandler_.SetSuppressChords(false);
        }

        const ImU32 textCol = selected ? pal.amber : (hovered ? pal.sidebarText : IM_COL32(220, 222, 226, 255));
        const ImVec2 ts = fontNav_->CalcTextSizeA(fontNav_->FontSize, 200.0f, 0.0f, navItems[i].label);
        draw->AddText(
            fontNav_,
            fontNav_->FontSize,
            ImVec2(padX + 10.0f * dpiScale_, rowY + (navRowH - ts.y) * 0.5f),
            textCol,
            navItems[i].label
        );
    }

    // Bottom Block: DESKTOP / GAME pill toggle switch
    const AppMode mode = inputHandler_.GetMode();
    const bool isGame = (mode == AppMode::Game);
    const float botBlockY = winH - 72.0f * dpiScale_;

    draw->AddText(
        fontLabel_,
        fontLabel_->FontSize,
        ImVec2(padX, botBlockY),
        pal.sidebarText,
        "DESKTOP / GAME"
    );

    const ImVec2 modePillPos(padX, botBlockY + 22.0f * dpiScale_);
    const ImVec2 modePillSize(70.0f * dpiScale_, 28.0f * dpiScale_);
    if (DrawMangaTogglePill(
            "##ModeTogglePill",
            modePillPos,
            modePillSize,
            isGame,
            modePillAnim_,
            pal.amber,
            IM_COL32(0, 230, 118, 255),
            pal.sidebarText,
            pal.ink,
            dpiScale_
        )) {
        inputHandler_.ToggleMode();
    }

    draw->AddText(
        fontLabel_,
        fontLabel_->FontSize,
        ImVec2(modePillPos.x + modePillSize.x + 10.0f * dpiScale_, modePillPos.y + 6.0f * dpiScale_),
        isGame ? IM_COL32(0, 230, 118, 255) : pal.amber,
        isGame ? "GAME" : "DESKTOP"
    );
}

void GuiWindow::RenderOverviewTab(
    const MangaPalette& pal,
    float leftXTop,
    float leftXBot,
    float topYLeft,
    float topYRight,
    bool& configChanged
) {
    const ImGuiIO& io = ImGui::GetIO();
    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;
    const float gutter = 12.0f * dpiScale_;
    const float outerPad = 14.0f * dpiScale_;

    const float wsTopYLeft = LerpF(topYLeft, topYRight, (leftXTop + gutter) / winW) + gutter;
    const float wsTopYRight = topYRight + gutter;
    const float wsBotY = winH - outerPad;
    const float wsRightX = winW - outerPad;

    // Slanted vertical gutter between Stick Calibration (left) and Right Stack
    const float splitTopX = LerpF(leftXTop, wsRightX, 0.44f);
    const float splitBotX = splitTopX - 24.0f * dpiScale_;
    const float splitTopY = LerpF(topYLeft, topYRight, splitTopX / winW) + gutter;

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const AppMode curMode = inputHandler_.GetMode();
    ProfileConfig& activeProf = (curMode == AppMode::Game) ? config_.gameProfile : config_.desktopProfile;

    // Helper for crisp ink-bordered header pill/badge
    auto drawHeaderBadge = [&](const char* text, ImVec2 rightTop, ImU32 fillCol, ImU32 textCol, float minW = 0.0f) -> ImVec2 {
        const ImVec2 ts = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 200.0f, 0.0f, text);
        const float padX = 8.0f * dpiScale_;
        const float h = 22.0f * dpiScale_;
        const float w = std::max(minW, ts.x + padX * 2.0f);
        const ImVec2 p0(rightTop.x - w, rightTop.y);
        const ImVec2 p1(rightTop.x, rightTop.y + h);
        draw->AddRectFilled(p0, p1, fillCol, 4.0f * dpiScale_);
        draw->AddRect(p0, p1, pal.ink, 4.0f * dpiScale_, 0, 2.0f * dpiScale_);
        draw->AddText(fontLabel_, fontLabel_->FontSize, ImVec2(p0.x + (w - ts.x) * 0.5f, p0.y + (h - ts.y) * 0.5f), textCol, text);
        return ImVec2(w, h);
    };

    // 1. LEFT SLANTED PANEL: STICK CALIBRATION
    const MangaQuad stickQuad{
        ImVec2(leftXTop + gutter, wsTopYLeft),
        ImVec2(splitTopX - gutter * 0.5f, splitTopY),
        ImVec2(splitBotX - gutter * 0.5f, wsBotY),
        ImVec2(leftXBot + gutter, wsBotY)
    };
    DrawMangaPanel(draw, stickQuad, pal.card, pal.ink, 2.8f * dpiScale_);

    // Procedural halftone corners inside Stick Calibration panel
    {
        const ImVec2 clipMin(std::min(stickQuad.tl.x, stickQuad.bl.x) + 3.0f, stickQuad.tl.y + 3.0f);
        const ImVec2 clipMax(std::max(stickQuad.tr.x, stickQuad.br.x) - 3.0f, stickQuad.bl.y - 3.0f);
        draw->PushClipRect(clipMin, clipMax, true);
        DrawHalftoneCorner(
            draw,
            reinterpret_cast<ImTextureID>(halftoneSRV_),
            ImVec2(stickQuad.tr.x - 130.0f * dpiScale_, stickQuad.tr.y),
            ImVec2(stickQuad.tr.x, stickQuad.tr.y + 130.0f * dpiScale_),
            1,
            pal.halftone,
            8.0f * dpiScale_
        );
        DrawHalftoneCorner(
            draw,
            reinterpret_cast<ImTextureID>(halftoneSRV_),
            ImVec2(stickQuad.bl.x, stickQuad.bl.y - 130.0f * dpiScale_),
            ImVec2(stickQuad.bl.x + 150.0f * dpiScale_, stickQuad.bl.y),
            3,
            pal.halftone,
            8.0f * dpiScale_
        );
        draw->PopClipRect();
    }

    draw->AddText(
        fontTitle_,
        fontTitle_->FontSize,
        ImVec2(stickQuad.tl.x + 14.0f * dpiScale_, stickQuad.tl.y + 10.0f * dpiScale_),
        pal.ink,
        "STICK CALIBRATION"
    );

    // Sleek segmented ink pill [ L-STICK | R-STICK ] in top-right of Stick Calibration panel
    {
        const float pillW = 126.0f * dpiScale_;
        const float pillH = 24.0f * dpiScale_;
        const float pillR = pillH * 0.5f;
        const ImVec2 pillPos(stickQuad.tr.x - 12.0f * dpiScale_ - pillW, stickQuad.tr.y + 11.0f * dpiScale_);
        const ImVec2 pillMax(pillPos.x + pillW, pillPos.y + pillH);
        const float halfW = pillW * 0.5f;

        ImGui::SetCursorScreenPos(pillPos);
        ImGui::InvisibleButton("##StickInspectL", ImVec2(halfW, pillH));
        const bool hoverL = ImGui::IsItemHovered();
        if (hoverL) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) overviewInspectRightStick_ = false;

        ImGui::SetCursorScreenPos(ImVec2(pillPos.x + halfW, pillPos.y));
        ImGui::InvisibleButton("##StickInspectR", ImVec2(halfW, pillH));
        const bool hoverR = ImGui::IsItemHovered();
        if (hoverR) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) overviewInspectRightStick_ = true;

        draw->AddRectFilled(pillPos, pillMax, pal.paper, pillR);
        if (!overviewInspectRightStick_) {
            draw->AddRectFilled(pillPos, ImVec2(pillPos.x + halfW, pillMax.y), pal.amber, pillR, ImDrawFlags_RoundCornersLeft);
        } else {
            draw->AddRectFilled(ImVec2(pillPos.x + halfW, pillPos.y), pillMax, pal.amber, pillR, ImDrawFlags_RoundCornersRight);
        }
        draw->AddLine(ImVec2(pillPos.x + halfW, pillPos.y), ImVec2(pillPos.x + halfW, pillMax.y), pal.ink, 1.8f * dpiScale_);
        draw->AddRect(pillPos, pillMax, pal.ink, pillR, 0, 2.0f * dpiScale_);

        const ImVec2 lSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 100.0f, 0.0f, "L-STICK");
        const ImVec2 rSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 100.0f, 0.0f, "R-STICK");
        draw->AddText(
            fontLabel_, fontLabel_->FontSize,
            ImVec2(pillPos.x + (halfW - lSz.x) * 0.5f, pillPos.y + (pillH - lSz.y) * 0.5f),
            !overviewInspectRightStick_ ? pal.ink : pal.muted, "L-STICK"
        );
        draw->AddText(
            fontLabel_, fontLabel_->FontSize,
            ImVec2(pillPos.x + halfW + (halfW - rSz.x) * 0.5f, pillPos.y + (pillH - rSz.y) * 0.5f),
            overviewInspectRightStick_ ? pal.ink : pal.muted, "R-STICK"
        );
    }

    const float stickPanelMidX = (stickQuad.tl.x + stickQuad.tr.x + stickQuad.bl.x + stickQuad.br.x) * 0.25f;
    const float stickPanelH = wsBotY - wsTopYLeft;
    const float radarR = std::min((splitBotX - leftXTop) * 0.34f, stickPanelH * 0.255f);
    const ImVec2 radarCenter(stickPanelMidX, wsTopYLeft + stickPanelH * 0.41f);

    const float selRawX = overviewInspectRightStick_ ? inputHandler_.GetRawRightX() : inputHandler_.GetRawLeftX();
    const float selRawY = overviewInspectRightStick_ ? inputHandler_.GetRawRightY() : inputHandler_.GetRawLeftY();
    const float selCalX = overviewInspectRightStick_ ? inputHandler_.GetCalRightX() : inputHandler_.GetCalLeftX();
    const float selCalY = overviewInspectRightStick_ ? inputHandler_.GetCalRightY() : inputHandler_.GetCalLeftY();

    DrawMangaStickRadar(
        pal,
        radarCenter,
        radarR,
        selRawX,
        selRawY,
        selCalX,
        selCalY,
        true
    );

    // Arcade joystick icon + live X/Y readout + selected stick role tag + ZERO STICKS button
    const ImVec2 joyCenter(stickPanelMidX, radarCenter.y + radarR + 46.0f * dpiScale_);
    DrawArcadeJoystickIcon(draw, joyCenter, 60.0f * dpiScale_, pal, dpiScale_);

    char xyBuf[64];
    std::snprintf(xyBuf, sizeof(xyBuf), "%c( %+.2f , %+.2f )", overviewInspectRightStick_ ? 'R' : 'L', selCalX, selCalY);
    const ImVec2 xySize = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 200.0f, 0.0f, xyBuf);
    draw->AddText(
        fontLabel_,
        fontLabel_->FontSize,
        ImVec2(stickPanelMidX - xySize.x * 0.5f, joyCenter.y + 30.0f * dpiScale_),
        pal.muted,
        xyBuf
    );

    const StickConfig& selStick = overviewInspectRightStick_ ? activeProf.rightStick : activeProf.leftStick;
    const char* selRoleStr = (selStick.role == StickRole::Disabled) ? "DISABLED" : GetStickRoleShortLabel(selStick.role);
    char roleTagBuf[48];
    std::snprintf(roleTagBuf, sizeof(roleTagBuf), "%c: %s", overviewInspectRightStick_ ? 'R' : 'L', selRoleStr);
    {
        const ImVec2 rSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 200.0f, 0.0f, roleTagBuf);
        const float tagW = std::max(78.0f * dpiScale_, rSz.x + 18.0f * dpiScale_);
        const float tagH = 21.0f * dpiScale_;
        const ImVec2 t0(stickPanelMidX - tagW * 0.5f, joyCenter.y + 49.0f * dpiScale_);
        const ImVec2 t1(t0.x + tagW, t0.y + tagH);
        draw->AddRectFilled(t0, t1, pal.paper, 4.0f * dpiScale_);
        draw->AddRect(t0, t1, pal.ink, 4.0f * dpiScale_, 0, 1.8f * dpiScale_);
        draw->AddText(
            fontLabel_,
            fontLabel_->FontSize,
            ImVec2(stickPanelMidX - rSz.x * 0.5f, t0.y + (tagH - rSz.y) * 0.5f),
            pal.ink,
            roleTagBuf
        );
    }

    const float zeroBtnW = 112.0f * dpiScale_;
    const float zeroBtnH = 24.0f * dpiScale_;
    ImGui::SetCursorScreenPos(ImVec2(stickPanelMidX - zeroBtnW * 0.5f, wsBotY - zeroBtnH - 12.0f * dpiScale_));
    if (DrawMangaButton(
            "##OverviewZeroSticks",
            inputHandler_.IsZeroing() ? "SAMPLING..." : "ZERO STICKS",
            ImVec2(zeroBtnW, zeroBtnH),
            pal.amber,
            pal.ink,
            pal,
            dpiScale_
        )) {
        if (inputHandler_.IsControllerConnected() && !inputHandler_.IsZeroing()) {
            inputHandler_.StartStickZeroing();
        }
    }

    // 2. TOP-RIGHT SLANTED PANEL: RESPONSE CURVE
    const float rightLeftTopX = splitTopX + gutter * 0.5f;
    const float rightLeftBotX = splitBotX + gutter * 0.5f;
    const float midSplitYLeft = wsTopYLeft + stickPanelH * 0.52f;
    const float midSplitYRight = wsTopYLeft + stickPanelH * 0.44f;
    const float midSplitLeftX = LerpF(rightLeftTopX, rightLeftBotX, 0.48f);

    const MangaQuad curveQuad{
        ImVec2(rightLeftTopX, splitTopY),
        ImVec2(wsRightX, wsTopYRight),
        ImVec2(wsRightX, midSplitYRight - gutter * 0.5f),
        ImVec2(midSplitLeftX, midSplitYLeft - gutter * 0.5f)
    };
    DrawMangaPanel(draw, curveQuad, pal.card, pal.ink, 2.8f * dpiScale_);

    const ImVec2 curveBoundsMin(std::min(curveQuad.tl.x, curveQuad.bl.x) + 3.0f, curveQuad.tl.y + 3.0f);
    const ImVec2 curveBoundsMax(wsRightX - 3.0f, std::max(curveQuad.br.y, curveQuad.bl.y) - 3.0f);
    DrawMangaSpeedLines(draw, curveBoundsMin, curveBoundsMax, pal.ink, dpiScale_);

    // Clean inner white box behind title + telemetry badges + graph so speed-lines frame the edges cleanly
    const ImVec2 plotOuterMin(curveQuad.tl.x + 26.0f * dpiScale_, curveQuad.tl.y + 36.0f * dpiScale_);
    const ImVec2 plotOuterMax(wsRightX - 28.0f * dpiScale_, std::min(curveQuad.bl.y, curveQuad.br.y) - 16.0f * dpiScale_);
    const ImVec2 curveTitleSz = fontTitle_->CalcTextSizeA(fontTitle_->FontSize, 300.0f, 0.0f, "RESPONSE CURVE");
    draw->AddRectFilled(
        ImVec2(curveQuad.tl.x + 12.0f * dpiScale_, curveQuad.tl.y + 6.0f * dpiScale_),
        ImVec2(curveQuad.tl.x + 22.0f * dpiScale_ + curveTitleSz.x, curveQuad.tl.y + 10.0f * dpiScale_ + curveTitleSz.y),
        pal.card
    );
    draw->AddText(
        fontTitle_,
        fontTitle_->FontSize,
        ImVec2(curveQuad.tl.x + 16.0f * dpiScale_, curveQuad.tl.y + 8.0f * dpiScale_),
        pal.ink,
        "RESPONSE CURVE"
    );

    // Two crisp ink-bordered mini telemetry badges in top-right of RESPONSE CURVE
    const int activeHz = (curMode == AppMode::Game) ? config_.gamePollingHz : 125;
    const float activeCurve = (curMode == AppMode::Game && selStick.role == StickRole::MouseLook)
        ? config_.gameLookCurve
        : config_.accelCurve;
    char hzBuf[24];
    char curveBuf[24];
    std::snprintf(hzBuf, sizeof(hzBuf), "%dHZ", activeHz);
    std::snprintf(curveBuf, sizeof(curveBuf), "CURVE %.1f", activeCurve);
    {
        const float badgeTopY = curveQuad.tr.y + 8.0f * dpiScale_;
        const float badgeRightX = wsRightX - 14.0f * dpiScale_;
        const ImVec2 curveBadgeSz = drawHeaderBadge(curveBuf, ImVec2(badgeRightX, badgeTopY), pal.card, pal.ink);
        drawHeaderBadge(hzBuf, ImVec2(badgeRightX - curveBadgeSz.x - 6.0f * dpiScale_, badgeTopY), pal.card, pal.ink);
    }

    draw->AddRectFilled(
        ImVec2(plotOuterMin.x - 6.0f * dpiScale_, plotOuterMin.y - 4.0f * dpiScale_),
        ImVec2(plotOuterMax.x + 6.0f * dpiScale_, plotOuterMax.y + 4.0f * dpiScale_),
        pal.card
    );
    DrawMangaResponseCurve(pal, plotOuterMin, plotOuterMax, activeCurve, overviewInspectRightStick_);

    // 3. BOTTOM-RIGHT SLANTED PANEL: QUICK PROFILES (2x2 Hard-Shadow Manga Cards)
    const MangaQuad bindQuad{
        ImVec2(midSplitLeftX, midSplitYLeft + gutter * 0.5f),
        ImVec2(wsRightX, midSplitYRight + gutter * 0.5f),
        ImVec2(wsRightX, wsBotY),
        ImVec2(rightLeftBotX, wsBotY)
    };
    DrawMangaPanel(draw, bindQuad, pal.paper, pal.ink, 2.8f * dpiScale_);

    const float bindPanelTop = std::max(bindQuad.tl.y, bindQuad.tr.y);
    draw->AddText(
        fontTitle_,
        fontTitle_->FontSize,
        ImVec2(bindQuad.tl.x + 16.0f * dpiScale_, bindQuad.tl.y + 10.0f * dpiScale_),
        pal.ink,
        "QUICK PROFILES"
    );

    // Header Quick Action Pills (Top-Right of QUICK PROFILES header)
    swapSticksFlashAnim_ = ExpSmooth(swapSticksFlashAnim_, 0.0f, 5.0f, io.DeltaTime);
    {
        const float pillH = 22.0f * dpiScale_;
        const float pillY = bindQuad.tr.y + 10.0f * dpiScale_;
        const float rightEdge = wsRightX - 16.0f * dpiScale_;

        const char* themeLabel = config_.darkMangaTheme ? "PAPER" : "DARK INK";
        const ImVec2 themeTxtSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 120.0f, 0.0f, themeLabel);
        const float themeW = themeTxtSz.x + 18.0f * dpiScale_;
        const ImVec2 themePos(rightEdge - themeW, pillY);

        ImGui::SetCursorScreenPos(themePos);
        ImGui::InvisibleButton("##QuickThemeBtn", ImVec2(themeW, pillH));
        const bool themeHover = ImGui::IsItemHovered();
        if (themeHover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) {
            config_.darkMangaTheme = !config_.darkMangaTheme;
            ApplyMangaStyle();
            configChanged = true;
        }
        draw->AddRectFilled(themePos, ImVec2(themePos.x + themeW, themePos.y + pillH), themeHover ? pal.amberSoft : pal.card, 4.0f * dpiScale_);
        draw->AddRect(themePos, ImVec2(themePos.x + themeW, themePos.y + pillH), pal.ink, 4.0f * dpiScale_, 0, 2.0f * dpiScale_);
        draw->AddText(
            fontLabel_, fontLabel_->FontSize,
            ImVec2(themePos.x + (themeW - themeTxtSz.x) * 0.5f, themePos.y + (pillH - themeTxtSz.y) * 0.5f),
            pal.ink, themeLabel
        );

        const char* swapLabel = "SWAP STICKS";
        const ImVec2 swapTxtSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, 140.0f, 0.0f, swapLabel);
        const float swapW = swapTxtSz.x + 18.0f * dpiScale_;
        const ImVec2 swapPos(themePos.x - 8.0f * dpiScale_ - swapW, pillY);

        ImGui::SetCursorScreenPos(swapPos);
        ImGui::InvisibleButton("##QuickSwapSticksBtn", ImVec2(swapW, pillH));
        const bool swapHover = ImGui::IsItemHovered();
        if (swapHover) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemClicked()) {
            inputHandler_.ReleaseAllHeldInputs();
            activeProf.SwapSticks();
            activeProf.presetName = "CUSTOM";
            swapSticksFlashAnim_ = 1.0f;
            configChanged = true;
        }
        const ImU32 swapBg = (swapSticksFlashAnim_ > 0.15f)
            ? pal.amber
            : (swapHover ? pal.amberSoft : pal.card);
        draw->AddRectFilled(swapPos, ImVec2(swapPos.x + swapW, swapPos.y + pillH), swapBg, 4.0f * dpiScale_);
        draw->AddRect(swapPos, ImVec2(swapPos.x + swapW, swapPos.y + pillH), pal.ink, 4.0f * dpiScale_, 0, 2.0f * dpiScale_);
        draw->AddText(
            fontLabel_, fontLabel_->FontSize,
            ImVec2(swapPos.x + (swapW - swapTxtSz.x) * 0.5f, swapPos.y + (pillH - swapTxtSz.y) * 0.5f),
            pal.ink, swapLabel
        );
    }

    // Determine which Quick Profile card is currently active (-1 if Custom or other)
    int activeCardIdx = -1;
    if (curMode == AppMode::Desktop) {
        if (config_.desktopProfile.presetName == "DEFAULT") {
            activeCardIdx = 0;
        } else if (config_.desktopProfile.presetName == "MEDIA" || config_.desktopProfile.presetName == "MEDIA / COUCH") {
            activeCardIdx = 1;
        } else if (config_.desktopProfile.presetName == "SOUTHPAW") {
            activeCardIdx = 2;
        }
    } else if (curMode == AppMode::Game) {
        if (config_.gameProfile.presetName == "FPS GAME") {
            activeCardIdx = 3;
        }
    }

    struct QuickProfileDef {
        const char* title;
        const char* sublabel;
    };
    constexpr std::array<QuickProfileDef, 4> kQuickProfiles = {{
        {"DEFAULT",  "L: CURSOR \xC2\xB7 R: SCROLL"},
        {"MEDIA",    "COUCH \xC2\xB7 \xC2\xB1" "10S SKIP"},
        {"SOUTHPAW", "R: CURSOR \xC2\xB7 L: SCROLL"},
        {"FPS GAME", "L: WASD \xC2\xB7 R: LOOK"}
    }};

    const float gridLeft = std::max(bindQuad.tl.x, bindQuad.bl.x) + 16.0f * dpiScale_;
    const float gridRight = wsRightX - 18.0f * dpiScale_;
    const float gridTop = bindPanelTop + 38.0f * dpiScale_;
    const float gridBot = wsBotY - 16.0f * dpiScale_;
    const float gapX = 16.0f * dpiScale_;
    const float gapY = 14.0f * dpiScale_;
    const float cardW = (gridRight - gridLeft - gapX) * 0.5f;
    const float cardH = std::max(44.0f * dpiScale_, (gridBot - gridTop - gapY) * 0.5f);

    for (int idx = 0; idx < 4; ++idx) {
        const int row = idx / 2;
        const int col = idx % 2;
        const ImVec2 cPos(gridLeft + col * (cardW + gapX), gridTop + row * (cardH + gapY));
        char cardId[32];
        std::snprintf(cardId, sizeof(cardId), "##QuickProf_%d", idx);

        if (DrawMangaProfileCard(
                cardId,
                cPos,
                ImVec2(cardW, cardH),
                kQuickProfiles[static_cast<std::size_t>(idx)].title,
                kQuickProfiles[static_cast<std::size_t>(idx)].sublabel,
                activeCardIdx == idx,
                profileCardHoverAnim_[static_cast<std::size_t>(idx)],
                fontTitle_,
                fontLabel_,
                pal,
                dpiScale_
            )) {
            inputHandler_.ReleaseAllHeldInputs();
            if (idx == 0) {
                config_.ApplyPresetDefault();
                inputHandler_.SetMode(AppMode::Desktop);
            } else if (idx == 1) {
                config_.ApplyPresetMedia();
                inputHandler_.SetMode(AppMode::Desktop);
            } else if (idx == 2) {
                config_.ApplyPresetSouthpaw(false);
                inputHandler_.SetMode(AppMode::Desktop);
            } else {
                config_.ApplyGamePresetDefaults();
                config_.gamePollingHz = 500;
                inputHandler_.SetMode(AppMode::Game);
            }
            configChanged = true;
        }
    }
}

void GuiWindow::RenderKeymapTab(
    const MangaPalette& pal,
    float leftXTop,
    float leftXBot,
    float topYLeft,
    float topYRight,
    bool& configChanged
) {
    const ImGuiIO& io = ImGui::GetIO();
    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;
    const float gutter = 12.0f * dpiScale_;
    const float outerPad = 14.0f * dpiScale_;

    const float wsTopYLeft = LerpF(topYLeft, topYRight, (leftXTop + gutter) / winW) + gutter;
    const float wsTopYRight = topYRight + gutter;
    const float wsBotY = winH - outerPad;
    const float wsRightX = winW - outerPad;

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const MangaQuad mainQuad{
        ImVec2(leftXTop + gutter, wsTopYLeft),
        ImVec2(wsRightX, wsTopYRight),
        ImVec2(wsRightX, wsBotY),
        ImVec2(leftXBot + gutter, wsBotY)
    };
    DrawMangaPanel(draw, mainQuad, pal.paper, pal.ink, 2.8f * dpiScale_);

    const float contentLeft = std::max(leftXTop, leftXBot) + gutter + 14.0f * dpiScale_;
    const float contentTop = std::max(wsTopYLeft, wsTopYRight) + 10.0f * dpiScale_;
    const float contentW = wsRightX - contentLeft - 14.0f * dpiScale_;
    const float contentH = wsBotY - contentTop - 10.0f * dpiScale_;

    ProfileConfig& prof = editingGameKeymap_ ? config_.gameProfile : config_.desktopProfile;

    ImGui::SetCursorScreenPos(ImVec2(contentLeft, contentTop));
    ImGui::BeginChild("KeymapTopBar", ImVec2(contentW, 64.0f * dpiScale_), ImGuiChildFlags_None);
    {
        const float btnH = 25.0f * dpiScale_;
        ImGui::PushFont(fontLabel_);

        // Row 1: Profile Switcher + Quick Utilities
        if (DrawMangaButton("##KmProfDesk", "DESKTOP PROFILE", ImVec2(126.0f * dpiScale_, btnH),
                            !editingGameKeymap_ ? pal.amber : pal.card, pal.ink, pal, dpiScale_, false)) {
            editingGameKeymap_ = false;
            kmResetConfirmTimer_ = 0.0f;
            ClearCapture();
        }
        ImGui::SameLine();
        if (DrawMangaButton("##KmProfGame", "GAME PROFILE", ImVec2(114.0f * dpiScale_, btnH),
                            editingGameKeymap_ ? pal.emerald : pal.card, pal.ink, pal, dpiScale_, false)) {
            editingGameKeymap_ = true;
            kmResetConfirmTimer_ = 0.0f;
            ClearCapture();
        }
        ImGui::SameLine();
        if (DrawMangaButton("##KmSwapSticks", "SWAP STICKS", ImVec2(104.0f * dpiScale_, btnH),
                            pal.card, pal.ink, pal, dpiScale_, false)) {
            prof.SwapSticks();
            prof.presetName = "CUSTOM";
            configChanged = true;
        }
        ImGui::SameLine();
        if (DrawMangaButton("##KmSwapTrigs", "SWAP TRIGGERS", ImVec2(114.0f * dpiScale_, btnH),
                            pal.card, pal.ink, pal, dpiScale_, false)) {
            prof.SwapTriggers();
            prof.presetName = "CUSTOM";
            configChanged = true;
        }
        ImGui::SameLine();
        if (DrawMangaButton("##KmPresets", "PRESETS v", ImVec2(92.0f * dpiScale_, btnH),
                            pal.amberSoft, pal.ink, pal, dpiScale_, false)) {
            ImGui::OpenPopup("##PresetsPopup");
        }
        ImGui::SameLine();
        if (DrawMangaResetConfirmButton("##KmResetBtn", "RESET KEYMAP", "CONFIRM RESET?",
                                        ImVec2(118.0f * dpiScale_, btnH), kmResetConfirmTimer_, pal, dpiScale_)) {
            inputHandler_.ReleaseAllHeldInputs();
            ClearCapture();
            recordingChordIdx_ = -1;
            recordingChordMask_ = 0;
            inputHandler_.SetSuppressChords(false);
            if (keymapSubTab_ == KeymapSubTab::Chords) {
                config_.ResetSystemChordsDefaults();
            } else if (editingGameKeymap_) {
                config_.ApplyGamePresetDefaults();
            } else {
                config_.ApplyPresetDefault();
            }
            kmResetFlashTimer_ = 1.5f;
            configChanged = true;
        }

        if (ImGui::BeginPopup("##PresetsPopup")) {
            if (ImGui::MenuItem("Default (Desktop)")) {
                config_.ApplyPresetDefault();
                editingGameKeymap_ = false;
                configChanged = true;
            }
            if (ImGui::MenuItem("Southpaw (Active Profile)")) {
                config_.ApplyPresetSouthpaw(editingGameKeymap_);
                configChanged = true;
            }
            if (ImGui::MenuItem("Media / Couch (Desktop)")) {
                config_.ApplyPresetMedia();
                editingGameKeymap_ = false;
                configChanged = true;
            }
            if (ImGui::MenuItem("Browser (Desktop)")) {
                config_.ApplyPresetBrowser();
                editingGameKeymap_ = false;
                configChanged = true;
            }
            if (ImGui::MenuItem("FPS Game (Game Profile)")) {
                config_.ApplyGamePresetDefaults();
                editingGameKeymap_ = true;
                configChanged = true;
            }
            ImGui::EndPopup();
        }

        // Row 2: Sub-section Tabs
        if (DrawMangaButton("##SubSticks", "STICKS", ImVec2(110.0f * dpiScale_, btnH),
                            keymapSubTab_ == KeymapSubTab::Sticks ? pal.amber : pal.card, pal.ink, pal, dpiScale_, false)) {
            keymapSubTab_ = KeymapSubTab::Sticks;
            kmResetConfirmTimer_ = 0.0f;
            ClearCapture();
            recordingChordIdx_ = -1;
            inputHandler_.SetSuppressChords(false);
        }
        ImGui::SameLine();
        if (DrawMangaButton("##SubButtons", "BUTTONS & TRIGGERS", ImVec2(165.0f * dpiScale_, btnH),
                            keymapSubTab_ == KeymapSubTab::Buttons ? pal.amber : pal.card, pal.ink, pal, dpiScale_, false)) {
            keymapSubTab_ = KeymapSubTab::Buttons;
            kmResetConfirmTimer_ = 0.0f;
            ClearCapture();
            recordingChordIdx_ = -1;
            inputHandler_.SetSuppressChords(false);
        }
        ImGui::SameLine();
        if (DrawMangaButton("##SubChords", "SYSTEM CHORDS", ImVec2(140.0f * dpiScale_, btnH),
                            keymapSubTab_ == KeymapSubTab::Chords ? pal.amber : pal.card, pal.ink, pal, dpiScale_, false)) {
            keymapSubTab_ = KeymapSubTab::Chords;
            kmResetConfirmTimer_ = 0.0f;
            ClearCapture();
        }
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pal.muted), "  ACTIVE PRESET: %s", prof.presetName.c_str());

        if (kmResetFlashTimer_ > 0.0f) {
            kmResetFlashTimer_ = std::max(0.0f, kmResetFlashTimer_ - io.DeltaTime);
            ImGui::SameLine();
            const ImVec2 pillPos = ImGui::GetCursorScreenPos();
            DrawMangaStatusPill(
                ImGui::GetWindowDrawList(),
                ImVec2(pillPos.x + 8.0f * dpiScale_, pillPos.y + 2.0f * dpiScale_),
                "RESET COMPLETE",
                std::min(1.0f, kmResetFlashTimer_ / 0.35f),
                fontLabel_,
                pal,
                dpiScale_
            );
        }

        ImGui::PopFont();
    }
    ImGui::EndChild();

    const float subTop = contentTop + 66.0f * dpiScale_;
    const float subH = contentH - 66.0f * dpiScale_;

    if (keymapSubTab_ == KeymapSubTab::Sticks) {
        RenderKeymapSticks(pal, prof, contentLeft, subTop, contentW, subH, configChanged);
    } else if (keymapSubTab_ == KeymapSubTab::Buttons) {
        ImGui::SetCursorScreenPos(ImVec2(contentLeft, subTop));
        ImGui::BeginChild("KmButtonsWrap", ImVec2(contentW, subH), ImGuiChildFlags_None);
        RenderKeymapButtons(pal, prof, contentW, subH, configChanged);
        ImGui::EndChild();
    } else {
        ImGui::SetCursorScreenPos(ImVec2(contentLeft, subTop));
        ImGui::BeginChild("KmChordsWrap", ImVec2(contentW, subH), ImGuiChildFlags_None);
        RenderKeymapChords(pal, contentW, subH, configChanged);
        ImGui::EndChild();
    }
}

void GuiWindow::RenderKeymapSticks(
    const MangaPalette& pal,
    ProfileConfig& prof,
    float x,
    float y,
    float w,
    float h,
    bool& configChanged
) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float gap = 14.0f * dpiScale_;
    const float halfW = (w - gap) * 0.5f;
    const float slant = 10.0f * dpiScale_;

    for (int s = 0; s < 2; ++s) {
        const float px = x + s * (halfW + gap);
        const MangaQuad sQuad{
            ImVec2(px + (s == 0 ? 0.0f : slant), y),
            ImVec2(px + halfW - (s == 0 ? 0.0f : 0.0f), y),
            ImVec2(px + halfW - (s == 0 ? slant : 0.0f), y + h),
            ImVec2(px, y + h)
        };
        DrawMangaPanel(draw, sQuad, pal.card, pal.ink, 2.5f * dpiScale_);

        StickConfig& sc = (s == 0) ? prof.leftStick : prof.rightStick;
        const float calX = (s == 0) ? inputHandler_.GetCalLeftX() : inputHandler_.GetCalRightX();
        const float calY = (s == 0) ? inputHandler_.GetCalLeftY() : inputHandler_.GetCalRightY();

        const float innerX = px + (s == 1 ? slant + 8.0f * dpiScale_ : 12.0f * dpiScale_);
        const float innerW = halfW - slant - 20.0f * dpiScale_;

        // Mini live stick radar in top-right of panel
        const float miniR = 17.0f * dpiScale_;
        const ImVec2 miniC(px + halfW - miniR - 14.0f * dpiScale_, y + miniR + 8.0f * dpiScale_);
        draw->AddCircleFilled(miniC, miniR, pal.paper, 24);
        draw->AddCircle(miniC, miniR, pal.ink, 24, 1.8f * dpiScale_);
        draw->AddLine(ImVec2(miniC.x - miniR, miniC.y), ImVec2(miniC.x + miniR, miniC.y), pal.gridLine, 1.0f);
        draw->AddLine(ImVec2(miniC.x, miniC.y - miniR), ImVec2(miniC.x, miniC.y + miniR), pal.gridLine, 1.0f);
        draw->AddCircleFilled(ImVec2(miniC.x + calX * miniR, miniC.y + calY * miniR), 4.0f * dpiScale_, pal.amber);

        char childId[32];
        std::snprintf(childId, sizeof(childId), "##StickPane_%d", s);
        ImGui::SetCursorScreenPos(ImVec2(innerX, y + 8.0f * dpiScale_));
        ImGui::BeginChild(childId, ImVec2(innerW, h - 14.0f * dpiScale_), ImGuiChildFlags_None);
        {
            ImGui::PushFont(fontTitle_);
            ImGui::TextUnformatted(s == 0 ? "LEFT STICK" : "RIGHT STICK");
            ImGui::PopFont();

            ImGui::PushFont(fontLabel_);
            ImGui::SetNextItemWidth(innerW - 42.0f * dpiScale_);
            char roleId[32];
            std::snprintf(roleId, sizeof(roleId), "##Role_%d", s);
            if (ImGui::BeginCombo(roleId, GetStickRoleLabel(sc.role))) {
                for (std::size_t r = 0; r < static_cast<std::size_t>(StickRole::Count); ++r) {
                    const auto role = static_cast<StickRole>(r);
                    if (ImGui::Selectable(GetStickRoleLabel(role), sc.role == role)) {
                        sc.role = role;
                        prof.presetName = "CUSTOM";
                        configChanged = true;
                    }
                }
                ImGui::EndCombo();
            }

            if (ImGui::Checkbox("Invert X", &sc.invertX)) configChanged = true;
            ImGui::SameLine();
            if (ImGui::Checkbox("Invert Y", &sc.invertY)) configChanged = true;

            if (DrawMangaSliderFloat(s == 0 ? "##SensL" : "##SensR", "Sensitivity", &sc.sensitivityMultiplier, 0.20f, 3.00f, "%.2fx", pal, dpiScale_)) {
                configChanged = true;
            }

            if (sc.role == StickRole::WASD || sc.role == StickRole::ArrowKeys || sc.role == StickRole::Custom4Way) {
                if (DrawMangaSliderFloat(s == 0 ? "##ActL" : "##ActR", "Activation", &sc.activationThreshold, 0.15f, 0.75f, "%.2f", pal, dpiScale_)) {
                    configChanged = true;
                }
            }

            // Outer-Ring Binding
            if (ImGui::Checkbox("Outer-Ring Action", &sc.outerRingEnabled)) {
                if (sc.outerRingEnabled && sc.outerRingBinding.kind == BindingKind::Disabled) {
                    sc.outerRingBinding = ActionBinding{BindingKind::KeyCombo, VK_LSHIFT, ModNone, ActivationMode::Hold};
                }
                configChanged = true;
            }
            if (sc.outerRingEnabled) {
                if (DrawMangaSliderFloat(s == 0 ? "##OutRL" : "##OutRR", "Ring Thresh", &sc.outerRingThreshold, 0.70f, 0.99f, "%.2f", pal, dpiScale_)) {
                    configChanged = true;
                }
                const bool isCapOR = (captureTarget_ == CaptureTarget::StickOuterRing &&
                                      captureStickIdx_ == s &&
                                      captureGameKeymap_ == editingGameKeymap_);
                const std::string orLabel = isCapOR
                    ? "PRESS KEY... [ESC]"
                    : ("OUTER: " + FormatShortAction(sc.outerRingBinding) + " [BIND]");
                if (DrawMangaButton(s == 0 ? "##ORBindL" : "##ORBindR", orLabel.c_str(),
                                    ImVec2(innerW, 22.0f * dpiScale_), isCapOR ? pal.amber : pal.paper, pal.ink, pal, dpiScale_, false)) {
                    captureTarget_ = CaptureTarget::StickOuterRing;
                    captureStickIdx_ = s;
                    captureGameKeymap_ = editingGameKeymap_;
                }
            }

            // Custom 4-Way Direction Capture Cards
            if (sc.role == StickRole::Custom4Way) {
                ImGui::Spacing();
                static constexpr const char* kDirNames[4] = {"UP", "DOWN", "LEFT", "RIGHT"};
                const float cGap = 8.0f * dpiScale_;
                const float cW = (innerW - cGap) * 0.5f;
                const float cH = 38.0f * dpiScale_;
                const ImVec2 gridStart = ImGui::GetCursorScreenPos();

                for (int d = 0; d < 4; ++d) {
                    const int row = d / 2;
                    const int col = d % 2;
                    const ImVec2 cPos(gridStart.x + col * (cW + cGap), gridStart.y + row * (cH + cGap));
                    const bool isCapDir = (captureTarget_ == CaptureTarget::StickCustom4Way &&
                                           captureStickIdx_ == s &&
                                           captureStickDir_ == d &&
                                           captureGameKeymap_ == editingGameKeymap_);
                    char cId[32];
                    std::snprintf(cId, sizeof(cId), "##S4W_%d_%d", s, d);
                    const std::string actStr = FormatShortAction(sc.custom4Way[static_cast<std::size_t>(d)]);
                    if (DrawMangaBindingCard(
                            cId,
                            cPos,
                            ImVec2(cW, cH),
                            kDirNames[d],
                            actStr.c_str(),
                            false,
                            isCapDir,
                            stickCardHover_[static_cast<std::size_t>(s)][static_cast<std::size_t>(d)],
                            stickCardPulse_[static_cast<std::size_t>(s)][static_cast<std::size_t>(d)],
                            fontLabel_,
                            fontLabel_,
                            pal,
                            dpiScale_
                        )) {
                        captureTarget_ = CaptureTarget::StickCustom4Way;
                        captureStickIdx_ = s;
                        captureStickDir_ = d;
                        captureGameKeymap_ = editingGameKeymap_;
                    }
                }
                ImGui::Dummy(ImVec2(innerW, cH * 2.0f + cGap + 4.0f * dpiScale_));
            }
            ImGui::PopFont();
        }
        ImGui::EndChild();
    }
}

void GuiWindow::RenderKeymapButtons(
    const MangaPalette& pal,
    ProfileConfig& prof,
    float w,
    float h,
    bool& configChanged
) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const MangaQuad boxQuad{
        p0,
        ImVec2(p0.x + w, p0.y),
        ImVec2(p0.x + w, p0.y + h),
        ImVec2(p0.x, p0.y + h)
    };
    DrawMangaPanel(draw, boxQuad, pal.card, pal.ink, 2.5f * dpiScale_);

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 12.0f * dpiScale_, p0.y + 8.0f * dpiScale_));
    ImGui::BeginChild("##KmBtnInner", ImVec2(w - 24.0f * dpiScale_, h - 16.0f * dpiScale_), ImGuiChildFlags_None);
    {
        ImGui::PushFont(fontLabel_);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted("SHIFT MODIFIER:");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(135.0f * dpiScale_);
        const char* shiftPreview = (prof.shiftModifier >= 0)
            ? GetControllerInputShortLabel(static_cast<ControllerInput>(prof.shiftModifier))
            : "None";
        if (ImGui::BeginCombo("##ShiftMod", shiftPreview)) {
            if (ImGui::Selectable("None", prof.shiftModifier < 0)) {
                prof.shiftModifier = -1;
                editingShiftLayer_ = false;
                configChanged = true;
            }
            for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
                const bool sel = (prof.shiftModifier == static_cast<int>(i));
                if (ImGui::Selectable(GetControllerInputLabel(static_cast<ControllerInput>(i)), sel)) {
                    prof.shiftModifier = static_cast<int>(i);
                    configChanged = true;
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine();
        ImGui::BeginDisabled(prof.shiftModifier < 0);
        if (DrawMangaButton("##KmShiftEdit", editingShiftLayer_ ? "LAYER: SHIFT" : "LAYER: BASE",
                            ImVec2(112.0f * dpiScale_, 24.0f * dpiScale_),
                            editingShiftLayer_ ? pal.amber : pal.paper, pal.ink, pal, dpiScale_, false)) {
            editingShiftLayer_ = !editingShiftLayer_;
            ClearCapture();
        }
        ImGui::EndDisabled();
        ImGui::PopFont();

        auto& activeLayer = (editingShiftLayer_ && prof.shiftModifier >= 0)
            ? prof.shiftBindings
            : prof.primaryBindings;

        ImGui::BeginChild("##KmBtnTableScroll", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
        if (ImGui::BeginTable("MangaKeymapTable", 4, ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
            ImGui::TableSetupColumn("INPUT", ImGuiTableColumnFlags_WidthFixed, 155.0f * dpiScale_);
            ImGui::TableSetupColumn("ACTION TYPE", ImGuiTableColumnFlags_WidthFixed, 185.0f * dpiScale_);
            ImGui::TableSetupColumn("MODE", ImGuiTableColumnFlags_WidthFixed, 76.0f * dpiScale_);
            ImGui::TableSetupColumn("BINDING / KEY CAPTURE", ImGuiTableColumnFlags_WidthStretch);

            for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
                const auto input = static_cast<ControllerInput>(i);
                const bool isPressed = inputHandler_.IsInputPressed(input);
                const bool isLatched = inputHandler_.IsInputLatched(input);
                const bool isShiftModSlot = (prof.shiftModifier == static_cast<int>(i));

                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::AlignTextToFramePadding();
                ImGui::PushFont(fontLabel_);
                if (isShiftModSlot) {
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pal.amber), "%s [SHIFT]", GetControllerInputShortLabel(input));
                } else if (isPressed || isLatched) {
                    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pal.amber), "> %s%s", GetControllerInputLabel(input), isLatched ? " [L]" : "");
                } else {
                    ImGui::TextUnformatted(GetControllerInputLabel(input));
                }
                ImGui::PopFont();

                if (isShiftModSlot) {
                    ImGui::TableSetColumnIndex(1);
                    ImGui::TextDisabled("Reserved as Shift Modifier");
                    ImGui::TableSetColumnIndex(2);
                    ImGui::TextDisabled("--");
                    ImGui::TableSetColumnIndex(3);
                    ImGui::TextDisabled("--");
                    continue;
                }

                ActionBinding& binding = activeLayer[i];
                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1.0f);
                ImGui::PushFont(fontLabel_);
                char kindId[32];
                std::snprintf(kindId, sizeof(kindId), "##Kind_%zu", i);
                if (ImGui::BeginCombo(kindId, GetBindingKindLabel(binding.kind))) {
                    for (std::size_t k = 0; k < static_cast<std::size_t>(BindingKind::Count); ++k) {
                        const auto kind = static_cast<BindingKind>(k);
                        const bool selected = (binding.kind == kind);
                        if (ImGui::Selectable(GetBindingKindLabel(kind), selected)) {
                            binding.kind = kind;
                            if (kind != BindingKind::KeyCombo) {
                                binding.vk = 0;
                                binding.modifiers = ModNone;
                            }
                            prof.presetName = "CUSTOM";
                            configChanged = true;
                        }
                        if (selected) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }

                // Column 2: Activation Mode Pill (HOLD / TOGGLE / REPEAT)
                ImGui::TableSetColumnIndex(2);
                char actId[32];
                std::snprintf(actId, sizeof(actId), "##Act_%zu", i);
                const ImU32 actBg = (binding.activation == ActivationMode::Toggle)
                    ? pal.emerald
                    : ((binding.activation == ActivationMode::Repeat) ? pal.amber : pal.paper);
                if (DrawMangaButton(
                        actId,
                        GetActivationModeLabel(binding.activation),
                        ImVec2(70.0f * dpiScale_, 22.0f * dpiScale_),
                        actBg,
                        pal.ink,
                        pal,
                        dpiScale_,
                        false
                    )) {
                    const int nextAct = (static_cast<int>(binding.activation) + 1) % static_cast<int>(ActivationMode::Count);
                    binding.activation = static_cast<ActivationMode>(nextAct);
                    prof.presetName = "CUSTOM";
                    configChanged = true;
                }

                // Column 3: Click-to-capture
                ImGui::TableSetColumnIndex(3);
                const bool isCapturing = (captureTarget_ == CaptureTarget::ButtonSlot &&
                                          captureSlot_ == static_cast<int>(i) &&
                                          captureGameKeymap_ == editingGameKeymap_ &&
                                          captureShiftLayer_ == editingShiftLayer_);
                char capBtnId[32];
                std::snprintf(capBtnId, sizeof(capBtnId), "##Cap_%zu", i);
                const std::string capLabel = isCapturing
                    ? "PRESS ANY KEY OR COMBO... [ESC]"
                    : (binding.kind == BindingKind::KeyCombo
                        ? (win_utils::FormatKeyCombo(binding.vk, binding.modifiers) + "  [ CAPTURE ]")
                        : (FormatShortAction(binding) + "  [ BIND KEY ]"));
                if (DrawMangaButton(
                        capBtnId,
                        capLabel.c_str(),
                        ImVec2(ImGui::GetContentRegionAvail().x, 22.0f * dpiScale_),
                        isCapturing ? pal.amber : pal.paper,
                        pal.ink,
                        pal,
                        dpiScale_,
                        false
                    )) {
                    if (isCapturing) {
                        ClearCapture();
                    } else {
                        captureTarget_ = CaptureTarget::ButtonSlot;
                        captureSlot_ = static_cast<int>(i);
                        captureShiftLayer_ = editingShiftLayer_;
                        captureGameKeymap_ = editingGameKeymap_;
                    }
                }
                ImGui::PopFont();
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
}

void GuiWindow::RenderKeymapChords(
    const MangaPalette& pal,
    float w,
    float h,
    bool& configChanged
) {
    // Handle active controller chord recording (1-3 buttons held simultaneously, saved on release)
    if (recordingChordIdx_ >= 0) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            recordingChordIdx_ = -1;
            recordingChordMask_ = 0;
            inputHandler_.SetSuppressChords(false);
        } else {
            const std::uint32_t liveMask = inputHandler_.GetLiveButtonMask();
            if (liveMask != 0) {
                for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
                    if ((liveMask & (1u << i)) != 0) {
                        int bitCount = 0;
                        for (std::size_t b = 0; b < static_cast<std::size_t>(ControllerInput::Count); ++b) {
                            if ((recordingChordMask_ & (1u << b)) != 0) ++bitCount;
                        }
                        if (bitCount < 3) {
                            recordingChordMask_ |= (1u << i);
                        }
                    }
                }
            } else if (recordingChordMask_ != 0) {
                SystemChord* target = (recordingChordIdx_ == 0)
                    ? &config_.chordPause
                    : ((recordingChordIdx_ == 1)
                        ? &config_.chordMode
                        : ((recordingChordIdx_ == 2) ? &config_.chordSwapSticks : &config_.chordOsk));
                target->buttonMask = recordingChordMask_;
                recordingChordIdx_ = -1;
                recordingChordMask_ = 0;
                inputHandler_.SetSuppressChords(false);
                configChanged = true;
            }
        }
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const MangaQuad boxQuad{
        p0,
        ImVec2(p0.x + w, p0.y),
        ImVec2(p0.x + w, p0.y + h),
        ImVec2(p0.x, p0.y + h)
    };
    DrawMangaPanel(draw, boxQuad, pal.card, pal.ink, 2.5f * dpiScale_);

    const float padX = 18.0f * dpiScale_;
    float curY = p0.y + 16.0f * dpiScale_;
    const float rowW = w - padX * 2.0f;

    draw->AddText(fontTitle_, fontTitle_->FontSize, ImVec2(p0.x + padX, curY), pal.ink, "CUSTOMIZABLE CONTROLLER CHORDS");
    curY += 36.0f * dpiScale_;

    struct ChordItem {
        const char* title;
        const char* desc;
        SystemChord* chord;
    };
    ChordItem items[4] = {
        {"TOGGLE PAUSE / RESUME", "Default: LB + RB + START. Pauses/resumes all simulated input.", &config_.chordPause},
        {"SWITCH DESKTOP / GAME MODE", "Default: LB + RB + BACK. Switches active profile instantly.", &config_.chordMode},
        {"QUICK SWAP STICKS", "Optional: Swaps Left & Right Stick roles in the active profile.", &config_.chordSwapSticks},
        {"TOGGLE ON-SCREEN KEYBOARD", "Default: L3 + R3. Pops up the zero-focus Manga OSK over any app.", &config_.chordOsk}
    };

    const float rowH = 66.0f * dpiScale_;
    for (int idx = 0; idx < 4; ++idx) {
        const ImVec2 rMin(p0.x + padX, curY);
        const ImVec2 rMax(rMin.x + rowW, rMin.y + rowH);
        const bool isRec = (recordingChordIdx_ == idx);

        draw->AddRectFilled(rMin, rMax, isRec ? pal.amberSoft : pal.paper);
        draw->AddRect(rMin, rMax, pal.ink, 0.0f, 0, 2.2f * dpiScale_);

        draw->AddText(fontNav_, fontNav_->FontSize, ImVec2(rMin.x + 12.0f * dpiScale_, rMin.y + 8.0f * dpiScale_), pal.ink, items[idx].title);
        draw->AddText(fontLabel_, fontLabel_->FontSize, ImVec2(rMin.x + 12.0f * dpiScale_, rMin.y + 32.0f * dpiScale_), pal.muted, items[idx].desc);

        const std::string chordStr = isRec
            ? (recordingChordMask_ != 0 ? ("HOLDING: " + FormatChordDisplay(SystemChord{recordingChordMask_})) : "HOLD 1-3 BUTTONS & RELEASE...")
            : ("CHORD: " + FormatChordDisplay(*items[idx].chord));
        draw->AddText(fontLabel_, fontLabel_->FontSize, ImVec2(rMin.x + 12.0f * dpiScale_, rMin.y + 51.0f * dpiScale_), pal.ink, chordStr.c_str());

        ImGui::PushFont(fontLabel_);
        const float recW = 135.0f * dpiScale_;
        const float clrW = 75.0f * dpiScale_;
        const float bH = 28.0f * dpiScale_;
        const float bY = rMin.y + (rowH - bH) * 0.5f;

        ImGui::SetCursorScreenPos(ImVec2(rMax.x - recW - clrW - 22.0f * dpiScale_, bY));
        char recId[32];
        std::snprintf(recId, sizeof(recId), "##RecChord_%d", idx);
        if (DrawMangaButton(recId, isRec ? "CANCEL [ESC]" : "RECORD CHORD", ImVec2(recW, bH),
                            isRec ? pal.amber : pal.card, pal.ink, pal, dpiScale_, true)) {
            if (isRec) {
                recordingChordIdx_ = -1;
                recordingChordMask_ = 0;
                inputHandler_.SetSuppressChords(false);
            } else {
                recordingChordIdx_ = idx;
                recordingChordMask_ = 0;
                inputHandler_.SetSuppressChords(true);
            }
        }

        ImGui::SetCursorScreenPos(ImVec2(rMax.x - clrW - 12.0f * dpiScale_, bY));
        char clrId[32];
        std::snprintf(clrId, sizeof(clrId), "##ClrChord_%d", idx);
        if (DrawMangaButton(clrId, "CLEAR", ImVec2(clrW, bH), pal.paper, pal.ink, pal, dpiScale_, true)) {
            items[idx].chord->buttonMask = 0;
            if (isRec) {
                recordingChordIdx_ = -1;
                recordingChordMask_ = 0;
                inputHandler_.SetSuppressChords(false);
            }
            configChanged = true;
        }
        ImGui::PopFont();

        curY += rowH + 8.0f * dpiScale_;
    }
}

void GuiWindow::RenderCalibrateTab(
    const MangaPalette& pal,
    float leftXTop,
    float leftXBot,
    float topYLeft,
    float topYRight,
    bool& configChanged
) {
    const ImGuiIO& io = ImGui::GetIO();
    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;
    const float gutter = 12.0f * dpiScale_;
    const float outerPad = 14.0f * dpiScale_;

    const float wsTopYLeft = LerpF(topYLeft, topYRight, (leftXTop + gutter) / winW) + gutter;
    const float wsTopYRight = topYRight + gutter;
    const float wsBotY = winH - outerPad;
    const float wsRightX = winW - outerPad;

    const float splitTopX = LerpF(leftXTop, wsRightX, 0.45f);
    const float splitBotX = splitTopX - 20.0f * dpiScale_;
    const float splitTopY = LerpF(topYLeft, topYRight, splitTopX / winW) + gutter;

    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Left Panel: Dual Stick Radars + Trigger Hysteresis Gauges
    const MangaQuad leftQuad{
        ImVec2(leftXTop + gutter, wsTopYLeft),
        ImVec2(splitTopX - gutter * 0.5f, splitTopY),
        ImVec2(splitBotX - gutter * 0.5f, wsBotY),
        ImVec2(leftXBot + gutter, wsBotY)
    };
    DrawMangaPanel(draw, leftQuad, pal.card, pal.ink, 2.8f * dpiScale_);

    // Right Panel: Curve + Desktop & Game Tuning Sliders
    const MangaQuad rightQuad{
        ImVec2(splitTopX + gutter * 0.5f, splitTopY),
        ImVec2(wsRightX, wsTopYRight),
        ImVec2(wsRightX, wsBotY),
        ImVec2(splitBotX + gutter * 0.5f, wsBotY)
    };
    DrawMangaPanel(draw, rightQuad, pal.card, pal.ink, 2.8f * dpiScale_);

    // Populate Left Panel
    const float lPadX = std::max(leftQuad.tl.x, leftQuad.bl.x) + 14.0f * dpiScale_;
    const float lPadTop = std::max(leftQuad.tl.y, leftQuad.tr.y) + 10.0f * dpiScale_;
    const float lContentW = std::min(leftQuad.tr.x, leftQuad.br.x) - lPadX - 14.0f * dpiScale_;

    ImGui::SetCursorScreenPos(ImVec2(lPadX, lPadTop));
    ImGui::BeginChild("CalibLeftChild", ImVec2(lContentW, wsBotY - lPadTop - 10.0f * dpiScale_), ImGuiChildFlags_None);
    {
        ImGui::PushFont(fontTitle_);
        ImGui::TextUnformatted("DUAL STICK CALIBRATION");
        ImGui::PopFont();

        const bool zeroing = inputHandler_.IsZeroing();
        const float badgeSz = 18.0f * dpiScale_;
        const float btnH = 24.0f * dpiScale_;
        ImGui::PushFont(fontLabel_);
        const ImVec2 zeroRowMin = ImGui::GetCursorScreenPos();
        ImGui::BeginDisabled(zeroing || !inputHandler_.IsControllerConnected());
        if (DrawMangaButton("##CalZero", zeroing ? "SAMPLING..." : "ZERO STICKS (400ms)",
                            ImVec2(150.0f * dpiScale_, btnH), pal.amber, pal.ink, pal, dpiScale_, false)) {
            inputHandler_.StartStickZeroing();
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (DrawMangaButton("##CalReset", "RESET ZERO", ImVec2(95.0f * dpiScale_, btnH),
                            pal.paper, pal.ink, pal, dpiScale_, false)) {
            config_.ResetStickOffsets();
            configChanged = true;
        }
        ImGui::SameLine();
        const ImVec2 zeroBadgePos(ImGui::GetCursorScreenPos().x, zeroRowMin.y + (btnH - badgeSz) * 0.5f);
        ImGui::Dummy(ImVec2(badgeSz, btnH));
        const ImVec2 zeroRowMax(zeroBadgePos.x + badgeSz, zeroRowMin.y + btnH);
        const bool zeroRowHovered = ImGui::IsMouseHoveringRect(zeroRowMin, zeroRowMax, true);
        DrawMangaInfoBadge(
            zeroBadgePos,
            badgeSz,
            zeroRowHovered,
            calInfoAnim_[0],
            "Stick Drift Zeroing",
            "Saves your sticks' resting center position. Click this without touching the sticks if your cursor slowly drifts on its own.",
            fontLabel_,
            fontLabel_,
            pal,
            dpiScale_
        );
        ImGui::PopFont();

        ImGui::Spacing();
        const float radarR = std::min(68.0f * dpiScale_, (lContentW - 36.0f * dpiScale_) * 0.23f);
        const ImVec2 rBase = ImGui::GetCursorScreenPos();
        const ImVec2 lCenter(rBase.x + radarR + 10.0f * dpiScale_, rBase.y + radarR + 6.0f * dpiScale_);
        const ImVec2 rCenter(rBase.x + lContentW - radarR - 10.0f * dpiScale_, rBase.y + radarR + 6.0f * dpiScale_);

        DrawMangaStickRadar(pal, lCenter, radarR, inputHandler_.GetRawLeftX(), inputHandler_.GetRawLeftY(),
                            inputHandler_.GetCalLeftX(), inputHandler_.GetCalLeftY(), false);
        DrawMangaStickRadar(pal, rCenter, radarR, inputHandler_.GetRawRightX(), inputHandler_.GetRawRightY(),
                            inputHandler_.GetCalRightX(), inputHandler_.GetCalRightY(), false);
        ImGui::Dummy(ImVec2(lContentW, radarR * 2.0f + 16.0f * dpiScale_));

        ImGui::PushFont(fontLabel_);
        ImGui::Text("L(%+.3f,%+.3f)  R(%+.3f,%+.3f)", config_.leftOffsetX, config_.leftOffsetY,
                    config_.rightOffsetX, config_.rightOffsetY);

        ImGui::Spacing();
        ImGui::PushFont(fontTitle_);
        ImGui::TextUnformatted("TRIGGER HYSTERESIS");
        ImGui::PopFont();

        DrawMangaTriggerGauge(pal, "LT", inputHandler_.GetLeftTriggerValue(), lContentW);
        DrawMangaTriggerGauge(pal, "RT", inputHandler_.GetRightTriggerValue(), lContentW);

        ImGui::Spacing();
        const float leftLabelColW = 112.0f * dpiScale_;
        float pressPct = config_.triggerPressThreshold * 100.0f;
        if (DrawMangaCalibrationSlider(
                "##TrigPress", "Trigger Press", &pressPct, 10.0f, 85.0f, "%.0f%%",
                "Trigger Press Threshold",
                "How far you must pull LT or RT before a click registers. Lower = hair-trigger response; higher = prevents accidental clicks.",
                calInfoAnim_[1], leftLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) {
            config_.triggerPressThreshold = std::clamp(pressPct / 100.0f, 0.10f, 0.85f);
            configChanged = true;
        }
        float hystPct = config_.triggerHysteresis * 100.0f;
        if (DrawMangaCalibrationSlider(
                "##TrigHyst", "Hysteresis", &hystPct, 2.0f, 15.0f, "%.0f%%",
                "Trigger Release Hysteresis",
                "Adds a small buffer below the press point before releasing the click, preventing rapid double-clicks when holding a trigger near the edge.",
                calInfoAnim_[2], leftLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) {
            config_.triggerHysteresis = std::clamp(hystPct / 100.0f, 0.02f, 0.15f);
            configChanged = true;
        }
        ImGui::PopFont();
    }
    ImGui::EndChild();

    // Populate Right Panel
    const float rPadX = std::max(rightQuad.tl.x, rightQuad.bl.x) + 14.0f * dpiScale_;
    const float rPadTop = std::max(rightQuad.tl.y, rightQuad.tr.y) + 10.0f * dpiScale_;
    const float rContentW = wsRightX - rPadX - 14.0f * dpiScale_;

    ImGui::SetCursorScreenPos(ImVec2(rPadX, rPadTop));
    ImGui::BeginChild("CalibRightChild", ImVec2(rContentW, wsBotY - rPadTop - 10.0f * dpiScale_), ImGuiChildFlags_None);
    {
        const float headerStartY = ImGui::GetCursorPosY();
        ImGui::PushFont(fontTitle_);
        ImGui::TextUnformatted("RESPONSE & GAME TUNING");
        ImGui::PopFont();

        ImGui::PushFont(fontLabel_);
        const float resetBtnW = 136.0f * dpiScale_;
        const float resetBtnH = 22.0f * dpiScale_;
        ImGui::SetCursorPos(ImVec2(rContentW - resetBtnW, headerStartY + 1.0f * dpiScale_));
        if (DrawMangaResetConfirmButton("##CalResetAll", "RESET CALIBRATION", "CONFIRM RESET?",
                                        ImVec2(resetBtnW, resetBtnH), calResetConfirmTimer_, pal, dpiScale_)) {
            config_.ResetCalibrationDefaults();
            calResetFlashTimer_ = 1.5f;
            configChanged = true;
        }
        if (calResetFlashTimer_ > 0.0f) {
            calResetFlashTimer_ = std::max(0.0f, calResetFlashTimer_ - io.DeltaTime);
            const ImVec2 winPos = ImGui::GetWindowPos();
            DrawMangaStatusPill(
                ImGui::GetWindowDrawList(),
                ImVec2(winPos.x + rContentW - resetBtnW - 102.0f * dpiScale_, winPos.y + headerStartY + 1.0f * dpiScale_),
                "RESET COMPLETE",
                std::min(1.0f, calResetFlashTimer_ / 0.35f),
                fontLabel_,
                pal,
                dpiScale_
            );
        }
        ImGui::PopFont();

        const ImVec2 cMin = ImGui::GetCursorScreenPos();
        const float cH = 76.0f * dpiScale_;
        DrawMangaResponseCurve(pal, ImVec2(cMin.x + 8.0f * dpiScale_, cMin.y + 4.0f * dpiScale_),
                               ImVec2(cMin.x + rContentW - 8.0f * dpiScale_, cMin.y + cH - 4.0f * dpiScale_),
                               config_.accelCurve, overviewInspectRightStick_);
        ImGui::Dummy(ImVec2(rContentW, cH + 2.0f * dpiScale_));

        ImGui::PushFont(fontLabel_);
        const float rightLabelColW = 132.0f * dpiScale_;
        const float badgeSz = 18.0f * dpiScale_;

        if (DrawMangaCalibrationSlider(
                "##CurSpd", "Cursor Speed", &config_.cursorSpeed, 50.0f, 3000.0f, "%.0f px/s",
                "Cursor Speed (Sensitivity)",
                "Sets how fast the cursor moves across the screen at full stick tilt (pixels/sec). Time-normalized across all polling rates.",
                calInfoAnim_[3], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##AccCur", "Accel Curve", &config_.accelCurve, 1.0f, 3.5f, "%.2f",
                "Acceleration Curve",
                "Controls how gradually speed ramps up. Higher values make tiny tilts ultra-precise for clicking small buttons while full tilts stay fast.",
                calInfoAnim_[4], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##InDz", "Inner Deadzone", &config_.innerDeadzone, 0.02f, 0.45f, "%.2f",
                "Inner Deadzone",
                "Ignores tiny accidental stick movements near the center. Raise this slightly if your worn stick still drifts after zeroing.",
                calInfoAnim_[5], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##OutTh", "Outer Threshold", &config_.outerThreshold, config_.innerDeadzone + 0.10f, 1.00f, "%.2f",
                "Outer Threshold (Saturation)",
                "Sets how far you have to push the stick to hit 100% max speed. Lower it slightly (e.g., 92%) if your stick feels sluggish at the edges.",
                calInfoAnim_[6], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##SniperM", "Sniper Mult", &config_.sniperMultiplier, 0.15f, 0.60f, "%.2f",
                "Sniper Speed Multiplier",
                "Slows cursor speed down to this percentage while holding your Sniper Mode button for pixel-accurate clicking or editing.",
                calInfoAnim_[7], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##ScrollSpd", "Scroll Speed", &config_.rightStickScrollSpeed, 1.0f, 25.0f, "%.1f",
                "Scroll Speed",
                "Controls how fast pages scroll when using a stick assigned to Smooth Scroll.",
                calInfoAnim_[8], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;

        ImGui::Spacing();
        if (DrawMangaCalibrationSlider(
                "##GLook", "Game Look Sens", &config_.gameLookSensitivity, 50.0f, 5000.0f, "%.0f px/s",
                "Game Look Sensitivity",
                "Sets 3D camera turn speed in Game Mode (pixels/sec) when moving the camera stick.",
                calInfoAnim_[9], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##GLookCurve", "Game Look Curve", &config_.gameLookCurve, 1.0f, 3.5f, "%.2f",
                "Game Look Curve",
                "Shapes camera aim acceleration in Game Mode. Lower (1.0-1.5) feels linear and raw; higher (2.0+) gives finer micro-aiming.",
                calInfoAnim_[10], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        if (DrawMangaCalibrationSlider(
                "##GWasd", "WASD Threshold", &config_.gameProfile.leftStick.activationThreshold, 0.15f, 0.75f, "%.2f",
                "WASD Activation Threshold",
                "How far you must tilt a WASD stick before W, A, S, or D starts pressing. Higher values prevent accidental diagonal movement.",
                calInfoAnim_[11], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;

        // Checkboxes row with individual anti-flicker row detection + 'i' badges
        {
            const ImVec2 invMin = ImGui::GetCursorScreenPos();
            if (ImGui::Checkbox("Invert Y (Look)", &config_.gameProfile.rightStick.invertY)) configChanged = true;
            const ImVec2 invEnd = ImGui::GetItemRectMax();
            ImGui::SameLine(0.0f, 4.0f * dpiScale_);
            const ImVec2 invBadgePos(ImGui::GetCursorScreenPos().x, invMin.y + (invEnd.y - invMin.y - badgeSz) * 0.5f);
            ImGui::Dummy(ImVec2(badgeSz, invEnd.y - invMin.y));
            const ImVec2 invMax(invBadgePos.x + badgeSz, invEnd.y);
            DrawMangaInfoBadge(
                invBadgePos,
                badgeSz,
                ImGui::IsMouseHoveringRect(invMin, invMax, true),
                calInfoAnim_[12],
                "Invert Y-Axis",
                "Flips vertical camera look so pushing up looks down and pulling down looks up.",
                fontLabel_,
                fontLabel_,
                pal,
                dpiScale_
            );

            ImGui::SameLine(0.0f, 14.0f * dpiScale_);
            const ImVec2 sprMin = ImGui::GetCursorScreenPos();
            if (ImGui::Checkbox("Auto-Sprint", &config_.gameProfile.leftStick.outerRingEnabled)) configChanged = true;
            const ImVec2 sprEnd = ImGui::GetItemRectMax();
            ImGui::SameLine(0.0f, 4.0f * dpiScale_);
            const ImVec2 sprBadgePos(ImGui::GetCursorScreenPos().x, sprMin.y + (sprEnd.y - sprMin.y - badgeSz) * 0.5f);
            ImGui::Dummy(ImVec2(badgeSz, sprEnd.y - sprMin.y));
            const ImVec2 sprMax(sprBadgePos.x + badgeSz, sprEnd.y);
            DrawMangaInfoBadge(
                sprBadgePos,
                badgeSz,
                ImGui::IsMouseHoveringRect(sprMin, sprMax, true),
                calInfoAnim_[13],
                "Auto-Sprint Toggle",
                "Automatically holds Left Shift when you push the movement stick all the way to the outer edge.",
                fontLabel_,
                fontLabel_,
                pal,
                dpiScale_
            );
        }

        if (config_.gameProfile.leftStick.outerRingEnabled) {
            if (DrawMangaCalibrationSlider(
                    "##GSprintRing", "Sprint Ring", &config_.gameProfile.leftStick.outerRingThreshold, 0.70f, 0.99f, "%.2f",
                    "Auto-Sprint Threshold",
                    "Automatically holds Left Shift when you push the movement stick all the way to the outer edge.",
                    calInfoAnim_[14], rightLabelColW, fontLabel_, fontLabel_, pal, dpiScale_)) configChanged = true;
        }

        // Polling Rate row with label + 'i' badge + combo
        {
            const char* hzLabels[] = {"125 Hz (8ms)", "250 Hz (4ms)", "500 Hz (2ms)"};
            int hzIdx = (config_.gamePollingHz == 125) ? 0 : (config_.gamePollingHz == 250 ? 1 : 2);
            const ImVec2 pollRowMin = ImGui::GetCursorScreenPos();
            const float pollRowH = ImGui::GetFrameHeight();
            const ImVec2 pollRowMax(pollRowMin.x + rContentW, pollRowMin.y + pollRowH);

            ImDrawList* rDraw = ImGui::GetWindowDrawList();
            const ImVec2 pLblSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, rightLabelColW, 0.0f, "Polling Rate");
            rDraw->AddText(
                fontLabel_,
                fontLabel_->FontSize,
                ImVec2(pollRowMin.x, pollRowMin.y + (pollRowH - pLblSz.y) * 0.5f),
                pal.ink,
                "Polling Rate"
            );

            ImGui::SetCursorScreenPos(ImVec2(pollRowMin.x + rightLabelColW, pollRowMin.y));
            ImGui::SetNextItemWidth(rContentW - rightLabelColW);
            if (ImGui::Combo("##GamePollHz", &hzIdx, hzLabels, 3)) {
                config_.gamePollingHz = (hzIdx == 0) ? 125 : (hzIdx == 1 ? 250 : 500);
                configChanged = true;
            }
            const bool pollHovered = ImGui::IsMouseHoveringRect(pollRowMin, pollRowMax, true) || ImGui::IsItemHovered();
            const float pollBadgeX = std::min(
                pollRowMin.x + pLblSz.x + 6.0f * dpiScale_,
                pollRowMin.x + rightLabelColW - badgeSz - 4.0f * dpiScale_
            );
            DrawMangaInfoBadge(
                ImVec2(pollBadgeX, pollRowMin.y + (pollRowH - badgeSz) * 0.5f),
                badgeSz,
                pollHovered,
                calInfoAnim_[15],
                "Polling Rate (125 / 250 / 500 Hz)",
                "How often Vicarius reads your controller per second. 125 Hz saves CPU on Desktop; 250-500 Hz gives smoother, lower-latency aiming in games.",
                fontLabel_,
                fontLabel_,
                pal,
                dpiScale_
            );
        }
        ImGui::PopFont();
    }
    ImGui::EndChild();
}

void GuiWindow::RenderSystemTab(
    const MangaPalette& pal,
    float leftXTop,
    float leftXBot,
    float topYLeft,
    float topYRight,
    bool& configChanged
) {
    const ImGuiIO& io = ImGui::GetIO();
    const float winW = io.DisplaySize.x;
    const float winH = io.DisplaySize.y;
    const float gutter = 12.0f * dpiScale_;
    const float outerPad = 14.0f * dpiScale_;

    const float wsTopYLeft = LerpF(topYLeft, topYRight, (leftXTop + gutter) / winW) + gutter;
    const float wsTopYRight = topYRight + gutter;
    const float wsBotY = winH - outerPad;
    const float wsRightX = winW - outerPad;

    ImDrawList* draw = ImGui::GetWindowDrawList();
    const MangaQuad sysQuad{
        ImVec2(leftXTop + gutter, wsTopYLeft),
        ImVec2(wsRightX, wsTopYRight),
        ImVec2(wsRightX, wsBotY),
        ImVec2(leftXBot + gutter, wsBotY)
    };
    DrawMangaPanel(draw, sysQuad, pal.card, pal.ink, 2.8f * dpiScale_);

    const float padX = std::max(leftXTop, leftXBot) + gutter + 18.0f * dpiScale_;
    const float padTop = std::max(wsTopYLeft, wsTopYRight) + 14.0f * dpiScale_;
    const float contentW = wsRightX - padX - 18.0f * dpiScale_;

    ImGui::SetCursorScreenPos(ImVec2(padX, padTop));
    ImGui::BeginChild("SystemContent", ImVec2(contentW, wsBotY - padTop - 14.0f * dpiScale_), ImGuiChildFlags_None);
    {
        ImGui::PushFont(fontTitle_);
        ImGui::TextUnformatted("SYSTEM, STARTUP & APPEARANCE");
        ImGui::PopFont();
        ImGui::Spacing();

        auto renderSwitchRow = [&](const char* id, const char* title, const char* subtitle, bool state, float& anim) -> bool {
            const ImVec2 rowPos = ImGui::GetCursorScreenPos();
            const float rowH = 44.0f * dpiScale_;
            ImDrawList* d = ImGui::GetWindowDrawList();
            d->AddRectFilled(rowPos, ImVec2(rowPos.x + contentW, rowPos.y + rowH), pal.paper);
            d->AddRect(rowPos, ImVec2(rowPos.x + contentW, rowPos.y + rowH), pal.ink, 0.0f, 0, 2.0f * dpiScale_);

            d->AddText(fontNav_, fontNav_->FontSize, ImVec2(rowPos.x + 12.0f * dpiScale_, rowPos.y + 4.0f * dpiScale_), pal.ink, title);
            d->AddText(fontLabel_, fontLabel_->FontSize, ImVec2(rowPos.x + 12.0f * dpiScale_, rowPos.y + 25.0f * dpiScale_), pal.muted, subtitle);

            const ImVec2 pillSize(54.0f * dpiScale_, 24.0f * dpiScale_);
            const ImVec2 pillPos(rowPos.x + contentW - pillSize.x - 14.0f * dpiScale_, rowPos.y + (rowH - pillSize.y) * 0.5f);
            const bool toggled = DrawMangaTogglePill(id, pillPos, pillSize, state, anim, pal.cardAlt, pal.amber, pal.card, pal.ink, dpiScale_);
            ImGui::SetCursorScreenPos(ImVec2(rowPos.x, rowPos.y + rowH + 8.0f * dpiScale_));
            return toggled;
        };

        if (renderSwitchRow(
                "##SysStartup",
                "LAUNCH AT WINDOWS STARTUP",
                "HKCU\\Software\\Microsoft\\Windows\\CurrentVersion\\Run\\Vicarius (--minimized)",
                runAtStartup_,
                startupPillAnim_
            )) {
            runAtStartup_ = !runAtStartup_;
            if (!win_utils::SetRunAtStartup(runAtStartup_)) {
                runAtStartup_ = win_utils::IsRunAtStartupEnabled();
            }
        }

        if (renderSwitchRow(
                "##SysMinTray",
                "START MINIMIZED TO SYSTEM TRAY",
                "Hide console on launch; keeps DirectX rendering at 0% GPU overhead",
                config_.startMinimizedToTray,
                minTrayPillAnim_
            )) {
            config_.startMinimizedToTray = !config_.startMinimizedToTray;
            configChanged = true;
        }

        if (renderSwitchRow(
                "##SysScanCodes",
                "HARDWARE SCAN CODES (DIRECTX / RAW INPUT)",
                "Uses KEYEVENTF_SCANCODE for anti-cheat & full-screen game compatibility",
                config_.useHardwareScanCodes,
                scanCodePillAnim_
            )) {
            config_.useHardwareScanCodes = !config_.useHardwareScanCodes;
            configChanged = true;
        }

        if (renderSwitchRow(
                "##SysTheme",
                config_.darkMangaTheme ? "THEME: NEO-MANGA DARK" : "THEME: MANGA PAPER (DEFAULT)",
                "Toggle between classic off-white Manga Paper (#F6F5F0) and Neo-Manga Dark",
                config_.darkMangaTheme,
                themePillAnim_
            )) {
            config_.darkMangaTheme = !config_.darkMangaTheme;
            ApplyMangaStyle();
            configChanged = true;
        }

        // ON-SCREEN KEYBOARD PANEL
        ImGui::Spacing();
        ImGui::PushFont(fontTitle_);
        ImGui::TextUnformatted("ON-SCREEN KEYBOARD");
        ImGui::PopFont();
        ImGui::Spacing();

        ImGui::PushFont(fontLabel_);
        const float badgeSz = 18.0f * dpiScale_;
        const float oskLblW = 145.0f * dpiScale_;

        auto drawOskLabeledRow = [&](const char* label, int infoIdx, const char* tipTitle, const char* tipDesc, auto&& widgetFn) {
            const ImVec2 rowMin = ImGui::GetCursorScreenPos();
            const float rowH = ImGui::GetFrameHeight();
            const ImVec2 rowMax(rowMin.x + contentW, rowMin.y + rowH);
            ImDrawList* d = ImGui::GetWindowDrawList();
            const ImVec2 lblSz = fontLabel_->CalcTextSizeA(fontLabel_->FontSize, oskLblW, 0.0f, label);
            d->AddText(fontLabel_, fontLabel_->FontSize, ImVec2(rowMin.x, rowMin.y + (rowH - lblSz.y) * 0.5f), pal.ink, label);

            ImGui::SetCursorScreenPos(ImVec2(rowMin.x + oskLblW, rowMin.y));
            ImGui::SetNextItemWidth(contentW - oskLblW);
            widgetFn();

            const bool hov = ImGui::IsMouseHoveringRect(rowMin, rowMax, true) || ImGui::IsItemHovered();
            const float bX = std::min(rowMin.x + lblSz.x + 6.0f * dpiScale_, rowMin.x + oskLblW - badgeSz - 4.0f * dpiScale_);
            DrawMangaInfoBadge(
                ImVec2(bX, rowMin.y + (rowH - badgeSz) * 0.5f),
                badgeSz, hov, sysOskInfoAnim_[static_cast<std::size_t>(infoIdx)],
                tipTitle, tipDesc, fontLabel_, fontLabel_, pal, dpiScale_
            );
        };

        drawOskLabeledRow(
            "OSK Engine", 0, "On-Screen Keyboard Engine",
            "Use the built-in zero-focus Vicarius Manga OSK (recommended) or fall back to Windows Touch Keyboard (TabTip.exe).",
            [&]() {
                const char* engines[] = {"Vicarius Manga OSK", "Windows Touch Keyboard (TabTip)"};
                int eIdx = static_cast<int>(config_.osk.engine);
                if (ImGui::Combo("##OskEngine", &eIdx, engines, 2)) {
                    config_.osk.engine = (eIdx == 1) ? OskEngine::WindowsTabTip : OskEngine::MangaOsk;
                    configChanged = true;
                }
            }
        );

        float oskScalePct = config_.osk.scale * 100.0f;
        if (DrawMangaCalibrationSlider(
                "##OskScale", "OSK Scale", &oskScalePct, 70.0f, 130.0f, "%.0f%%",
                "OSK Window Scale",
                "Scales the Manga On-Screen Keyboard size from 70% to 130%.",
                sysOskInfoAnim_[1], oskLblW, fontLabel_, fontLabel_, pal, dpiScale_)) {
            config_.osk.scale = std::clamp(oskScalePct / 100.0f, 0.70f, 1.30f);
            configChanged = true;
        }

        float oskOpacityPct = config_.osk.opacity * 100.0f;
        if (DrawMangaCalibrationSlider(
                "##OskOpacity", "OSK Opacity", &oskOpacityPct, 60.0f, 100.0f, "%.0f%%",
                "OSK Window Opacity",
                "Adjusts OSK transparency (60% to 100%) using WS_EX_LAYERED.",
                sysOskInfoAnim_[2], oskLblW, fontLabel_, fontLabel_, pal, dpiScale_)) {
            config_.osk.opacity = std::clamp(oskOpacityPct / 100.0f, 0.60f, 1.00f);
            configChanged = true;
        }

        drawOskLabeledRow(
            "Dock Position", 3, "OSK Dock Position",
            "Where the Manga OSK appears when toggled: Bottom Center, Top Center, Center, or Remember Last Dragged Position.",
            [&]() {
                const char* docks[] = {"Bottom Center", "Top Center", "Center", "Remember Last Dragged Position"};
                int dIdx = std::clamp(static_cast<int>(config_.osk.dockPosition), 0, 3);
                if (ImGui::Combo("##OskDock", &dIdx, docks, 4)) {
                    config_.osk.dockPosition = static_cast<OskDockPosition>(dIdx);
                    configChanged = true;
                }
            }
        );

        {
            const ImVec2 acMin = ImGui::GetCursorScreenPos();
            if (ImGui::Checkbox("Auto-Close on Enter", &config_.osk.autoCloseOnEnter)) {
                configChanged = true;
            }
            const ImVec2 acEnd = ImGui::GetItemRectMax();
            ImGui::SameLine(0.0f, 4.0f * dpiScale_);
            const ImVec2 acBadgePos(ImGui::GetCursorScreenPos().x, acMin.y + (acEnd.y - acMin.y - badgeSz) * 0.5f);
            ImGui::Dummy(ImVec2(badgeSz, acEnd.y - acMin.y));
            DrawMangaInfoBadge(
                acBadgePos, badgeSz,
                ImGui::IsMouseHoveringRect(acMin, ImVec2(acBadgePos.x + badgeSz, acEnd.y), true),
                sysOskInfoAnim_[4],
                "Auto-Close on Enter",
                "Automatically closes the Manga OSK whenever you press Enter (Start or Enter keycap).",
                fontLabel_, fontLabel_, pal, dpiScale_
            );
        }

        if (ImGui::TreeNode("Edit Macro Keys (8 Slots on MACRO Tab)")) {
            const ImVec2 macTipPos = ImGui::GetCursorScreenPos();
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pal.muted), "Shortcuts: ^ = Ctrl, ! = Alt, + = Shift, # = Win (e.g. ^C, !TAB). Plain text types as Unicode.");
            ImGui::Spacing();
            for (std::size_t m = 0; m < config_.osk.macros.size(); ++m) {
                char lblBuf[48]{};
                char txtBuf[128]{};
                std::snprintf(lblBuf, sizeof(lblBuf), "%s", config_.osk.macros[m].label.c_str());
                std::snprintf(txtBuf, sizeof(txtBuf), "%s", config_.osk.macros[m].text.c_str());

                ImGui::PushID(static_cast<int>(m));
                ImGui::Text("M%zu", m + 1);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(120.0f * dpiScale_);
                if (ImGui::InputText("##MLbl", lblBuf, sizeof(lblBuf))) {
                    config_.osk.macros[m].label = lblBuf;
                    configChanged = true;
                }
                ImGui::SameLine();
                ImGui::SetNextItemWidth(contentW - 180.0f * dpiScale_);
                if (ImGui::InputText("##MTxt", txtBuf, sizeof(txtBuf))) {
                    config_.osk.macros[m].text = txtBuf;
                    configChanged = true;
                }
                ImGui::PopID();
            }
            (void)macTipPos;
            ImGui::TreePop();
        }
        ImGui::PopFont();

        ImGui::Spacing();
        ImGui::PushFont(fontLabel_);
        ImGui::Text("PRIVILEGE TOKEN: ");
        ImGui::SameLine();
        ImGui::TextColored(
            ImGui::ColorConvertU32ToFloat4(isAdmin_ ? pal.emerald : pal.amber),
            isAdmin_ ? "ADMINISTRATOR" : "STANDARD USER"
        );
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(pal.muted), "INI PATH: %s", iniPathUtf8_.c_str());
        ImGui::Spacing();

        const float bW = 165.0f * dpiScale_;
        const float bH = 28.0f * dpiScale_;
        if (DrawMangaButton("##SysOpenFolder", "OPEN CONFIG FOLDER", ImVec2(bW, bH), pal.amber, pal.ink, pal, dpiScale_)) {
            const std::filesystem::path dir = GetIniFilePath().parent_path();
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            ShellExecuteW(hwnd_, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        ImGui::SameLine();
        if (DrawMangaButton("##SysReload", "RELOAD INI", ImVec2(115.0f * dpiScale_, bH), pal.paper, pal.ink, pal, dpiScale_)) {
            LoadConfigFromIni(config_);
            inputHandler_.SetConfig(config_);
            ApplyMangaStyle();
        }
        ImGui::SameLine();
        if (DrawMangaButton("##SysSave", "SAVE NOW", ImVec2(115.0f * dpiScale_, bH), pal.paper, pal.ink, pal, dpiScale_)) {
            SaveConfigToIni(config_);
        }
        ImGui::PopFont();
    }
    ImGui::EndChild();
}

void GuiWindow::DrawMangaStickRadar(
    const MangaPalette& pal,
    ImVec2 center,
    float radius,
    float rawX,
    float rawY,
    float calX,
    float calY,
    bool showMotionTicks
) {
    ImDrawList* draw = ImGui::GetWindowDrawList();

    // Concentric radar rings
    draw->AddCircleFilled(center, radius, pal.card, 48);
    draw->AddCircle(center, radius, pal.ink, 48, 2.2f * dpiScale_);
    draw->AddCircle(center, radius * 0.72f, pal.ink, 40, 1.3f * dpiScale_);
    draw->AddCircle(center, radius * 0.45f, pal.ink, 32, 1.1f * dpiScale_);

    // Deadzone & outer threshold rings
    draw->AddCircleFilled(center, radius * config_.innerDeadzone, WithAlpha(pal.amber, 30), 28);
    draw->AddCircle(center, radius * config_.innerDeadzone, pal.amber, 28, 1.5f * dpiScale_);
    draw->AddCircle(center, radius * config_.outerThreshold, pal.emerald, 40, 1.2f * dpiScale_);

    // Crosshair axes extending slightly past rim with crisp arrowheads
    const float ext = radius + 14.0f * dpiScale_;
    const float ah = 7.5f * dpiScale_;
    draw->AddLine(ImVec2(center.x - ext + 4.0f, center.y), ImVec2(center.x + ext - 4.0f, center.y), pal.ink, 1.8f * dpiScale_);
    draw->AddLine(ImVec2(center.x, center.y - ext + 4.0f), ImVec2(center.x, center.y + ext - 4.0f), pal.ink, 1.8f * dpiScale_);
    DrawArrowhead(draw, ImVec2(center.x + ext, center.y), ImVec2(1.0f, 0.0f), ah, pal.ink);
    DrawArrowhead(draw, ImVec2(center.x - ext, center.y), ImVec2(-1.0f, 0.0f), ah, pal.ink);
    DrawArrowhead(draw, ImVec2(center.x, center.y - ext), ImVec2(0.0f, -1.0f), ah, pal.ink);
    DrawArrowhead(draw, ImVec2(center.x, center.y + ext), ImVec2(0.0f, 1.0f), ah, pal.ink);

    // Raw stick dot
    const ImVec2 rawPos(center.x + rawX * radius, center.y + rawY * radius);
    draw->AddCircleFilled(rawPos, 3.0f * dpiScale_, pal.muted);

    // Calibrated stick vector arrow
    const float mag = std::sqrt(calX * calX + calY * calY);
    const ImVec2 calPos(center.x + calX * radius, center.y + calY * radius);
    if (mag > 0.03f) {
        const ImVec2 dir(calX / mag, calY / mag);
        const ImVec2 lineEnd(calPos.x - dir.x * 4.0f * dpiScale_, calPos.y - dir.y * 4.0f * dpiScale_);
        draw->AddLine(center, lineEnd, pal.ink, 3.2f * dpiScale_);
        DrawArrowhead(draw, calPos, dir, 10.0f * dpiScale_, pal.ink);
        draw->AddCircleFilled(calPos, 3.5f * dpiScale_, pal.amber);

        // Subtle comic motion ticks around the rim when tilted
        if (showMotionTicks && mag > 0.25f) {
            const float baseAng = std::atan2(calY, calX);
            for (int t = -1; t <= 1; ++t) {
                const float ang = baseAng + static_cast<float>(t) * 0.24f;
                const ImVec2 d(std::cos(ang), std::sin(ang));
                const ImVec2 p0(center.x + d.x * (radius + 16.0f * dpiScale_), center.y + d.y * (radius + 16.0f * dpiScale_));
                const ImVec2 p1(center.x + d.x * (radius + 32.0f * dpiScale_), center.y + d.y * (radius + 32.0f * dpiScale_));
                draw->AddLine(p0, p1, pal.ink, (t == 0 ? 2.8f : 2.0f) * dpiScale_);
            }
        }
    } else {
        draw->AddCircleFilled(center, 4.0f * dpiScale_, pal.amber);
    }
}

void GuiWindow::DrawMangaResponseCurve(const MangaPalette& pal, ImVec2 minPt, ImVec2 maxPt, float accelCurve, bool inspectRightStick) {
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float padL = 16.0f * dpiScale_;
    const float padR = 14.0f * dpiScale_;
    const float padT = 10.0f * dpiScale_;
    const float padB = 12.0f * dpiScale_;

    const float x0 = minPt.x + padL;
    const float y0 = maxPt.y - padB;
    const float plotW = std::max(20.0f, maxPt.x - padR - x0);
    const float plotH = std::max(20.0f, y0 - (minPt.y + padT));

    // Crisp grid
    constexpr int kCols = 10;
    constexpr int kRows = 6;
    for (int c = 1; c <= kCols; ++c) {
        const float gx = x0 + plotW * (static_cast<float>(c) / static_cast<float>(kCols));
        draw->AddLine(ImVec2(gx, y0 - plotH), ImVec2(gx, y0), pal.gridLine, 1.0f);
    }
    for (int r = 1; r <= kRows; ++r) {
        const float gy = y0 - plotH * (static_cast<float>(r) / static_cast<float>(kRows));
        draw->AddLine(ImVec2(x0, gy), ImVec2(x0 + plotW, gy), pal.gridLine, 1.0f);
    }

    // Curve points + shaded area under curve
    constexpr int kSegs = 40;
    std::vector<ImVec2> curvePts(kSegs + 1);
    for (int s = 0; s <= kSegs; ++s) {
        const float x = static_cast<float>(s) / static_cast<float>(kSegs);
        float y = 0.0f;
        if (x >= config_.innerDeadzone) {
            const float clamped = std::min(x, config_.outerThreshold);
            const float denom = std::max(config_.outerThreshold - config_.innerDeadzone, 0.001f);
            y = std::pow((clamped - config_.innerDeadzone) / denom, accelCurve);
        }
        curvePts[static_cast<std::size_t>(s)] = ImVec2(x0 + x * plotW, y0 - y * plotH);
    }

    for (int s = 0; s < kSegs; ++s) {
        const ImVec2 a = curvePts[static_cast<std::size_t>(s)];
        const ImVec2 b = curvePts[static_cast<std::size_t>(s + 1)];
        const ImVec2 quad[4] = {a, b, ImVec2(b.x, y0), ImVec2(a.x, y0)};
        draw->AddConvexPolyFilled(quad, 4, WithAlpha(pal.halftone, 130));
    }

    draw->AddPolyline(curvePts.data(), kSegs + 1, pal.ink, ImDrawFlags_None, 2.8f * dpiScale_);

    // Arrowed axes
    draw->AddLine(ImVec2(x0, y0), ImVec2(x0, y0 - plotH - 6.0f * dpiScale_), pal.ink, 2.2f * dpiScale_);
    draw->AddLine(ImVec2(x0, y0), ImVec2(x0 + plotW + 6.0f * dpiScale_, y0), pal.ink, 2.2f * dpiScale_);
    DrawArrowhead(draw, ImVec2(x0, y0 - plotH - 9.0f * dpiScale_), ImVec2(0.0f, -1.0f), 7.0f * dpiScale_, pal.ink);
    DrawArrowhead(draw, ImVec2(x0 + plotW + 9.0f * dpiScale_, y0), ImVec2(1.0f, 0.0f), 7.0f * dpiScale_, pal.ink);

    // Live position marker synced to whichever stick is selected in STICK CALIBRATION
    const float sx = inspectRightStick ? inputHandler_.GetCalRightX() : inputHandler_.GetCalLeftX();
    const float sy = inspectRightStick ? inputHandler_.GetCalRightY() : inputHandler_.GetCalLeftY();
    const float liveX = std::min(1.0f, std::sqrt(sx * sx + sy * sy));
    float liveY = 0.0f;
    if (liveX >= config_.innerDeadzone) {
        const float clamped = std::min(liveX, config_.outerThreshold);
        const float denom = std::max(config_.outerThreshold - config_.innerDeadzone, 0.001f);
        liveY = std::pow((clamped - config_.innerDeadzone) / denom, accelCurve);
    }
    const ImVec2 marker(x0 + liveX * plotW, y0 - liveY * plotH);
    draw->AddCircleFilled(marker, 5.5f * dpiScale_, pal.amber);
    draw->AddCircle(marker, 5.5f * dpiScale_, pal.ink, 16, 1.8f * dpiScale_);
}

void GuiWindow::DrawMangaTriggerGauge(const MangaPalette& pal, const char* label, float value, float width) {
    ImGui::Text("%s: %3.0f%%", label, value * 100.0f);
    const float barH = 15.0f * dpiScale_;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const ImVec2 p1(p0.x + width, p0.y + barH);
    ImDrawList* draw = ImGui::GetWindowDrawList();

    draw->AddRectFilled(p0, p1, pal.paper);
    const float fillW = std::clamp(value, 0.0f, 1.0f) * width;
    const bool active = value >= config_.triggerPressThreshold;
    if (fillW > 1.0f) {
        draw->AddRectFilled(p0, ImVec2(p0.x + fillW, p1.y), active ? pal.amber : pal.halftone);
    }
    draw->AddRect(p0, p1, pal.ink, 0.0f, 0, 2.0f * dpiScale_);

    const float relX = p0.x + std::max(0.02f, config_.triggerPressThreshold - config_.triggerHysteresis) * width;
    const float pressX = p0.x + config_.triggerPressThreshold * width;
    draw->AddLine(ImVec2(relX, p0.y), ImVec2(relX, p1.y), pal.muted, 1.5f * dpiScale_);
    draw->AddLine(ImVec2(pressX, p0.y), ImVec2(pressX, p1.y), pal.emerald, 2.2f * dpiScale_);

    ImGui::Dummy(ImVec2(width, barH + 4.0f * dpiScale_));
}

bool GuiWindow::CreateDeviceD3D() {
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

    D3D_FEATURE_LEVEL featureLevel{};
    const D3D_FEATURE_LEVEL featureLevelArray[2] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0
    };

    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
        featureLevelArray, 2, D3D11_SDK_VERSION,
        &sd, &swapChain_, &d3dDevice_, &featureLevel, &d3dContext_
    );
    if (res == DXGI_ERROR_UNSUPPORTED) {
        res = D3D11CreateDeviceAndSwapChain(
            nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
            featureLevelArray, 2, D3D11_SDK_VERSION,
            &sd, &swapChain_, &d3dDevice_, &featureLevel, &d3dContext_
        );
    }
    if (FAILED(res)) {
        return false;
    }

    CreateRenderTarget();
    halftoneSRV_ = CreateHalftoneSRV(d3dDevice_);
    return mainRenderTargetView_ != nullptr;
}

void GuiWindow::CleanupDeviceD3D() {
    if (halftoneSRV_ != nullptr) {
        halftoneSRV_->Release();
        halftoneSRV_ = nullptr;
    }
    CleanupRenderTarget();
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

void GuiWindow::CreateRenderTarget() {
    ID3D11Texture2D* backBuffer = nullptr;
    if (SUCCEEDED(swapChain_->GetBuffer(0, IID_PPV_ARGS(&backBuffer))) && backBuffer != nullptr) {
        d3dDevice_->CreateRenderTargetView(backBuffer, nullptr, &mainRenderTargetView_);
        backBuffer->Release();
    }
}

void GuiWindow::CleanupRenderTarget() {
    if (mainRenderTargetView_ != nullptr) {
        mainRenderTargetView_->Release();
        mainRenderTargetView_ = nullptr;
    }
}

LRESULT CALLBACK GuiWindow::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    GuiWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<GuiWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<GuiWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr && self->captureTarget_ != CaptureTarget::None && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)) {
        return self->HandleMessage(msg, wParam, lParam);
    }

    if (self != nullptr && self->imguiInitialized_ && self->imguiCtx_ != nullptr) {
        ImGui::SetCurrentContext(self->imguiCtx_);
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) {
            return 1;
        }
    }

    if (self != nullptr) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT GuiWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (captureTarget_ != CaptureTarget::None && (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN)) {
        if (wParam == VK_ESCAPE) {
            ClearCapture();
            return 0;
        }
        if (IsModifierVk(wParam)) {
            return 0;
        }

        std::uint8_t mods = ModNone;
        if ((GetKeyState(VK_CONTROL) & 0x8000) != 0) mods |= ModCtrl;
        if ((GetKeyState(VK_SHIFT) & 0x8000) != 0) mods |= ModShift;
        if ((GetKeyState(VK_MENU) & 0x8000) != 0) mods |= ModAlt;
        if ((GetKeyState(VK_LWIN) & 0x8000) != 0 || (GetKeyState(VK_RWIN) & 0x8000) != 0) mods |= ModWin;

        ProfileConfig& prof = captureGameKeymap_ ? config_.gameProfile : config_.desktopProfile;

        if (captureTarget_ == CaptureTarget::ButtonSlot) {
            auto& targetLayer = (captureShiftLayer_ && prof.shiftModifier >= 0)
                ? prof.shiftBindings
                : prof.primaryBindings;
            if (captureSlot_ >= 0 && captureSlot_ < static_cast<int>(ControllerInput::Count)) {
                const ActivationMode prevAct = targetLayer[static_cast<std::size_t>(captureSlot_)].activation;
                targetLayer[static_cast<std::size_t>(captureSlot_)] = ActionBinding{
                    BindingKind::KeyCombo,
                    static_cast<std::uint16_t>(wParam),
                    mods,
                    prevAct
                };
                prof.presetName = "CUSTOM";
            }
        } else if (captureTarget_ == CaptureTarget::StickOuterRing) {
            StickConfig& sc = (captureStickIdx_ == 0) ? prof.leftStick : prof.rightStick;
            sc.outerRingBinding = ActionBinding{
                BindingKind::KeyCombo,
                static_cast<std::uint16_t>(wParam),
                mods,
                ActivationMode::Hold
            };
            prof.presetName = "CUSTOM";
        } else if (captureTarget_ == CaptureTarget::StickCustom4Way) {
            StickConfig& sc = (captureStickIdx_ == 0) ? prof.leftStick : prof.rightStick;
            if (captureStickDir_ >= 0 && captureStickDir_ < 4) {
                sc.custom4Way[static_cast<std::size_t>(captureStickDir_)] = ActionBinding{
                    BindingKind::KeyCombo,
                    static_cast<std::uint16_t>(wParam),
                    mods,
                    ActivationMode::Hold
                };
                prof.presetName = "CUSTOM";
            }
        }

        inputHandler_.SetConfig(config_);
        SaveConfigToIni(config_);
        ClearCapture();
        return 0;
    }

    switch (msg) {
        case WM_NCCALCSIZE:
            if (wParam == TRUE) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lParam);
                if (IsZoomed(hwnd_)) {
                    HMONITOR mon = MonitorFromWindow(hwnd_, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi{};
                    mi.cbSize = sizeof(mi);
                    if (GetMonitorInfoW(mon, &mi)) {
                        params->rgrc[0] = mi.rcWork;
                    }
                }
                return 0;
            }
            break;

        case WM_NCHITTEST: {
            if (!IsZoomed(hwnd_)) {
                RECT wr{};
                GetWindowRect(hwnd_, &wr);
                const int x = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                const int y = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                const int border = static_cast<int>(std::lround(6.0f * dpiScale_));

                const bool left   = (x >= wr.left && x < wr.left + border);
                const bool right  = (x <= wr.right && x > wr.right - border);
                const bool top    = (y >= wr.top && y < wr.top + border);
                const bool bottom = (y <= wr.bottom && y > wr.bottom - border);

                if (top && left)     return HTTOPLEFT;
                if (top && right)    return HTTOPRIGHT;
                if (bottom && left)  return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left)            return HTLEFT;
                if (right)           return HTRIGHT;
                if (top)             return HTTOP;
                if (bottom)          return HTBOTTOM;
            }
            return HTCLIENT;
        }

        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMinTrackSize.x = static_cast<LONG>(std::lround(820.0f * dpiScale_));
            mmi->ptMinTrackSize.y = static_cast<LONG>(std::lround(500.0f * dpiScale_));
            return 0;
        }

        case WM_SIZE:
            if (d3dDevice_ != nullptr && wParam != SIZE_MINIMIZED) {
                CleanupRenderTarget();
                swapChain_->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
                CreateRenderTarget();
            }
            return 0;

        case kShowWindowMsg:
            Show();
            return 0;

        case WM_CLOSE:
            Hide();
            return 0;

        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) {
                return 0;
            }
            break;

        default:
            break;
    }
    return DefWindowProcW(hwnd_, msg, wParam, lParam);
}
