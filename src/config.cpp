#include "config.h"
#include "win_utils.h"

#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string_view>

namespace {
constexpr std::array<const char*, static_cast<std::size_t>(ControllerInput::Count)> kInputLabels = {
    "Right Trigger (RT)",
    "Left Trigger (LT)",
    "Right Bumper (RB)",
    "Left Bumper (LB)",
    "Button A (South)",
    "Button B (East)",
    "Button X (West)",
    "Button Y (North)",
    "D-Pad Up",
    "D-Pad Down",
    "D-Pad Left",
    "D-Pad Right",
    "Left Stick Click (L3)",
    "Right Stick Click (R3)",
    "Start / Menu",
    "Back / Select",
    "Home / Guide"
};

constexpr std::array<const char*, static_cast<std::size_t>(ControllerInput::Count)> kInputShortLabels = {
    "RT", "LT", "RB", "LB",
    "A", "B", "X", "Y",
    "D-UP", "D-DN", "D-LT", "D-RT",
    "L3", "R3", "START", "BACK", "GUIDE"
};

constexpr std::array<const char*, static_cast<std::size_t>(ControllerInput::Count)> kInputIniKeys = {
    "RightTrigger",
    "LeftTrigger",
    "RightBumper",
    "LeftBumper",
    "ButtonA",
    "ButtonB",
    "ButtonX",
    "ButtonY",
    "DpadUp",
    "DpadDown",
    "DpadLeft",
    "DpadRight",
    "LeftStickClick",
    "RightStickClick",
    "Start",
    "Back",
    "Guide"
};

constexpr std::array<const char*, static_cast<std::size_t>(BindingKind::Count)> kBindingKindLabels = {
    "Disabled",
    "Mouse: Left Click",
    "Mouse: Right Click",
    "Mouse: Middle Click",
    "Mouse: Back (X1)",
    "Mouse: Forward (X2)",
    "Mouse: Scroll Up",
    "Mouse: Scroll Down",
    "Precision / Sniper Mode",
    "Shift Layer Modifier",
    "Keyboard Key / Shortcut",
    "Media: Play / Pause",
    "Media: Next Track",
    "Media: Prev Track",
    "Audio: Volume Up",
    "Audio: Volume Down",
    "Audio: Mute",
    "System: Windows Start"
};

constexpr std::array<const char*, static_cast<std::size_t>(BindingKind::Count)> kBindingKindIniNames = {
    "Disabled",
    "MouseLeft",
    "MouseRight",
    "MouseMiddle",
    "MouseX1",
    "MouseX2",
    "ScrollUp",
    "ScrollDown",
    "SniperMode",
    "ShiftLayer",
    "KeyCombo",
    "MediaPlayPause",
    "MediaNext",
    "MediaPrev",
    "VolumeUp",
    "VolumeDown",
    "VolumeMute",
    "OpenStartMenu"
};

constexpr std::array<const char*, static_cast<std::size_t>(ActivationMode::Count)> kActivationLabels = {
    "HOLD",
    "TOGGLE",
    "REPEAT"
};

constexpr std::array<const char*, static_cast<std::size_t>(StickRole::Count)> kStickRoleLabels = {
    "Mouse Cursor",
    "3D Camera Look",
    "Smooth Scroll",
    "WASD (8-Way)",
    "Arrow Keys",
    "Custom 4-Way",
    "Disabled"
};

constexpr std::array<const char*, static_cast<std::size_t>(StickRole::Count)> kStickRoleShortLabels = {
    "CURSOR",
    "LOOK",
    "SCROLL",
    "WASD",
    "ARROWS",
    "4-WAY",
    "OFF"
};

constexpr std::array<const char*, static_cast<std::size_t>(StickRole::Count)> kStickRoleIniNames = {
    "MouseCursor",
    "MouseLook",
    "SmoothScroll",
    "WASD",
    "ArrowKeys",
    "Custom4Way",
    "Disabled"
};

std::string Trim(std::string_view sv) {
    const auto start = sv.find_first_not_of(" \t\r\n");
    if (start == std::string_view::npos) {
        return {};
    }
    const auto end = sv.find_last_not_of(" \t\r\n");
    return std::string(sv.substr(start, end - start + 1));
}

std::string SerializeBinding(const ActionBinding& b) {
    const auto idx = static_cast<std::size_t>(b.kind);
    const std::string base = (b.kind == BindingKind::KeyCombo)
        ? [&]() {
              char buf[48];
              std::snprintf(buf, sizeof(buf), "KeyCombo:0x%02X:%u", static_cast<unsigned>(b.vk), static_cast<unsigned>(b.modifiers));
              return std::string(buf);
          }()
        : std::string(kBindingKindIniNames[idx < kBindingKindIniNames.size() ? idx : 0]);

    if (b.activation != ActivationMode::Hold) {
        return base + "|" + kActivationLabels[static_cast<std::size_t>(b.activation)];
    }
    return base;
}

ActionBinding DeserializeBinding(std::string_view sv) {
    ActionBinding b{};
    const auto pipePos = sv.find('|');
    if (pipePos != std::string_view::npos) {
        const std::string_view actSv = sv.substr(pipePos + 1);
        sv = sv.substr(0, pipePos);
        for (std::size_t a = 0; a < kActivationLabels.size(); ++a) {
            if (actSv == kActivationLabels[a]) {
                b.activation = static_cast<ActivationMode>(a);
                break;
            }
        }
    }

    if (sv.rfind("KeyCombo:", 0) == 0) {
        b.kind = BindingKind::KeyCombo;
        unsigned vk = 0;
        unsigned mods = 0;
        if (std::sscanf(std::string(sv).c_str(), "KeyCombo:0x%X:%u", &vk, &mods) >= 1) {
            b.vk = static_cast<std::uint16_t>(vk);
            b.modifiers = static_cast<std::uint8_t>(mods);
        }
        return b;
    }

    for (std::size_t i = 0; i < kBindingKindIniNames.size(); ++i) {
        if (sv == kBindingKindIniNames[i]) {
            b.kind = static_cast<BindingKind>(i);
            return b;
        }
    }
    return b;
}

std::string SerializeStickRole(StickRole role) {
    const auto idx = static_cast<std::size_t>(role);
    return kStickRoleIniNames[idx < kStickRoleIniNames.size() ? idx : 0];
}

StickRole DeserializeStickRole(std::string_view sv) {
    for (std::size_t i = 0; i < kStickRoleIniNames.size(); ++i) {
        if (sv == kStickRoleIniNames[i]) {
            return static_cast<StickRole>(i);
        }
    }
    return StickRole::Disabled;
}

std::string SerializeChord(const SystemChord& chord) {
    if (chord.buttonMask == 0) {
        return "None";
    }
    std::string out;
    for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
        if ((chord.buttonMask & (1u << i)) != 0) {
            if (!out.empty()) out += "+";
            out += kInputIniKeys[i];
        }
    }
    return out;
}

