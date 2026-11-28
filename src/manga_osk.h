#pragma once

#include "config.h"
#include "manga_ui.h"

#include <d3d11.h>
#include <windows.h>

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

struct ImFont;
struct ImGuiContext;

struct OskGamepadState {
    float leftStickX{0.0f};
    float leftStickY{0.0f};
    bool dpadUp{false};
    bool dpadDown{false};
    bool dpadLeft{false};
    bool dpadRight{false};
    bool buttonA{false};
    bool buttonB{false};
    bool buttonX{false};
    bool buttonY{false};
    bool leftBumper{false};
    bool rightBumper{false};
    bool leftTrigger{false};
    bool rightTrigger{false};
    bool start{false};
};

class MangaOsk {
public:
    static constexpr wchar_t kWindowClassName[] = L"VicariusMangaOskWindowClass";

    using ConfigChangedCallback = std::function<void()>;
    using ClosedCallback = std::function<void()>;

    MangaOsk(
        HINSTANCE instance,
        VicariusConfig& config,
        ConfigChangedCallback onConfigChanged = nullptr,
        ClosedCallback onClosed = nullptr
    );
    ~MangaOsk();

    MangaOsk(const MangaOsk&) = delete;
    MangaOsk& operator=(const MangaOsk&) = delete;

    [[nodiscard]] bool Initialize();
    void Show();
    void Hide();
    void Toggle();
    [[nodiscard]] bool IsVisible() const noexcept { return visible_; }

    void ProcessGamepad(const OskGamepadState& state, std::uint64_t nowMs);
    void Render();
    void SyncAppearance();

private:
    enum class Layer : int {
        ABC = 0,
        Num = 1,
        Sym = 2,
        Macro = 3
    };

    enum class KeyAction : std::uint8_t {
        Text = 0,
        VirtualKey,
        Shift,
        CapsLock,
        MacroSlot
    };

    struct KeyDef {
        std::string label;
        std::string shiftLabel;
        float weight{1.0f};
        KeyAction action{KeyAction::Text};
        std::string text;
        std::string shiftText;
        std::uint16_t vk{0};
        std::uint8_t modifiers{ModNone};
        int macroIndex{-1};
        bool repeatable{false};
    };

    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateDeviceD3D();
    void CleanupDeviceD3D();
    void CreateRenderTarget();
    void CleanupRenderTarget();

    void LoadFonts();
    void ApplyMangaStyle();
    void UpdateWindowSizeAndPosition(bool reposition);
    void ApplyOpacity();

    void BuildLayouts();
    const std::vector<std::vector<KeyDef>>& GetActiveRows() const noexcept;
    void ClampFocus() noexcept;
    void MoveFocus(int dRow, int dCol);
    void TriggerKey(const KeyDef& key);
    void TriggerFocusedKey();

    void SendUnicodeText(const std::string& utf8) const;
    void SendVirtualKey(std::uint16_t vk, std::uint8_t modifiers) const;
    void SendMacroText(const std::string& macroText) const;

    void RenderUI();
    void RenderHeader(const MangaPalette& pal, float winW, float headerH, bool& configChanged);
    void RenderQuickSettings(const MangaPalette& pal, float winW, float topY, float barH, bool& configChanged);
    void RenderKeyGrid(const MangaPalette& pal, float winW, float topY, float botY);
    void RenderLegendBar(const MangaPalette& pal, float winW, float topY, float barH);

    static void LaunchWindowsTabTip();

    static constexpr int kBaseWidth = 860;
    static constexpr int kBaseHeight = 368;
    static constexpr int kQuickSettingsExtraH = 44;

    HINSTANCE instance_{nullptr};
    HWND hwnd_{nullptr};
    VicariusConfig& config_;
    ConfigChangedCallback onConfigChanged_;
    ClosedCallback onClosed_;

    ID3D11Device* d3dDevice_{nullptr};
    ID3D11DeviceContext* d3dContext_{nullptr};
    IDXGISwapChain* swapChain_{nullptr};
    ID3D11RenderTargetView* mainRenderTargetView_{nullptr};
    ID3D11ShaderResourceView* halftoneSRV_{nullptr};
    ImGuiContext* imguiCtx_{nullptr};

    ImFont* fontHeader_{nullptr};
    ImFont* fontKey_{nullptr};
    ImFont* fontSmall_{nullptr};

    float dpiScale_{1.0f};
    float lastAppliedScale_{1.0f};
    float lastAppliedOpacity_{-1.0f};
    bool lastAppliedDarkTheme_{false};
    bool visible_{false};
    bool imguiInitialized_{false};
    bool showQuickSettings_{false};

    Layer activeLayer_{Layer::ABC};
    bool shiftActive_{false};
    bool capsLock_{false};
    int focusRow_{2};
    int focusCol_{5};

    // Cached layouts per layer
    std::array<std::vector<std::vector<KeyDef>>, 4> layouts_;

    // Visual animations
    float keyPressFlash_{0.0f};
    int lastPressedRow_{-1};
    int lastPressedCol_{-1};

    // Drag state for header
    bool draggingWindow_{false};
    POINT dragStartCursor_{};
    POINT dragStartWinPos_{};

    // Controller repeat & edge-detection state
    OskGamepadState prevPad_{};
    int heldNavDir_{-1}; // 0=U, 1=D, 2=L, 3=R
    std::uint64_t navRepeatStartMs_{0};
    std::uint64_t navLastRepeatMs_{0};
    std::uint64_t aRepeatStartMs_{0};
    std::uint64_t aLastRepeatMs_{0};
    std::uint64_t xRepeatStartMs_{0};
    std::uint64_t xLastRepeatMs_{0};
    std::uint64_t ltRepeatStartMs_{0};
    std::uint64_t ltLastRepeatMs_{0};
    std::uint64_t rtRepeatStartMs_{0};
    std::uint64_t rtLastRepeatMs_{0};
    std::uint64_t lastLbTapMs_{0};
};
