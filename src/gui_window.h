#pragma once

#include "config.h"
#include "input_handler.h"
#include "manga_ui.h"

#include <d3d11.h>
#include <windows.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <string>

struct ImFont;
struct ImGuiContext;

class GuiWindow {
public:
    static constexpr wchar_t kWindowClassName[] = L"VicariusMangaConsoleWindowClass";
    static constexpr UINT kShowWindowMsg = WM_APP + 2;

    GuiWindow(HINSTANCE instance, InputHandler& inputHandler, VicariusConfig& config);
    ~GuiWindow();

    GuiWindow(const GuiWindow&) = delete;
    GuiWindow& operator=(const GuiWindow&) = delete;

    [[nodiscard]] bool Initialize();
    void Show();
    void Hide();
    [[nodiscard]] bool IsVisible() const noexcept { return visible_; }

    void Render();

private:
    enum class NavTab : int {
        Overview = 0,
        Keymap = 1,
        Calibrate = 2,
        System = 3
    };

    enum class KeymapSubTab : int {
        Sticks = 0,
        Buttons = 1,
        Chords = 2
    };

    enum class CaptureTarget : int {
        None = 0,
        ButtonSlot = 1,
        StickOuterRing = 2,
        StickCustom4Way = 3
    };

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateDeviceD3D();
    void CleanupDeviceD3D();
    void CreateRenderTarget();
    void CleanupRenderTarget();

    void LoadFonts();
    void ApplyMangaStyle();

    void RenderUI();
    void RenderTitlebar(const MangaPalette& pal, float headerYLeft, float headerYRight);
    void RenderSidebar(const MangaPalette& pal, float headerYLeft, float headerYRight, float sidebarTopW, float sidebarBotW);
    void RenderOverviewTab(const MangaPalette& pal, float leftXTop, float leftXBot, float topYLeft, float topYRight, bool& configChanged);
    void RenderKeymapTab(const MangaPalette& pal, float leftXTop, float leftXBot, float topYLeft, float topYRight, bool& configChanged);
    void RenderKeymapSticks(const MangaPalette& pal, ProfileConfig& prof, float x, float y, float w, float h, bool& configChanged);
    void RenderKeymapButtons(const MangaPalette& pal, ProfileConfig& prof, float w, float h, bool& configChanged);
    void RenderKeymapChords(const MangaPalette& pal, float w, float h, bool& configChanged);
    void RenderCalibrateTab(const MangaPalette& pal, float leftXTop, float leftXBot, float topYLeft, float topYRight, bool& configChanged);
    void RenderSystemTab(const MangaPalette& pal, float leftXTop, float leftXBot, float topYLeft, float topYRight, bool& configChanged);

    void DrawMangaStickRadar(
        const MangaPalette& pal,
        ImVec2 center,
        float radius,
        float rawX,
        float rawY,
        float calX,
        float calY,
        bool showMotionTicks
    );
    void DrawMangaResponseCurve(const MangaPalette& pal, ImVec2 minPt, ImVec2 maxPt, float accelCurve, bool inspectRightStick);
    void DrawMangaTriggerGauge(const MangaPalette& pal, const char* label, float value, float width);

    void ClearCapture() noexcept;

    static constexpr int kBaseWidth = 1024;
    static constexpr int kBaseHeight = 600;

    HINSTANCE instance_{nullptr};
    HWND hwnd_{nullptr};
    InputHandler& inputHandler_;
    VicariusConfig& config_;

    ID3D11Device* d3dDevice_{nullptr};
    ID3D11DeviceContext* d3dContext_{nullptr};
    IDXGISwapChain* swapChain_{nullptr};
    ID3D11RenderTargetView* mainRenderTargetView_{nullptr};
    ID3D11ShaderResourceView* halftoneSRV_{nullptr};
    ImGuiContext* imguiCtx_{nullptr};

    ImFont* fontMasthead_{nullptr};   // 38px Bold
    ImFont* fontTitle_{nullptr};      // 24px Bold
    ImFont* fontNav_{nullptr};        // 20px Bold
    ImFont* fontCard_{nullptr};       // 20px Regular
    ImFont* fontLabel_{nullptr};      // 14px Bold

    float dpiScale_{1.0f};
    bool visible_{false};
    bool imguiInitialized_{false};

    NavTab activeTab_{NavTab::Overview};
    KeymapSubTab keymapSubTab_{KeymapSubTab::Sticks};
    bool editingGameKeymap_{false};
    bool editingShiftLayer_{false};

    CaptureTarget captureTarget_{CaptureTarget::None};
    int captureSlot_{-1};
    int captureStickIdx_{0};
    int captureStickDir_{0};
    bool captureShiftLayer_{false};
    bool captureGameKeymap_{false};

    int recordingChordIdx_{-1};
    std::uint32_t recordingChordMask_{0};

    // Smooth animation states
    float navIndicatorY_{-1.0f};
    float masterPillAnim_{1.0f};
    float modePillAnim_{0.0f};
    float startupPillAnim_{0.0f};
    float minTrayPillAnim_{0.0f};
    float scanCodePillAnim_{1.0f};
    float themePillAnim_{0.0f};
    float oskAutoClosePillAnim_{0.0f};
    std::array<float, 6> sysOskInfoAnim_{};
    bool overviewInspectRightStick_{false};
    float swapSticksFlashAnim_{0.0f};
    std::array<float, 4> profileCardHoverAnim_{};
    std::array<float, static_cast<std::size_t>(ControllerInput::Count)> cardHoverAnim_{};
    std::array<float, static_cast<std::size_t>(ControllerInput::Count)> cardPulseAnim_{};
    std::array<std::array<float, 4>, 2> stickCardHover_{};
    std::array<std::array<float, 4>, 2> stickCardPulse_{};
    std::array<float, 16> calInfoAnim_{};
    float calResetConfirmTimer_{0.0f};
    float calResetFlashTimer_{0.0f};
    float kmResetConfirmTimer_{0.0f};
    float kmResetFlashTimer_{0.0f};

    bool runAtStartup_{false};
    bool isAdmin_{false};
    bool configDirty_{false};
    std::chrono::steady_clock::time_point lastConfigEditTime_{};
    std::string exePathUtf8_;
    std::string iniPathUtf8_;
};