SystemChord DeserializeChord(std::string_view sv) {
    SystemChord chord{};
    if (sv.empty() || sv == "None" || sv == "NONE") {
        return chord;
    }
    std::size_t pos = 0;
    while (pos < sv.size()) {
        const auto next = sv.find('+', pos);
        const std::string_view token = Trim(next == std::string_view::npos ? sv.substr(pos) : sv.substr(pos, next - pos));
        for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
            if (token == kInputIniKeys[i] || token == kInputShortLabels[i]) {
                chord.buttonMask |= (1u << i);
                break;
            }
        }
        if (next == std::string_view::npos) break;
        pos = next + 1;
    }
    return chord;
}

ActionBinding MakeKey(std::uint16_t vk, std::uint8_t mods = ModNone, ActivationMode act = ActivationMode::Hold) {
    return ActionBinding{BindingKind::KeyCombo, vk, mods, act};
}

ActionBinding MakeKind(BindingKind kind, ActivationMode act = ActivationMode::Hold) {
    return ActionBinding{kind, 0, ModNone, act};
}

void WriteStickSection(std::ofstream& file, const char* sectionName, const StickConfig& sc) {
    file << "[" << sectionName << "]\n";
    file << "Role=" << SerializeStickRole(sc.role) << "\n";
    file << "InvertX=" << (sc.invertX ? 1 : 0) << "\n";
    file << "InvertY=" << (sc.invertY ? 1 : 0) << "\n";
    file << "SensitivityMultiplier=" << sc.sensitivityMultiplier << "\n";
    file << "ActivationThreshold=" << sc.activationThreshold << "\n";
    file << "OuterRingEnabled=" << (sc.outerRingEnabled ? 1 : 0) << "\n";
    file << "OuterRingThreshold=" << sc.outerRingThreshold << "\n";
    file << "OuterRingBinding=" << SerializeBinding(sc.outerRingBinding) << "\n";
    file << "CustomUp=" << SerializeBinding(sc.custom4Way[0]) << "\n";
    file << "CustomDown=" << SerializeBinding(sc.custom4Way[1]) << "\n";
    file << "CustomLeft=" << SerializeBinding(sc.custom4Way[2]) << "\n";
    file << "CustomRight=" << SerializeBinding(sc.custom4Way[3]) << "\n\n";
}

void ParseStickKey(StickConfig& sc, const std::string& key, const std::string& val, float fVal, bool isFloat) {
    if (key == "Role") {
        sc.role = DeserializeStickRole(val);
    } else if (key == "InvertX") {
        sc.invertX = (val == "1" || val == "true");
    } else if (key == "InvertY") {
        sc.invertY = (val == "1" || val == "true");
    } else if (key == "SensitivityMultiplier" && isFloat) {
        sc.sensitivityMultiplier = std::clamp(fVal, 0.20f, 3.00f);
    } else if (key == "ActivationThreshold" && isFloat) {
        sc.activationThreshold = std::clamp(fVal, 0.15f, 0.75f);
    } else if (key == "OuterRingEnabled") {
        sc.outerRingEnabled = (val == "1" || val == "true");
    } else if (key == "OuterRingThreshold" && isFloat) {
        sc.outerRingThreshold = std::clamp(fVal, 0.70f, 0.99f);
    } else if (key == "OuterRingBinding") {
        sc.outerRingBinding = DeserializeBinding(val);
    } else if (key == "CustomUp") {
        sc.custom4Way[0] = DeserializeBinding(val);
    } else if (key == "CustomDown") {
        sc.custom4Way[1] = DeserializeBinding(val);
    } else if (key == "CustomLeft") {
        sc.custom4Way[2] = DeserializeBinding(val);
    } else if (key == "CustomRight") {
        sc.custom4Way[3] = DeserializeBinding(val);
    }
}
}  // namespace

