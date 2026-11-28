#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

enum class AppMode : std::uint8_t {
    Desktop = 0,
    Game = 1
};

enum class ControllerInput : std::size_t {
    RightTrigger = 0,
    LeftTrigger,
    RightBumper,
    LeftBumper,
    ButtonA,
    ButtonB,
    ButtonX,
    ButtonY,
    DpadUp,
    DpadDown,
    DpadLeft,
    DpadRight,
    LeftStickClick,
    RightStickClick,
    Start,
    Back,
    Guide,
    Count
};

enum class BindingKind : std::uint8_t {
    Disabled = 0,
    MouseLeft,
    MouseRight,
    MouseMiddle,
    MouseX1,
    MouseX2,
    ScrollUp,
    ScrollDown,
    SniperMode,
    ShiftLayer,
    KeyCombo,
    MediaPlayPause,
    MediaNext,
    MediaPrev,
    VolumeUp,
    VolumeDown,
    VolumeMute,
    OpenStartMenu,
    Count
};

enum class ActivationMode : std::uint8_t {
    Hold = 0,
    Toggle = 1,
    Repeat = 2,
    Count
};

enum class StickRole : std::uint8_t {
    MouseCursor = 0,
    MouseLook,
    SmoothScroll,
    WASD,
    ArrowKeys,
    Custom4Way,
    Disabled,
    Count
};

enum class StickDirection : std::size_t {
    Up = 0,
    Down = 1,
    Left = 2,
    Right = 3,
    Count = 4
};

enum ModFlags : std::uint8_t {
    ModNone  = 0,
    ModCtrl  = 1 << 0,
    ModShift = 1 << 1,
    ModAlt   = 1 << 2,
    ModWin   = 1 << 3,
};

struct ActionBinding {
    BindingKind kind = BindingKind::Disabled;
    std::uint16_t vk = 0;
    std::uint8_t modifiers = ModNone;
    ActivationMode activation = ActivationMode::Hold;

    bool operator==(const ActionBinding&) const = default;
};

struct StickConfig {
    StickRole role = StickRole::Disabled;
    bool invertX = false;
    bool invertY = false;
    float sensitivityMultiplier = 1.0f;
    float activationThreshold = 0.35f;
    bool outerRingEnabled = false;
    float outerRingThreshold = 0.92f;
    ActionBinding outerRingBinding{};
    std::array<ActionBinding, 4> custom4Way{};  // Up, Down, Left, Right

    bool operator==(const StickConfig&) const = default;
};

struct ProfileConfig {
    StickConfig leftStick{};
    StickConfig rightStick{};
    int shiftModifier = -1;
    std::array<ActionBinding, static_cast<std::size_t>(ControllerInput::Count)> primaryBindings{};
    std::array<ActionBinding, static_cast<std::size_t>(ControllerInput::Count)> shiftBindings{};
    std::string presetName = "DEFAULT";

    void SwapSticks();
    void SwapTriggers();
};

struct SystemChord {
    std::uint32_t buttonMask = 0;

    bool operator==(const SystemChord&) const = default;
};

enum class OskEngine : std::uint8_t {
    MangaOsk = 0,
    WindowsTabTip = 1
};

enum class OskDockPosition : std::uint8_t {
    BottomCenter = 0,
    TopCenter = 1,
    Center = 2,
    LastDragged = 3
};

struct OskMacroSlot {
    std::string label;
    std::string text;

    bool operator==(const OskMacroSlot&) const = default;
};

struct OskConfig {
    OskEngine engine = OskEngine::MangaOsk;
    float scale = 1.0f;            // 0.70 .. 1.30
    float opacity = 0.95f;         // 0.60 .. 1.00
    OskDockPosition dockPosition = OskDockPosition::BottomCenter;
    bool autoCloseOnEnter = false;
    int posX = -1;
    int posY = -1;
    std::array<OskMacroSlot, 8> macros{{
        {"CTRL+C", "^C"},
        {"CTRL+V", "^V"},
        {"CTRL+Z", "^Z"},
        {"CTRL+A", "^A"},
        {"ALT+TAB", "!TAB"},
        {".com", ".com"},
        {"@gmail.com", "@gmail.com"},
        {"https://", "https://"}
    }};
};

[[nodiscard]] constexpr std::uint32_t InputMask(ControllerInput input) noexcept {
    return 1u << static_cast<std::uint32_t>(input);
}

struct VicariusConfig {
    // Global Cursor & Calibration (speeds in pixels/sec)
    float cursorSpeed = 1800.0f;
    float accelCurve = 2.2f;
    float innerDeadzone = 0.15f;
    float outerThreshold = 0.95f;
    float sniperMultiplier = 0.35f;

    float leftOffsetX = 0.0f;
    float leftOffsetY = 0.0f;
    float rightOffsetX = 0.0f;
    float rightOffsetY = 0.0f;

    float triggerPressThreshold = 0.30f;
    float triggerHysteresis = 0.05f;
    float rightStickScrollSpeed = 8.0f;

    // Global Game Look & Polling (look sensitivity in pixels/sec)
    float gameLookSensitivity = 2200.0f;
    float gameLookCurve = 1.8f;
    int gamePollingHz = 500;

    // Independent Profiles
    ProfileConfig desktopProfile{};
    ProfileConfig gameProfile{};

    // Customizable System Chords
    SystemChord chordPause{InputMask(ControllerInput::LeftBumper) | InputMask(ControllerInput::RightBumper) | InputMask(ControllerInput::Start)};
    SystemChord chordMode{InputMask(ControllerInput::LeftBumper) | InputMask(ControllerInput::RightBumper) | InputMask(ControllerInput::Back)};
    SystemChord chordSwapSticks{0};
    SystemChord chordOsk{InputMask(ControllerInput::LeftStickClick) | InputMask(ControllerInput::RightStickClick)};

    // On-Screen Keyboard
    OskConfig osk{};

    // System
    bool useHardwareScanCodes = true;
    bool startMinimizedToTray = false;
    bool darkMangaTheme = false;

    VicariusConfig() {
        ApplyPresetDefault();
        ApplyGamePresetDefaults();
    }

    void ApplyPresetDefault();
    void ApplyPresetSouthpaw(bool gameMode);
    void ApplyPresetMedia();
    void ApplyPresetBrowser();
    void ApplyGamePresetDefaults();
    void ResetStickOffsets();
    void ResetCalibrationDefaults();
    void ResetSystemChordsDefaults();
};

[[nodiscard]] const char* GetControllerInputLabel(ControllerInput input) noexcept;
[[nodiscard]] const char* GetControllerInputShortLabel(ControllerInput input) noexcept;
[[nodiscard]] const char* GetControllerInputIniKey(ControllerInput input) noexcept;
[[nodiscard]] const char* GetBindingKindLabel(BindingKind kind) noexcept;
[[nodiscard]] const char* GetActivationModeLabel(ActivationMode mode) noexcept;
[[nodiscard]] const char* GetStickRoleLabel(StickRole role) noexcept;
[[nodiscard]] const char* GetStickRoleShortLabel(StickRole role) noexcept;
[[nodiscard]] std::string FormatBindingDisplay(const ActionBinding& binding);
[[nodiscard]] std::string FormatChordDisplay(const SystemChord& chord);

void SanitizeConfig(VicariusConfig& config) noexcept;
[[nodiscard]] std::filesystem::path GetIniFilePath();
void LoadConfigFromIni(VicariusConfig& config);
void SaveConfigToIni(const VicariusConfig& config);