void ProfileConfig::SwapSticks() {
    std::swap(leftStick, rightStick);
}

void ProfileConfig::SwapTriggers() {
    const auto rt = static_cast<std::size_t>(ControllerInput::RightTrigger);
    const auto lt = static_cast<std::size_t>(ControllerInput::LeftTrigger);
    std::swap(primaryBindings[rt], primaryBindings[lt]);
    std::swap(shiftBindings[rt], shiftBindings[lt]);
}

void VicariusConfig::ApplyPresetDefault() {
    desktopProfile = ProfileConfig{};
    desktopProfile.primaryBindings.fill(MakeKind(BindingKind::Disabled));
    desktopProfile.shiftBindings.fill(MakeKind(BindingKind::Disabled));
    desktopProfile.shiftModifier = -1;

    desktopProfile.leftStick = StickConfig{};
    desktopProfile.leftStick.role = StickRole::MouseCursor;

    desktopProfile.rightStick = StickConfig{};
    desktopProfile.rightStick.role = StickRole::SmoothScroll;

    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightTrigger)] = MakeKind(BindingKind::MouseLeft);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftTrigger)] = MakeKind(BindingKind::MouseRight);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadLeft)] = MakeKey('J', ModNone, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadRight)] = MakeKey('L', ModNone, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadUp)] = MakeKey(VK_UP, ModNone, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadDown)] = MakeKey(VK_DOWN, ModNone, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::Guide)] = MakeKind(BindingKind::OpenStartMenu);

    desktopProfile.presetName = "DEFAULT";
}

void VicariusConfig::ApplyPresetSouthpaw(bool gameMode) {
    if (gameMode) {
        ApplyGamePresetDefaults();
        gameProfile.SwapSticks();
        gameProfile.SwapTriggers();
        gameProfile.presetName = "SOUTHPAW";
    } else {
        ApplyPresetDefault();
        desktopProfile.SwapSticks();
        desktopProfile.SwapTriggers();
        desktopProfile.presetName = "SOUTHPAW";
    }
}

void VicariusConfig::ApplyPresetMedia() {
    desktopProfile = ProfileConfig{};
    desktopProfile.primaryBindings.fill(MakeKind(BindingKind::Disabled));
    desktopProfile.shiftBindings.fill(MakeKind(BindingKind::Disabled));
    desktopProfile.shiftModifier = -1;

    desktopProfile.leftStick = StickConfig{};
    desktopProfile.leftStick.role = StickRole::MouseCursor;

    desktopProfile.rightStick = StickConfig{};
    desktopProfile.rightStick.role = StickRole::SmoothScroll;

    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightTrigger)] = MakeKind(BindingKind::MouseLeft);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftTrigger)] = MakeKind(BindingKind::MouseRight);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonA)] = MakeKey(VK_SPACE);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonB)] = MakeKey('F');
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonX)] = MakeKey(VK_ESCAPE);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonY)] = MakeKind(BindingKind::VolumeMute);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftBumper)] = MakeKind(BindingKind::MediaPrev);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightBumper)] = MakeKind(BindingKind::MediaNext);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadLeft)] = MakeKey('J', ModNone, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadRight)] = MakeKey('L', ModNone, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadUp)] = MakeKind(BindingKind::VolumeUp, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadDown)] = MakeKind(BindingKind::VolumeDown, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::Guide)] = MakeKind(BindingKind::OpenStartMenu);

    desktopProfile.presetName = "MEDIA";
}

void VicariusConfig::ApplyPresetBrowser() {
    desktopProfile = ProfileConfig{};
    desktopProfile.primaryBindings.fill(MakeKind(BindingKind::Disabled));
    desktopProfile.shiftBindings.fill(MakeKind(BindingKind::Disabled));
    desktopProfile.shiftModifier = -1;

    desktopProfile.leftStick = StickConfig{};
    desktopProfile.leftStick.role = StickRole::MouseCursor;

    desktopProfile.rightStick = StickConfig{};
    desktopProfile.rightStick.role = StickRole::SmoothScroll;

    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightTrigger)] = MakeKind(BindingKind::MouseLeft);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftTrigger)] = MakeKind(BindingKind::MouseRight);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonA)] = MakeKey(VK_RETURN);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonB)] = MakeKind(BindingKind::MouseX1);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonX)] = MakeKey('W', ModCtrl);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonY)] = MakeKey('T', ModCtrl);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftBumper)] = MakeKey(VK_TAB, ModCtrl | ModShift);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightBumper)] = MakeKey(VK_TAB, ModCtrl);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadUp)] = MakeKind(BindingKind::ScrollUp, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadDown)] = MakeKind(BindingKind::ScrollDown, ActivationMode::Repeat);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadLeft)] = MakeKind(BindingKind::MouseX1);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadRight)] = MakeKind(BindingKind::MouseX2);
    desktopProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::Guide)] = MakeKind(BindingKind::OpenStartMenu);

    desktopProfile.presetName = "BROWSER";
}

void VicariusConfig::ApplyGamePresetDefaults() {
    gameProfile = ProfileConfig{};
    gameProfile.primaryBindings.fill(MakeKind(BindingKind::Disabled));
    gameProfile.shiftBindings.fill(MakeKind(BindingKind::Disabled));
    gameProfile.shiftModifier = -1;

    gameProfile.leftStick = StickConfig{};
    gameProfile.leftStick.role = StickRole::WASD;
    gameProfile.leftStick.activationThreshold = 0.35f;
    gameProfile.leftStick.outerRingEnabled = true;
    gameProfile.leftStick.outerRingThreshold = 0.92f;
    gameProfile.leftStick.outerRingBinding = MakeKey(VK_LSHIFT);

    gameProfile.rightStick = StickConfig{};
    gameProfile.rightStick.role = StickRole::MouseLook;

    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightTrigger)] = MakeKind(BindingKind::MouseLeft);
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftTrigger)] = MakeKind(BindingKind::MouseRight);
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonA)] = MakeKey(VK_SPACE);
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonB)] = MakeKey(VK_LCONTROL);
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonX)] = MakeKey('R');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::ButtonY)] = MakeKey('E');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftBumper)] = MakeKey('Q');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightBumper)] = MakeKey('G');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::LeftStickClick)] = MakeKey(VK_LSHIFT);
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::RightStickClick)] = MakeKey('V');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::Start)] = MakeKey(VK_ESCAPE);
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadUp)] = MakeKey('1');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadRight)] = MakeKey('2');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadDown)] = MakeKey('3');
    gameProfile.primaryBindings[static_cast<std::size_t>(ControllerInput::DpadLeft)] = MakeKey('4');
    gameProfile.presetName = "FPS GAME";
}

void VicariusConfig::ResetStickOffsets() {
    leftOffsetX = 0.0f;
    leftOffsetY = 0.0f;
    rightOffsetX = 0.0f;
    rightOffsetY = 0.0f;
}

void VicariusConfig::ResetCalibrationDefaults() {
    cursorSpeed = 1800.0f;
    accelCurve = 2.2f;
    innerDeadzone = 0.15f;
    outerThreshold = 0.95f;
    sniperMultiplier = 0.35f;

    ResetStickOffsets();

    triggerPressThreshold = 0.30f;
    triggerHysteresis = 0.05f;
    rightStickScrollSpeed = 8.0f;

    gameLookSensitivity = 2200.0f;
    gameLookCurve = 1.8f;
    gamePollingHz = 500;

    gameProfile.leftStick.activationThreshold = 0.35f;
    gameProfile.leftStick.outerRingEnabled = true;
    gameProfile.leftStick.outerRingThreshold = 0.92f;
    gameProfile.rightStick.invertY = false;
}

void VicariusConfig::ResetSystemChordsDefaults() {
    chordPause = SystemChord{
        InputMask(ControllerInput::LeftBumper) |
        InputMask(ControllerInput::RightBumper) |
        InputMask(ControllerInput::Start)
    };
    chordMode = SystemChord{
        InputMask(ControllerInput::LeftBumper) |
        InputMask(ControllerInput::RightBumper) |
        InputMask(ControllerInput::Back)
    };
    chordSwapSticks = SystemChord{0};
    chordOsk = SystemChord{
        InputMask(ControllerInput::LeftStickClick) |
        InputMask(ControllerInput::RightStickClick)
    };
}

const char* GetControllerInputLabel(ControllerInput input) noexcept {
    return kInputLabels[static_cast<std::size_t>(input)];
}

const char* GetControllerInputShortLabel(ControllerInput input) noexcept {
    return kInputShortLabels[static_cast<std::size_t>(input)];
}

const char* GetControllerInputIniKey(ControllerInput input) noexcept {
    return kInputIniKeys[static_cast<std::size_t>(input)];
}

const char* GetBindingKindLabel(BindingKind kind) noexcept {
    return kBindingKindLabels[static_cast<std::size_t>(kind)];
}

const char* GetActivationModeLabel(ActivationMode mode) noexcept {
    return kActivationLabels[static_cast<std::size_t>(mode)];
}

const char* GetStickRoleLabel(StickRole role) noexcept {
    return kStickRoleLabels[static_cast<std::size_t>(role)];
}

const char* GetStickRoleShortLabel(StickRole role) noexcept {
    return kStickRoleShortLabels[static_cast<std::size_t>(role)];
}

std::string FormatBindingDisplay(const ActionBinding& binding) {
    if (binding.kind == BindingKind::KeyCombo) {
        return "Key: " + win_utils::FormatKeyCombo(binding.vk, binding.modifiers);
    }
    return GetBindingKindLabel(binding.kind);
}

std::string FormatChordDisplay(const SystemChord& chord) {
    if (chord.buttonMask == 0) {
        return "NONE (DISABLED)";
    }
    std::string out;
    for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
        if ((chord.buttonMask & (1u << i)) != 0) {
            if (!out.empty()) out += " + ";
            out += kInputShortLabels[i];
        }
    }
    return out;
}

namespace {
float SafeClampFloat(float v, float lo, float hi, float fallback) noexcept {
    if (!std::isfinite(v)) {
        return fallback;
    }
    return std::clamp(v, lo, hi);
}

void SanitizeStick(StickConfig& sc) noexcept {
    sc.sensitivityMultiplier = SafeClampFloat(sc.sensitivityMultiplier, 0.20f, 3.00f, 1.0f);
    sc.activationThreshold = SafeClampFloat(sc.activationThreshold, 0.15f, 0.75f, 0.35f);
    sc.outerRingThreshold = SafeClampFloat(sc.outerRingThreshold, 0.70f, 0.99f, 0.92f);
}

bool TryParseFloat(const std::string& s, float& out) noexcept {
    if (s.empty()) {
        return false;
    }
    try {
        std::size_t idx = 0;
        const float v = std::stof(s, &idx);
        if (idx == 0 || !std::isfinite(v)) {
            return false;
        }
        out = v;
        return true;
    } catch (...) {
        return false;
    }
}

bool TryParseInt(const std::string& s, int& out) noexcept {
    if (s.empty()) {
        return false;
    }
    try {
        std::size_t idx = 0;
        const int v = std::stoi(s, &idx);
        if (idx == 0) {
            return false;
        }
        out = v;
        return true;
    } catch (...) {
        return false;
    }
}
}  // namespace

void SanitizeConfig(VicariusConfig& config) noexcept {
    config.cursorSpeed = SafeClampFloat(config.cursorSpeed, 50.0f, 3000.0f, 1800.0f);
    config.accelCurve = SafeClampFloat(config.accelCurve, 1.0f, 3.5f, 2.2f);
    config.innerDeadzone = SafeClampFloat(config.innerDeadzone, 0.02f, 0.45f, 0.15f);
    config.outerThreshold = SafeClampFloat(config.outerThreshold, config.innerDeadzone + 0.10f, 1.00f, 0.95f);
    config.sniperMultiplier = SafeClampFloat(config.sniperMultiplier, 0.15f, 0.60f, 0.35f);

    config.leftOffsetX = SafeClampFloat(config.leftOffsetX, -0.35f, 0.35f, 0.0f);
    config.leftOffsetY = SafeClampFloat(config.leftOffsetY, -0.35f, 0.35f, 0.0f);
    config.rightOffsetX = SafeClampFloat(config.rightOffsetX, -0.35f, 0.35f, 0.0f);
    config.rightOffsetY = SafeClampFloat(config.rightOffsetY, -0.35f, 0.35f, 0.0f);

    config.triggerPressThreshold = SafeClampFloat(config.triggerPressThreshold, 0.10f, 0.85f, 0.30f);
    config.triggerHysteresis = SafeClampFloat(config.triggerHysteresis, 0.02f, 0.15f, 0.05f);
    config.rightStickScrollSpeed = SafeClampFloat(config.rightStickScrollSpeed, 1.0f, 25.0f, 8.0f);

    config.gameLookSensitivity = SafeClampFloat(config.gameLookSensitivity, 50.0f, 5000.0f, 2200.0f);
    config.gameLookCurve = SafeClampFloat(config.gameLookCurve, 1.0f, 3.5f, 1.8f);
    if (config.gamePollingHz != 125 && config.gamePollingHz != 250 && config.gamePollingHz != 500) {
        config.gamePollingHz = 500;
    }

    SanitizeStick(config.desktopProfile.leftStick);
    SanitizeStick(config.desktopProfile.rightStick);
    SanitizeStick(config.gameProfile.leftStick);
    SanitizeStick(config.gameProfile.rightStick);

    config.osk.scale = SafeClampFloat(config.osk.scale, 0.70f, 1.30f, 1.00f);
    config.osk.opacity = SafeClampFloat(config.osk.opacity, 0.60f, 1.00f, 0.95f);
    if (static_cast<int>(config.osk.engine) > static_cast<int>(OskEngine::WindowsTabTip)) {
        config.osk.engine = OskEngine::MangaOsk;
    }
    if (static_cast<int>(config.osk.dockPosition) > static_cast<int>(OskDockPosition::LastDragged)) {
        config.osk.dockPosition = OskDockPosition::BottomCenter;
    }
}

std::filesystem::path GetIniFilePath() {
    const std::wstring exePath = win_utils::GetExecutablePath();
    const std::filesystem::path exeDir = exePath.empty()
        ? std::filesystem::current_path()
        : std::filesystem::path(exePath).parent_path();

    std::error_code ec;
    if (std::filesystem::exists(exeDir / L"portable.flag", ec)) {
        return exeDir / L"vicarius.ini";
    }

    PWSTR appDataPath = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, KF_FLAG_CREATE, nullptr, &appDataPath)) && appDataPath != nullptr) {
        std::filesystem::path configDir = std::filesystem::path(appDataPath) / L"Vicarius";
        CoTaskMemFree(appDataPath);
        std::filesystem::create_directories(configDir, ec);
        return configDir / L"vicarius.ini";
    }
    if (appDataPath != nullptr) {
        CoTaskMemFree(appDataPath);
    }

    return exeDir / L"vicarius.ini";
}

void LoadConfigFromIni(VicariusConfig& config) {
    config = VicariusConfig{};

    std::ifstream file(GetIniFilePath());
    if (!file.is_open()) {
        return;
    }

    std::string section;
    std::string line;
    while (std::getline(file, line)) {
        const std::string trimmed = Trim(line);
        if (trimmed.empty() || trimmed[0] == ';' || trimmed[0] == '#') {
            continue;
        }
        if (trimmed.front() == '[' && trimmed.back() == ']') {
            section = trimmed.substr(1, trimmed.size() - 2);
            continue;
        }

        const auto eqPos = trimmed.find('=');
        if (eqPos == std::string::npos) {
            continue;
        }

        const std::string key = Trim(std::string_view(trimmed).substr(0, eqPos));
        const std::string val = Trim(std::string_view(trimmed).substr(eqPos + 1));

        float fVal = 0.0f;
        const bool isFloat = TryParseFloat(val, fVal);

        if (section == "Cursor" && isFloat) {
            if (key == "CursorSpeed") {
                const float migrated = (fVal > 0.0f && fVal < 50.0f) ? (fVal * 100.0f) : fVal;
                config.cursorSpeed = std::clamp(migrated, 50.0f, 3000.0f);
            }
            else if (key == "AccelCurve") config.accelCurve = std::clamp(fVal, 1.0f, 3.5f);
            else if (key == "InnerDeadzone") config.innerDeadzone = std::clamp(fVal, 0.02f, 0.45f);
            else if (key == "OuterThreshold") config.outerThreshold = std::clamp(fVal, 0.12f, 1.00f);
            else if (key == "SniperMultiplier") config.sniperMultiplier = std::clamp(fVal, 0.15f, 0.60f);
        } else if (section == "Calibration" && isFloat) {
            if (key == "LeftOffsetX") config.leftOffsetX = std::clamp(fVal, -0.35f, 0.35f);
            else if (key == "LeftOffsetY") config.leftOffsetY = std::clamp(fVal, -0.35f, 0.35f);
            else if (key == "RightOffsetX") config.rightOffsetX = std::clamp(fVal, -0.35f, 0.35f);
            else if (key == "RightOffsetY") config.rightOffsetY = std::clamp(fVal, -0.35f, 0.35f);
            else if (key == "TriggerPressThreshold") config.triggerPressThreshold = std::clamp(fVal, 0.10f, 0.85f);
            else if (key == "TriggerHysteresis") config.triggerHysteresis = std::clamp(fVal, 0.02f, 0.15f);
            else if (key == "RightStickScrollSpeed") config.rightStickScrollSpeed = std::clamp(fVal, 1.0f, 25.0f);
        } else if (section == "RightStick") {
            // Legacy INI compatibility
            if (key == "Mode") {
                int m = 1;
                TryParseInt(val, m);
                config.desktopProfile.rightStick.role = (m == 0) ? StickRole::Disabled : ((m == 2) ? StickRole::ArrowKeys : StickRole::SmoothScroll);
            } else if (key == "ScrollSpeed" && isFloat) {
                config.rightStickScrollSpeed = std::clamp(fVal, 1.0f, 25.0f);
            } else if (key == "InvertY") {
                config.desktopProfile.rightStick.invertY = (val == "1" || val == "true");
            }
        } else if (section == "GameSettings") {
            if (key == "LookSensitivity" && isFloat) {
                const float migrated = (fVal > 0.0f && fVal < 50.0f) ? (fVal * 100.0f) : fVal;
                config.gameLookSensitivity = std::clamp(migrated, 50.0f, 5000.0f);
            }
            else if (key == "LookCurve" && isFloat) config.gameLookCurve = std::clamp(fVal, 1.0f, 3.5f);
            else if (key == "InvertY") config.gameProfile.rightStick.invertY = (val == "1" || val == "true");
            else if (key == "WasdThreshold" && isFloat) config.gameProfile.leftStick.activationThreshold = std::clamp(fVal, 0.15f, 0.75f);
            else if (key == "AutoSprint") config.gameProfile.leftStick.outerRingEnabled = (val == "1" || val == "true");
            else if (key == "AutoSprintThreshold" && isFloat) config.gameProfile.leftStick.outerRingThreshold = std::clamp(fVal, 0.70f, 0.99f);
            else if (key == "PollingHz") {
                int hz = 500;
                TryParseInt(val, hz);
                config.gamePollingHz = (hz == 125 || hz == 250 || hz == 500) ? hz : 500;
            }
        } else if (section == "DesktopProfile") {
            if (key == "ShiftModifier") {
                int idx = -1;
                if (TryParseInt(val, idx)) {
                    config.desktopProfile.shiftModifier = (idx >= 0 && idx < static_cast<int>(ControllerInput::Count)) ? idx : -1;
                }
            } else if (key == "PresetName") {
                config.desktopProfile.presetName = val;
            }
        } else if (section == "GameProfile") {
            if (key == "ShiftModifier") {
                int idx = -1;
                if (TryParseInt(val, idx)) {
                    config.gameProfile.shiftModifier = (idx >= 0 && idx < static_cast<int>(ControllerInput::Count)) ? idx : -1;
                }
            } else if (key == "PresetName") {
                config.gameProfile.presetName = val;
            }
        } else if (section == "DesktopLeftStick") {
            ParseStickKey(config.desktopProfile.leftStick, key, val, fVal, isFloat);
        } else if (section == "DesktopRightStick") {
            ParseStickKey(config.desktopProfile.rightStick, key, val, fVal, isFloat);
        } else if (section == "GameLeftStick") {
            ParseStickKey(config.gameProfile.leftStick, key, val, fVal, isFloat);
        } else if (section == "GameRightStick") {
            ParseStickKey(config.gameProfile.rightStick, key, val, fVal, isFloat);
        } else if (section == "Chords") {
            if (key == "Pause") config.chordPause = DeserializeChord(val);
            else if (key == "ModeSwitch") config.chordMode = DeserializeChord(val);
            else if (key == "SwapSticks") config.chordSwapSticks = DeserializeChord(val);
            else if (key == "OnScreenKeyboard") config.chordOsk = DeserializeChord(val);
        } else if (section == "OSK") {
            if (key == "Engine") {
                int e = 0;
                if (TryParseInt(val, e)) {
                    config.osk.engine = (e == 1) ? OskEngine::WindowsTabTip : OskEngine::MangaOsk;
                }
            } else if (key == "Scale" && isFloat) {
                config.osk.scale = std::clamp(fVal, 0.70f, 1.30f);
            } else if (key == "Opacity" && isFloat) {
                config.osk.opacity = std::clamp(fVal, 0.60f, 1.00f);
            } else if (key == "DockPosition") {
                int d = 0;
                if (TryParseInt(val, d) && d >= 0 && d <= 3) {
                    config.osk.dockPosition = static_cast<OskDockPosition>(d);
                }
            } else if (key == "AutoCloseOnEnter") {
                config.osk.autoCloseOnEnter = (val == "1" || val == "true");
            } else if (key == "PosX") {
                int px = -1;
                if (TryParseInt(val, px)) config.osk.posX = px;
            } else if (key == "PosY") {
                int py = -1;
                if (TryParseInt(val, py)) config.osk.posY = py;
            } else if (key.rfind("Macro", 0) == 0 && key.size() >= 7) {
                const int idx = key[5] - '0';
                if (idx >= 0 && idx < 8) {
                    const std::string suffix = key.substr(6);
                    if (suffix == "Label") {
                        config.osk.macros[static_cast<std::size_t>(idx)].label = val;
                    } else if (suffix == "Text") {
                        config.osk.macros[static_cast<std::size_t>(idx)].text = val;
                    }
                }
            }
        } else if (section == "System") {
            if (key == "UseHardwareScanCodes") {
                config.useHardwareScanCodes = (val == "1" || val == "true");
            } else if (key == "StartMinimizedToTray") {
                config.startMinimizedToTray = (val == "1" || val == "true");
            } else if (key == "DarkMangaTheme") {
                config.darkMangaTheme = (val == "1" || val == "true");
            } else if (key == "ShiftModifier") {
                int idx = -1;
                if (TryParseInt(val, idx)) {
                    config.desktopProfile.shiftModifier = (idx >= 0 && idx < static_cast<int>(ControllerInput::Count)) ? idx : -1;
                }
            } else if (key == "ActivePreset") {
                config.desktopProfile.presetName = val;
            }
        } else if (section == "DesktopPrimaryBindings" || section == "PrimaryBindings" ||
                   section == "DesktopShiftBindings" || section == "ShiftBindings" ||
                   section == "GamePrimaryBindings" || section == "GameKeymap" ||
                   section == "GameShiftBindings") {
            auto& target = (section == "DesktopPrimaryBindings" || section == "PrimaryBindings")
                ? config.desktopProfile.primaryBindings
                : ((section == "DesktopShiftBindings" || section == "ShiftBindings")
                    ? config.desktopProfile.shiftBindings
                    : ((section == "GamePrimaryBindings" || section == "GameKeymap")
                        ? config.gameProfile.primaryBindings
                        : config.gameProfile.shiftBindings));
            for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
                if (key == GetControllerInputIniKey(static_cast<ControllerInput>(i))) {
                    target[i] = DeserializeBinding(val);
                    break;
                }
            }
        }
    }

    SanitizeConfig(config);
}

void SaveConfigToIni(const VicariusConfig& config) {
    VicariusConfig safeConfig = config;
    SanitizeConfig(safeConfig);

    const std::filesystem::path iniPath = GetIniFilePath();
    std::filesystem::path tmpPath = iniPath;
    tmpPath += L".tmp";

    {
        std::ofstream file(tmpPath, std::ios::trunc);
        if (!file.is_open()) {
            return;
        }

        file << "[Cursor]\n";
        file << "CursorSpeed=" << safeConfig.cursorSpeed << "\n";
        file << "AccelCurve=" << safeConfig.accelCurve << "\n";
        file << "InnerDeadzone=" << safeConfig.innerDeadzone << "\n";
        file << "OuterThreshold=" << safeConfig.outerThreshold << "\n";
        file << "SniperMultiplier=" << safeConfig.sniperMultiplier << "\n\n";

        file << "[Calibration]\n";
        file << "LeftOffsetX=" << safeConfig.leftOffsetX << "\n";
        file << "LeftOffsetY=" << safeConfig.leftOffsetY << "\n";
        file << "RightOffsetX=" << safeConfig.rightOffsetX << "\n";
        file << "RightOffsetY=" << safeConfig.rightOffsetY << "\n";
        file << "TriggerPressThreshold=" << safeConfig.triggerPressThreshold << "\n";
        file << "TriggerHysteresis=" << safeConfig.triggerHysteresis << "\n";
        file << "RightStickScrollSpeed=" << safeConfig.rightStickScrollSpeed << "\n\n";

        file << "[GameSettings]\n";
        file << "LookSensitivity=" << safeConfig.gameLookSensitivity << "\n";
        file << "LookCurve=" << safeConfig.gameLookCurve << "\n";
        file << "PollingHz=" << safeConfig.gamePollingHz << "\n\n";

        file << "[Chords]\n";
        file << "Pause=" << SerializeChord(safeConfig.chordPause) << "\n";
        file << "ModeSwitch=" << SerializeChord(safeConfig.chordMode) << "\n";
        file << "SwapSticks=" << SerializeChord(safeConfig.chordSwapSticks) << "\n";
        file << "OnScreenKeyboard=" << SerializeChord(safeConfig.chordOsk) << "\n\n";

        file << "[OSK]\n";
        file << "Engine=" << static_cast<int>(safeConfig.osk.engine) << "\n";
        file << "Scale=" << safeConfig.osk.scale << "\n";
        file << "Opacity=" << safeConfig.osk.opacity << "\n";
        file << "DockPosition=" << static_cast<int>(safeConfig.osk.dockPosition) << "\n";
        file << "AutoCloseOnEnter=" << (safeConfig.osk.autoCloseOnEnter ? 1 : 0) << "\n";
        file << "PosX=" << safeConfig.osk.posX << "\n";
        file << "PosY=" << safeConfig.osk.posY << "\n";
        for (std::size_t i = 0; i < safeConfig.osk.macros.size(); ++i) {
            file << "Macro" << i << "Label=" << safeConfig.osk.macros[i].label << "\n";
            file << "Macro" << i << "Text=" << safeConfig.osk.macros[i].text << "\n";
        }
        file << "\n";

        file << "[System]\n";
        file << "UseHardwareScanCodes=" << (safeConfig.useHardwareScanCodes ? 1 : 0) << "\n";
        file << "StartMinimizedToTray=" << (safeConfig.startMinimizedToTray ? 1 : 0) << "\n";
        file << "DarkMangaTheme=" << (safeConfig.darkMangaTheme ? 1 : 0) << "\n\n";

        file << "[DesktopProfile]\n";
        file << "ShiftModifier=" << safeConfig.desktopProfile.shiftModifier << "\n";
        file << "PresetName=" << safeConfig.desktopProfile.presetName << "\n\n";
        WriteStickSection(file, "DesktopLeftStick", safeConfig.desktopProfile.leftStick);
        WriteStickSection(file, "DesktopRightStick", safeConfig.desktopProfile.rightStick);

        file << "[DesktopPrimaryBindings]\n";
        for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
            file << GetControllerInputIniKey(static_cast<ControllerInput>(i))
                 << "=" << SerializeBinding(safeConfig.desktopProfile.primaryBindings[i]) << "\n";
        }
        file << "\n[DesktopShiftBindings]\n";
        for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
            file << GetControllerInputIniKey(static_cast<ControllerInput>(i))
                 << "=" << SerializeBinding(safeConfig.desktopProfile.shiftBindings[i]) << "\n";
        }

        file << "\n[GameProfile]\n";
        file << "ShiftModifier=" << safeConfig.gameProfile.shiftModifier << "\n";
        file << "PresetName=" << safeConfig.gameProfile.presetName << "\n\n";
        WriteStickSection(file, "GameLeftStick", safeConfig.gameProfile.leftStick);
        WriteStickSection(file, "GameRightStick", safeConfig.gameProfile.rightStick);

        file << "[GamePrimaryBindings]\n";
        for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
            file << GetControllerInputIniKey(static_cast<ControllerInput>(i))
                 << "=" << SerializeBinding(safeConfig.gameProfile.primaryBindings[i]) << "\n";
        }
        file << "\n[GameShiftBindings]\n";
        for (std::size_t i = 0; i < static_cast<std::size_t>(ControllerInput::Count); ++i) {
            file << GetControllerInputIniKey(static_cast<ControllerInput>(i))
                 << "=" << SerializeBinding(safeConfig.gameProfile.shiftBindings[i]) << "\n";
        }

        file.flush();
        if (!file.good()) {
            return;
        }
    }

    if (!MoveFileExW(tmpPath.c_str(), iniPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::error_code ec;
        std::filesystem::rename(tmpPath, iniPath, ec);
    }
}
