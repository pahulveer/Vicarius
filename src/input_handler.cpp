#include "input_handler.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
float NormalizeStickAxis(Sint16 raw) noexcept {
    constexpr float kMaxAxis = 32767.0f;
    return std::clamp(static_cast<float>(raw) / kMaxAxis, -1.0f, 1.0f);
}

float NormalizeTriggerAxis(Sint16 raw) noexcept {
    constexpr float kMaxAxis = 32767.0f;
    return std::clamp(static_cast<float>(raw) / kMaxAxis, 0.0f, 1.0f);
}

constexpr std::array<WORD, 4> kWasdVks = {'W', 'S', 'A', 'D'};
constexpr std::array<WORD, 4> kArrowVks = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT};
}  // namespace

InputHandler::InputHandler(
    PauseCallback onPauseChanged,
    ModeCallback onModeChanged,
    ConfigCallback onConfigChanged
)
    : onPauseChanged_(std::move(onPauseChanged)),
      onModeChanged_(std::move(onModeChanged)),
      onConfigChanged_(std::move(onConfigChanged)) {}

InputHandler::~InputHandler() {
    ReleaseAllHeldInputs();
    for (auto& [id, gamepad] : gamepads_) {
        if (gamepad != nullptr) {
            SDL_CloseGamepad(gamepad);
        }
    }
    gamepads_.clear();
    if (initialized_) {
        SDL_Quit();
        initialized_ = false;
    }
}

bool InputHandler::Initialize() {
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_HIDAPI, "1");
    SDL_SetHint(SDL_HINT_JOYSTICK_WGI, "0");

    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        return false;
    }
    initialized_ = true;
    return true;
}

void InputHandler::SetConfig(const VicariusConfig& config) {
    VicariusConfig sanitized = config;
    SanitizeConfig(sanitized);

    bool releaseStick0 = false;
    bool releaseStick1 = false;
    bool useScanCodes = true;
    {
        std::lock_guard<std::mutex> lock(configMutex_);
        const ProfileConfig& oldProf = GetActiveProfile();
        const ProfileConfig& newProf = (mode_ == AppMode::Game) ? sanitized.gameProfile : sanitized.desktopProfile;

        releaseStick0 = !(oldProf.leftStick == newProf.leftStick);
        releaseStick1 = !(oldProf.rightStick == newProf.rightStick);
        useScanCodes = config_.useHardwareScanCodes;

        for (std::size_t i = 0; i < kInputCount; ++i) {
            if (logicalHeld_[i]) {
                const ActionBinding& nextBinding = shiftActive_ ? newProf.shiftBindings[i] : newProf.primaryBindings[i];
                if (activeBindings_[i] != nextBinding) {
                    SendBinding(activeBindings_[i], false, useScanCodes);
                    activeBindings_[i] = ActionBinding{};
                    logicalHeld_[i] = false;
                    toggleLatched_[i] = false;
                }
            }
        }

        config_ = std::move(sanitized);
    }

    if (releaseStick0) {
        ReleaseStickState(0);
    }
    if (releaseStick1) {
        ReleaseStickState(1);
    }
}

VicariusConfig InputHandler::GetConfig() const {
    std::lock_guard<std::mutex> lock(configMutex_);
    return config_;
}

void InputHandler::SetPaused(bool paused) {
    if (paused_ == paused) {
        return;
    }
    paused_ = paused;
    if (paused_) {
        ReleaseAllHeldInputs();
    }
    if (onPauseChanged_) {
        onPauseChanged_(paused_);
    }
}

void InputHandler::TogglePaused() {
    SetPaused(!paused_);
}

void InputHandler::SetMode(AppMode mode) {
    if (mode_ == mode) {
        return;
    }
    ReleaseAllHeldInputs();
    mode_ = mode;
    if (onModeChanged_) {
        onModeChanged_(mode_);
    }
}

void InputHandler::ToggleMode() {
    SetMode(mode_ == AppMode::Desktop ? AppMode::Game : AppMode::Desktop);
}

void InputHandler::SetOskCallbacks(OskToggleCallback onToggle, OskInputCallback onInput) {
    onOskToggle_ = std::move(onToggle);
    onOskInput_ = std::move(onInput);
}

void InputHandler::SetOskActive(bool active) {
    if (oskActive_ == active) {
        return;
    }
    oskActive_ = active;
    if (oskActive_) {
        ReleaseAllHeldInputs();
        oskWaitReleaseMask_ = 0;
    } else {
        oskWaitReleaseMask_ = liveButtonMask_;
        prevInputState_ = liveInputState_;
    }
}

void InputHandler::StartStickZeroing() {
    zeroing_ = true;
    zeroStartTicks_ = SDL_GetTicks();
    zeroSumLX_ = 0.0;
    zeroSumLY_ = 0.0;
    zeroSumRX_ = 0.0;
    zeroSumRY_ = 0.0;
    zeroSamples_ = 0;
}

float InputHandler::GetZeroProgress() const noexcept {
    if (!zeroing_) {
        return 0.0f;
    }
    const Uint64 elapsed = SDL_GetTicks() - zeroStartTicks_;
    return std::clamp(static_cast<float>(elapsed) / static_cast<float>(kZeroDurationMs), 0.0f, 1.0f);
}

bool InputHandler::IsControllerConnected() const {
    return GetActiveGamepad() != nullptr;
}

std::string InputHandler::GetConnectedGamepadName() const {
    SDL_Gamepad* gp = GetActiveGamepad();
    if (gp == nullptr) {
        return "NO CONTROLLER";
    }
    const char* name = SDL_GetGamepadName(gp);
    return name != nullptr ? std::string(name) : std::string("Generic Gamepad");
}

BatteryStatus InputHandler::GetBatteryStatus() const {
    return batteryTracker_.GetStatus();
}

void InputHandler::ForceRefreshBattery() {
    batteryTracker_.ForceRefresh(GetActiveGamepad());
}

bool InputHandler::IsInputPressed(ControllerInput input) const noexcept {
    return liveInputState_[static_cast<std::size_t>(input)];
}

bool InputHandler::IsInputLatched(ControllerInput input) const noexcept {
    return toggleLatched_[static_cast<std::size_t>(input)];
}

void InputHandler::Update() {
    if (!initialized_) {
        return;
    }

    const auto now = std::chrono::steady_clock::now();
    float dt = 0.008f;
    if (hasLastTickTime_) {
        dt = std::chrono::duration<float>(now - lastTickTime_).count();
    }
    hasLastTickTime_ = true;
    lastTickTime_ = now;
    dt = std::clamp(dt, 0.0005f, 0.05f);

    ProcessEvents();

    SDL_Gamepad* gamepad = GetActiveGamepad();
    if (gamepad == nullptr) {
        prevPauseChordPressed_ = false;
        prevModeChordPressed_ = false;
        prevSwapChordPressed_ = false;
        prevOskChordPressed_ = false;
        oskWaitReleaseMask_ = 0;
        shiftActive_ = false;
        sniperActive_ = false;
        rawLeftX_ = rawLeftY_ = calLeftX_ = calLeftY_ = 0.0f;
        rawRightX_ = rawRightY_ = calRightX_ = calRightY_ = 0.0f;
        leftTrigger_ = rightTrigger_ = 0.0f;
        ltTriggerState_ = rtTriggerState_ = false;
        liveButtonMask_ = 0;
        liveInputState_.fill(false);
        ReleaseAllHeldInputs();
        return;
    }

    batteryTracker_.Update(gamepad, SDL_GetTicks());
    ProcessGamepad(gamepad, dt);
}

void InputHandler::ProcessEvents() {
    SDL_Event event{};
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_GAMEPAD_ADDED) {
            const SDL_JoystickID id = event.gdevice.which;
            if (!gamepads_.contains(id)) {
                if (SDL_Gamepad* gp = SDL_OpenGamepad(id); gp != nullptr) {
                    gamepads_.emplace(id, gp);
                    if (GetActiveGamepad() == gp) {
                        batteryTracker_.OnGamepadAdded(gp);
                    }
                }
            }
        } else if (event.type == SDL_EVENT_JOYSTICK_BATTERY_UPDATED) {
            batteryTracker_.OnBatteryUpdated(
                event.jbattery.which,
                event.jbattery.state,
                event.jbattery.percent,
                GetActiveGamepad()
            );
        } else if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
            const SDL_JoystickID id = event.gdevice.which;
            if (auto it = gamepads_.find(id); it != gamepads_.end()) {
                if (it->second != nullptr) {
                    SDL_CloseGamepad(it->second);
                }
                gamepads_.erase(it);
            }
            if (gamepads_.empty()) {
                ReleaseAllHeldInputs();
            }
            batteryTracker_.OnGamepadRemoved(id, GetActiveGamepad());
        }
    }
}

SDL_Gamepad* InputHandler::GetActiveGamepad() const {
    for (const auto& [id, gp] : gamepads_) {
        if (gp != nullptr && SDL_GamepadConnected(gp)) {
            return gp;
        }
    }
    return nullptr;
}

void InputHandler::ProcessGamepad(SDL_Gamepad* gamepad, float dt) {
    VicariusConfig cfg;
    {
        std::lock_guard<std::mutex> lock(configMutex_);
        cfg = config_;
    }

    rawLeftX_ = NormalizeStickAxis(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTX));
    rawLeftY_ = NormalizeStickAxis(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFTY));
    rawRightX_ = NormalizeStickAxis(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTX));
    rawRightY_ = NormalizeStickAxis(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHTY));

    if (zeroing_) {
        UpdateCalibrationSampling();
        std::lock_guard<std::mutex> lock(configMutex_);
        cfg.leftOffsetX = config_.leftOffsetX;
        cfg.leftOffsetY = config_.leftOffsetY;
        cfg.rightOffsetX = config_.rightOffsetX;
        cfg.rightOffsetY = config_.rightOffsetY;
    }

    const float offLX = std::clamp(cfg.leftOffsetX, -0.35f, 0.35f);
    const float offLY = std::clamp(cfg.leftOffsetY, -0.35f, 0.35f);
    const float offRX = std::clamp(cfg.rightOffsetX, -0.35f, 0.35f);
    const float offRY = std::clamp(cfg.rightOffsetY, -0.35f, 0.35f);

    calLeftX_ = std::clamp(rawLeftX_ - offLX, -1.0f, 1.0f);
    calLeftY_ = std::clamp(rawLeftY_ - offLY, -1.0f, 1.0f);
    calRightX_ = std::clamp(rawRightX_ - offRX, -1.0f, 1.0f);
    calRightY_ = std::clamp(rawRightY_ - offRY, -1.0f, 1.0f);

    rightTrigger_ = NormalizeTriggerAxis(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER));
    leftTrigger_ = NormalizeTriggerAxis(SDL_GetGamepadAxis(gamepad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER));

    const float releaseThresh = std::max(0.02f, cfg.triggerPressThreshold - cfg.triggerHysteresis);
    rtTriggerState_ = rtTriggerState_ ? (rightTrigger_ >= releaseThresh) : (rightTrigger_ >= cfg.triggerPressThreshold);
    ltTriggerState_ = ltTriggerState_ ? (leftTrigger_ >= releaseThresh) : (leftTrigger_ >= cfg.triggerPressThreshold);

    liveInputState_[static_cast<std::size_t>(ControllerInput::RightTrigger)] = rtTriggerState_;
    liveInputState_[static_cast<std::size_t>(ControllerInput::LeftTrigger)] = ltTriggerState_;
    liveInputState_[static_cast<std::size_t>(ControllerInput::RightBumper)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER);
    liveInputState_[static_cast<std::size_t>(ControllerInput::LeftBumper)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER);
    liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonA)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_SOUTH);
    liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonB)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_EAST);
    liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonX)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_WEST);
    liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonY)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_NORTH);
    liveInputState_[static_cast<std::size_t>(ControllerInput::DpadUp)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_UP);
    liveInputState_[static_cast<std::size_t>(ControllerInput::DpadDown)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_DOWN);
    liveInputState_[static_cast<std::size_t>(ControllerInput::DpadLeft)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_LEFT);
    liveInputState_[static_cast<std::size_t>(ControllerInput::DpadRight)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_DPAD_RIGHT);
    liveInputState_[static_cast<std::size_t>(ControllerInput::LeftStickClick)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_LEFT_STICK);
    liveInputState_[static_cast<std::size_t>(ControllerInput::RightStickClick)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_RIGHT_STICK);
    liveInputState_[static_cast<std::size_t>(ControllerInput::Start)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_START);
    liveInputState_[static_cast<std::size_t>(ControllerInput::Back)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_BACK);
    liveInputState_[static_cast<std::size_t>(ControllerInput::Guide)] = SDL_GetGamepadButton(gamepad, SDL_GAMEPAD_BUTTON_GUIDE);

    std::uint32_t mask = 0;
    for (std::size_t i = 0; i < kInputCount; ++i) {
        if (liveInputState_[i]) {
            mask |= (1u << i);
        }
    }
    liveButtonMask_ = mask;

    // Customizable System Chords
    if (!suppressChords_) {
        const bool pauseChord = (cfg.chordPause.buttonMask != 0) && ((mask & cfg.chordPause.buttonMask) == cfg.chordPause.buttonMask);
        if (pauseChord && !prevPauseChordPressed_) {
            TogglePaused();
        }
        prevPauseChordPressed_ = pauseChord;

        const bool modeChord = (cfg.chordMode.buttonMask != 0) && ((mask & cfg.chordMode.buttonMask) == cfg.chordMode.buttonMask);
        if (modeChord && !prevModeChordPressed_) {
            ToggleMode();
        }
        prevModeChordPressed_ = modeChord;

        const bool swapChord = (cfg.chordSwapSticks.buttonMask != 0) && ((mask & cfg.chordSwapSticks.buttonMask) == cfg.chordSwapSticks.buttonMask);
        if (swapChord && !prevSwapChordPressed_) {
            ReleaseAllHeldInputs();
            VicariusConfig updatedCfg;
            {
                std::lock_guard<std::mutex> lock(configMutex_);
                if (mode_ == AppMode::Game) {
                    config_.gameProfile.SwapSticks();
                    config_.gameProfile.presetName = "CUSTOM";
                } else {
                    config_.desktopProfile.SwapSticks();
                    config_.desktopProfile.presetName = "CUSTOM";
                }
                updatedCfg = config_;
                cfg = config_;
            }
            if (onConfigChanged_) {
                onConfigChanged_(updatedCfg);
            }
        }
        prevSwapChordPressed_ = swapChord;

        const bool oskChord = (cfg.chordOsk.buttonMask != 0) && ((mask & cfg.chordOsk.buttonMask) == cfg.chordOsk.buttonMask);
        if (oskChord && !prevOskChordPressed_) {
            if (onOskToggle_) {
                onOskToggle_();
            }
        }
        prevOskChordPressed_ = oskChord;
    }

    if (oskActive_) {
        if (onOskInput_) {
            OskGamepadState oskState{};
            oskState.leftStickX = calLeftX_;
            oskState.leftStickY = calLeftY_;
            oskState.dpadUp = liveInputState_[static_cast<std::size_t>(ControllerInput::DpadUp)];
            oskState.dpadDown = liveInputState_[static_cast<std::size_t>(ControllerInput::DpadDown)];
            oskState.dpadLeft = liveInputState_[static_cast<std::size_t>(ControllerInput::DpadLeft)];
            oskState.dpadRight = liveInputState_[static_cast<std::size_t>(ControllerInput::DpadRight)];
            oskState.buttonA = liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonA)];
            oskState.buttonB = liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonB)];
            oskState.buttonX = liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonX)];
            oskState.buttonY = liveInputState_[static_cast<std::size_t>(ControllerInput::ButtonY)];
            oskState.leftBumper = liveInputState_[static_cast<std::size_t>(ControllerInput::LeftBumper)];
            oskState.rightBumper = liveInputState_[static_cast<std::size_t>(ControllerInput::RightBumper)];
            oskState.leftTrigger = liveInputState_[static_cast<std::size_t>(ControllerInput::LeftTrigger)];
            oskState.rightTrigger = liveInputState_[static_cast<std::size_t>(ControllerInput::RightTrigger)];
            oskState.start = liveInputState_[static_cast<std::size_t>(ControllerInput::Start)];
            onOskInput_(oskState, SDL_GetTicks());
        }
        return;
    }

    if (oskWaitReleaseMask_ != 0) {
        oskWaitReleaseMask_ &= mask;
    }

    if (paused_) {
        return;
    }

    const ProfileConfig& profile = (mode_ == AppMode::Game) ? cfg.gameProfile : cfg.desktopProfile;

    // Determine Shift Layer (either via profile.shiftModifier or any pressed ShiftLayer binding)
    bool useShift = (profile.shiftModifier >= 0 &&
                     profile.shiftModifier < static_cast<int>(ControllerInput::Count) &&
                     liveInputState_[static_cast<std::size_t>(profile.shiftModifier)]);
    if (!useShift) {
        for (std::size_t i = 0; i < kInputCount; ++i) {
            if (liveInputState_[i] && profile.primaryBindings[i].kind == BindingKind::ShiftLayer) {
                useShift = true;
                break;
            }
        }
    }
    shiftActive_ = useShift;

    sniperActive_ = false;
    for (std::size_t i = 0; i < kInputCount; ++i) {
        if (static_cast<int>(i) == profile.shiftModifier) {
            if (logicalHeld_[i]) {
                SendBinding(activeBindings_[i], false, cfg.useHardwareScanCodes);
                logicalHeld_[i] = false;
                toggleLatched_[i] = false;
                activeBindings_[i] = ActionBinding{};
            }
            prevInputState_[i] = liveInputState_[i];
            continue;
        }
        const bool effectivePressed = liveInputState_[i] && ((oskWaitReleaseMask_ & (1u << i)) == 0);
        UpdateInputSlot(static_cast<ControllerInput>(i), effectivePressed, profile, useShift, cfg.useHardwareScanCodes);
        if (logicalHeld_[i] && activeBindings_[i].kind == BindingKind::SniperMode) {
            sniperActive_ = true;
        }
    }

    ProcessStick(0, calLeftX_, calLeftY_, profile.leftStick, cfg, dt);
    ProcessStick(1, calRightX_, calRightY_, profile.rightStick, cfg, dt);
}

void InputHandler::UpdateCalibrationSampling() {
    zeroSumLX_ += static_cast<double>(rawLeftX_);
    zeroSumLY_ += static_cast<double>(rawLeftY_);
    zeroSumRX_ += static_cast<double>(rawRightX_);
    zeroSumRY_ += static_cast<double>(rawRightY_);
    ++zeroSamples_;

    if (SDL_GetTicks() - zeroStartTicks_ >= kZeroDurationMs && zeroSamples_ > 0) {
        const double inv = 1.0 / static_cast<double>(zeroSamples_);
        VicariusConfig updatedCfg;
        {
            std::lock_guard<std::mutex> lock(configMutex_);
            config_.leftOffsetX = std::clamp(static_cast<float>(zeroSumLX_ * inv), -0.35f, 0.35f);
            config_.leftOffsetY = std::clamp(static_cast<float>(zeroSumLY_ * inv), -0.35f, 0.35f);
            config_.rightOffsetX = std::clamp(static_cast<float>(zeroSumRX_ * inv), -0.35f, 0.35f);
            config_.rightOffsetY = std::clamp(static_cast<float>(zeroSumRY_ * inv), -0.35f, 0.35f);
            updatedCfg = config_;
        }
        zeroing_ = false;

        if (onConfigChanged_) {
            onConfigChanged_(updatedCfg);
        }
    }
}

void InputHandler::ComputeStickVector(
    float x,
    float y,
    float curve,
    float innerDeadzone,
    float outerThreshold,
    float& outX,
    float& outY
) const {
    const float dz = std::clamp(innerDeadzone, 0.02f, 0.45f);
    const float outer = std::clamp(outerThreshold, dz + 0.10f, 1.00f);
    const float safeCurve = std::clamp(curve, 1.0f, 3.5f);

    const float mag = std::sqrt(x * x + y * y);
    if (!std::isfinite(mag) || mag < dz) {
        outX = 0.0f;
        outY = 0.0f;
        return;
    }

    const float clampedMag = std::min(mag, outer);
    const float denom = std::max(outer - dz, 0.10f);
    const float scaledMag = std::clamp((clampedMag - dz) / denom, 0.0f, 1.0f);
    const float curvedMag = std::pow(scaledMag, safeCurve);

    outX = (x / mag) * curvedMag;
    outY = (y / mag) * curvedMag;
    if (!std::isfinite(outX) || !std::isfinite(outY)) {
        outX = 0.0f;
        outY = 0.0f;
    }
}

void InputHandler::ProcessStick(
    int stickIdx,
    float rawCalX,
    float rawCalY,
    const StickConfig& sc,
    const VicariusConfig& cfg,
    float dt
) {
    StickRuntimeState& state = stickRuntime_[static_cast<std::size_t>(stickIdx)];
    if (!std::isfinite(state.remX) || !std::isfinite(state.remY)) {
        state.remX = 0.0f;
        state.remY = 0.0f;
    }
    if (!std::isfinite(state.scrollRemX) || !std::isfinite(state.scrollRemY)) {
        state.scrollRemX = 0.0f;
        state.scrollRemY = 0.0f;
    }

    const float x = sc.invertX ? -rawCalX : rawCalX;
    const float y = sc.invertY ? -rawCalY : rawCalY;
    const float mag = std::sqrt(x * x + y * y);

    // Outer-Ring Binding with hysteresis
    if (sc.outerRingEnabled && sc.outerRingBinding.kind != BindingKind::Disabled) {
        const float releaseThresh = std::max(0.10f, sc.outerRingThreshold - 0.06f);
        if (!state.outerRingHeld && mag >= sc.outerRingThreshold) {
            state.outerRingHeld = true;
            state.activeOuterRingBinding = sc.outerRingBinding;
            SendBinding(state.activeOuterRingBinding, true, cfg.useHardwareScanCodes);
        } else if (state.outerRingHeld && mag < releaseThresh) {
            SendBinding(state.activeOuterRingBinding, false, cfg.useHardwareScanCodes);
            state.outerRingHeld = false;
            state.activeOuterRingBinding = ActionBinding{};
        }
    } else if (state.outerRingHeld) {
        SendBinding(state.activeOuterRingBinding, false, cfg.useHardwareScanCodes);
        state.outerRingHeld = false;
        state.activeOuterRingBinding = ActionBinding{};
    }

    const float sensMult = std::clamp(sc.sensitivityMultiplier, 0.20f, 3.00f);

    switch (sc.role) {
        case StickRole::MouseCursor: {
            float vecX = 0.0f;
            float vecY = 0.0f;
            ComputeStickVector(x, y, cfg.accelCurve, cfg.innerDeadzone, cfg.outerThreshold, vecX, vecY);
            if (vecX == 0.0f && vecY == 0.0f) {
                state.remX = state.remY = 0.0f;
                return;
            }
            const float cursorSpd = std::clamp(cfg.cursorSpeed, 50.0f, 3000.0f);
            const float sniperMult = sniperActive_ ? std::clamp(cfg.sniperMultiplier, 0.15f, 0.60f) : 1.0f;
            const float effectiveSpeedPxPerSec = cursorSpd * sensMult * sniperMult;
            state.remX += vecX * effectiveSpeedPxPerSec * dt;
            state.remY += vecY * effectiveSpeedPxPerSec * dt;
            if (!std::isfinite(state.remX) || !std::isfinite(state.remY)) {
                state.remX = state.remY = 0.0f;
                return;
            }
            const int dx = static_cast<int>(std::trunc(state.remX));
            const int dy = static_cast<int>(std::trunc(state.remY));
            state.remX -= static_cast<float>(dx);
            state.remY -= static_cast<float>(dy);
            if (dx != 0 || dy != 0) {
                SendMouseMove(dx, dy);
            }
            break;
        }

        case StickRole::MouseLook: {
            float vecX = 0.0f;
            float vecY = 0.0f;
            ComputeStickVector(x, y, cfg.gameLookCurve, cfg.innerDeadzone, cfg.outerThreshold, vecX, vecY);
            if (vecX == 0.0f && vecY == 0.0f) {
                state.remX = state.remY = 0.0f;
                return;
            }
            const float lookSpd = std::clamp(cfg.gameLookSensitivity, 50.0f, 5000.0f);
            const float effectiveSpeedPxPerSec = lookSpd * sensMult;
            state.remX += vecX * effectiveSpeedPxPerSec * dt;
            state.remY += vecY * effectiveSpeedPxPerSec * dt;
            if (!std::isfinite(state.remX) || !std::isfinite(state.remY)) {
                state.remX = state.remY = 0.0f;
                return;
            }
            const int dx = static_cast<int>(std::trunc(state.remX));
            const int dy = static_cast<int>(std::trunc(state.remY));
            state.remX -= static_cast<float>(dx);
            state.remY -= static_cast<float>(dy);
            if (dx != 0 || dy != 0) {
                SendMouseMove(dx, dy);
            }
            break;
        }

        case StickRole::SmoothScroll: {
            float vecX = 0.0f;
            float vecY = 0.0f;
            ComputeStickVector(x, y, cfg.accelCurve, cfg.innerDeadzone, cfg.outerThreshold, vecX, vecY);
            if (vecX == 0.0f && vecY == 0.0f) {
                state.scrollRemX = state.scrollRemY = 0.0f;
                return;
            }
            const float scrollPxPerSec = std::clamp(cfg.rightStickScrollSpeed, 1.0f, 25.0f) * sensMult * 250.0f;
            state.scrollRemY += (-vecY) * scrollPxPerSec * dt;
            state.scrollRemX += vecX * scrollPxPerSec * dt;
            if (!std::isfinite(state.scrollRemX) || !std::isfinite(state.scrollRemY)) {
                state.scrollRemX = state.scrollRemY = 0.0f;
                return;
            }
            const int wheelY = static_cast<int>(std::trunc(state.scrollRemY));
            const int wheelX = static_cast<int>(std::trunc(state.scrollRemX));
            state.scrollRemY -= static_cast<float>(wheelY);
            state.scrollRemX -= static_cast<float>(wheelX);
            if (wheelY != 0) SendMouseWheel(wheelY, false);
            if (wheelX != 0) SendMouseWheel(wheelX, true);
            break;
        }

        case StickRole::WASD:
        case StickRole::ArrowKeys:
        case StickRole::Custom4Way: {
            const float dz = std::clamp(cfg.innerDeadzone, 0.02f, 0.45f);
            std::array<bool, 4> desired = {false, false, false, false};  // Up, Down, Left, Right
            if (mag >= dz) {
                desired[0] = (y < -sc.activationThreshold);
                desired[1] = (y > sc.activationThreshold);
                desired[2] = (x < -sc.activationThreshold);
                desired[3] = (x > sc.activationThreshold);
            }

            for (std::size_t d = 0; d < 4; ++d) {
                if (desired[d] != state.dirHeld[d]) {
                    state.dirHeld[d] = desired[d];
                    if (sc.role == StickRole::WASD) {
                        SendKey(kWasdVks[d], desired[d], cfg.useHardwareScanCodes);
                    } else if (sc.role == StickRole::ArrowKeys) {
                        SendKey(kArrowVks[d], desired[d], cfg.useHardwareScanCodes);
                    } else {
                        if (desired[d]) {
                            state.activeDirBindings[d] = sc.custom4Way[d];
                            SendBinding(state.activeDirBindings[d], true, cfg.useHardwareScanCodes);
                        } else {
                            SendBinding(state.activeDirBindings[d], false, cfg.useHardwareScanCodes);
                            state.activeDirBindings[d] = ActionBinding{};
                        }
                    }
                }
            }
            break;
        }

        case StickRole::Disabled:
        case StickRole::Count:
            break;
    }
}

void InputHandler::ReleaseStickState(int stickIdx) {
    StickRuntimeState& state = stickRuntime_[static_cast<std::size_t>(stickIdx)];
    state.remX = state.remY = 0.0f;
    state.scrollRemX = state.scrollRemY = 0.0f;

    const ProfileConfig& prof = GetActiveProfile();
    const StickConfig& sc = (stickIdx == 0) ? prof.leftStick : prof.rightStick;

    for (std::size_t d = 0; d < 4; ++d) {
        if (state.dirHeld[d]) {
            state.dirHeld[d] = false;
            if (sc.role == StickRole::WASD) {
                SendKey(kWasdVks[d], false, config_.useHardwareScanCodes);
            } else if (sc.role == StickRole::ArrowKeys) {
                SendKey(kArrowVks[d], false, config_.useHardwareScanCodes);
            } else if (sc.role == StickRole::Custom4Way) {
                SendBinding(state.activeDirBindings[d], false, config_.useHardwareScanCodes);
                state.activeDirBindings[d] = ActionBinding{};
            } else {
                // Fallback: release both WASD and Arrows safely if role changed
                SendKey(kWasdVks[d], false, config_.useHardwareScanCodes);
                SendKey(kArrowVks[d], false, config_.useHardwareScanCodes);
                SendBinding(state.activeDirBindings[d], false, config_.useHardwareScanCodes);
                state.activeDirBindings[d] = ActionBinding{};
            }
        }
    }

    if (state.outerRingHeld) {
        state.outerRingHeld = false;
        SendBinding(state.activeOuterRingBinding, false, config_.useHardwareScanCodes);
        state.activeOuterRingBinding = ActionBinding{};
    }
}

void InputHandler::UpdateInputSlot(ControllerInput slot, bool pressed, const ProfileConfig& profile, bool useShiftLayer, bool useHardwareScanCodes) {
    const auto idx = static_cast<std::size_t>(slot);
    const Uint64 now = SDL_GetTicks();
    const ActionBinding& targetBinding = useShiftLayer ? profile.shiftBindings[idx] : profile.primaryBindings[idx];
    const bool rising = (pressed && !prevInputState_[idx]);
    const bool falling = (!pressed && prevInputState_[idx]);
    prevInputState_[idx] = pressed;

    if (targetBinding.activation == ActivationMode::Toggle) {
        if (rising) {
            toggleLatched_[idx] = !toggleLatched_[idx];
            if (toggleLatched_[idx]) {
                activeBindings_[idx] = targetBinding;
                logicalHeld_[idx] = true;
                SendBinding(activeBindings_[idx], true, useHardwareScanCodes);
            } else if (logicalHeld_[idx]) {
                SendBinding(activeBindings_[idx], false, useHardwareScanCodes);
                logicalHeld_[idx] = false;
                activeBindings_[idx] = ActionBinding{};
            }
        }
        return;
    }

    if (targetBinding.activation == ActivationMode::Repeat) {
        if (logicalHeld_[idx]) {
            SendBinding(activeBindings_[idx], false, useHardwareScanCodes);
            logicalHeld_[idx] = false;
            activeBindings_[idx] = ActionBinding{};
        }
        if (rising) {
            SendBinding(targetBinding, true, useHardwareScanCodes);
            SendBinding(targetBinding, false, useHardwareScanCodes);
            repeatStartTick_[idx] = now;
            lastRepeatTick_[idx] = now;
        } else if (pressed && (now - repeatStartTick_[idx] >= kRepeatInitialDelayMs) &&
                   (now - lastRepeatTick_[idx] >= kRepeatIntervalMs)) {
            SendBinding(targetBinding, true, useHardwareScanCodes);
            SendBinding(targetBinding, false, useHardwareScanCodes);
            lastRepeatTick_[idx] = now;
        }
        return;
    }

    // Default: ActivationMode::Hold
    if (rising) {
        activeBindings_[idx] = targetBinding;
        logicalHeld_[idx] = true;
        SendBinding(activeBindings_[idx], true, useHardwareScanCodes);
        lastRepeatTick_[idx] = now;
    } else if (falling) {
        if (logicalHeld_[idx]) {
            SendBinding(activeBindings_[idx], false, useHardwareScanCodes);
            logicalHeld_[idx] = false;
            activeBindings_[idx] = ActionBinding{};
        }
    } else if (pressed && logicalHeld_[idx]) {
        const BindingKind kind = activeBindings_[idx].kind;
        if ((kind == BindingKind::ScrollUp || kind == BindingKind::ScrollDown) &&
            (now - lastRepeatTick_[idx] >= kRepeatIntervalMs)) {
            SendBinding(activeBindings_[idx], true, useHardwareScanCodes);
            lastRepeatTick_[idx] = now;
        }
    }
}

void InputHandler::ReleaseAllHeldInputs() {
    shiftActive_ = false;
    sniperActive_ = false;

    for (std::size_t i = 0; i < kInputCount; ++i) {
        if (logicalHeld_[i]) {
            SendBinding(activeBindings_[i], false, config_.useHardwareScanCodes);
            logicalHeld_[i] = false;
            activeBindings_[i] = ActionBinding{};
        }
        toggleLatched_[i] = false;
        prevInputState_[i] = false;
    }

    ReleaseStickState(0);
    ReleaseStickState(1);
}

void InputHandler::SendMouseMove(int dx, int dy) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = dx;
    input.mi.dy = dy;
    input.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &input, sizeof(INPUT));
}

void InputHandler::SendMouseWheel(int delta, bool horizontal) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = horizontal ? MOUSEEVENTF_HWHEEL : MOUSEEVENTF_WHEEL;
    input.mi.mouseData = static_cast<DWORD>(delta);
    SendInput(1, &input, sizeof(INPUT));
}

void InputHandler::SendMouseButton(DWORD downFlag, DWORD upFlag, bool pressed) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = pressed ? downFlag : upFlag;
    SendInput(1, &input, sizeof(INPUT));
}

void InputHandler::SendMouseXButton(DWORD xButton, bool pressed) {
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dwFlags = pressed ? MOUSEEVENTF_XDOWN : MOUSEEVENTF_XUP;
    input.mi.mouseData = xButton;
    SendInput(1, &input, sizeof(INPUT));
}

bool InputHandler::IsExtendedVk(WORD vk) noexcept {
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
        case VK_MEDIA_PLAY_PAUSE:
        case VK_MEDIA_NEXT_TRACK:
        case VK_MEDIA_PREV_TRACK:
        case VK_VOLUME_UP:
        case VK_VOLUME_DOWN:
        case VK_VOLUME_MUTE:
            return true;
        default:
            return false;
    }
}

bool InputHandler::IsMediaOrVolumeVk(WORD vk) noexcept {
    switch (vk) {
        case VK_MEDIA_PLAY_PAUSE:
        case VK_MEDIA_NEXT_TRACK:
        case VK_MEDIA_PREV_TRACK:
        case VK_VOLUME_UP:
        case VK_VOLUME_DOWN:
        case VK_VOLUME_MUTE:
            return true;
        default:
            return false;
    }
}

void InputHandler::SendKey(WORD vk, bool pressed, bool useScanCodes) {
    if (vk == 0) {
        return;
    }

    INPUT input{};
    input.type = INPUT_KEYBOARD;
    const DWORD extFlag = IsExtendedVk(vk) ? KEYEVENTF_EXTENDEDKEY : 0;
    const DWORD upFlag = pressed ? 0 : KEYEVENTF_KEYUP;

    if (useScanCodes && !IsMediaOrVolumeVk(vk)) {
        const UINT scanCode = MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
        if (scanCode != 0) {
            input.ki.wVk = 0;
            input.ki.wScan = static_cast<WORD>(scanCode);
            input.ki.dwFlags = KEYEVENTF_SCANCODE | extFlag | upFlag;
            SendInput(1, &input, sizeof(INPUT));
            return;
        }
    }

    input.ki.wVk = vk;
    input.ki.dwFlags = extFlag | upFlag;
    SendInput(1, &input, sizeof(INPUT));
}

void InputHandler::SendBinding(const ActionBinding& binding, bool pressed, bool useScanCodes) {
    switch (binding.kind) {
        case BindingKind::Disabled:
        case BindingKind::SniperMode:
        case BindingKind::ShiftLayer:
            break;
        case BindingKind::MouseLeft:
            SendMouseButton(MOUSEEVENTF_LEFTDOWN, MOUSEEVENTF_LEFTUP, pressed);
            break;
        case BindingKind::MouseRight:
            SendMouseButton(MOUSEEVENTF_RIGHTDOWN, MOUSEEVENTF_RIGHTUP, pressed);
            break;
        case BindingKind::MouseMiddle:
            SendMouseButton(MOUSEEVENTF_MIDDLEDOWN, MOUSEEVENTF_MIDDLEUP, pressed);
            break;
        case BindingKind::MouseX1:
            SendMouseXButton(XBUTTON1, pressed);
            break;
        case BindingKind::MouseX2:
            SendMouseXButton(XBUTTON2, pressed);
            break;
        case BindingKind::ScrollUp:
            if (pressed) SendMouseWheel(WHEEL_DELTA, false);
            break;
        case BindingKind::ScrollDown:
            if (pressed) SendMouseWheel(-WHEEL_DELTA, false);
            break;
        case BindingKind::KeyCombo: {
            if (pressed) {
                if ((binding.modifiers & ModCtrl) != 0) SendKey(VK_LCONTROL, true, useScanCodes);
                if ((binding.modifiers & ModShift) != 0) SendKey(VK_LSHIFT, true, useScanCodes);
                if ((binding.modifiers & ModAlt) != 0) SendKey(VK_LMENU, true, useScanCodes);
                if ((binding.modifiers & ModWin) != 0) SendKey(VK_LWIN, true, useScanCodes);
                SendKey(binding.vk, true, useScanCodes);
            } else {
                SendKey(binding.vk, false, useScanCodes);
                if ((binding.modifiers & ModWin) != 0) SendKey(VK_LWIN, false, useScanCodes);
                if ((binding.modifiers & ModAlt) != 0) SendKey(VK_LMENU, false, useScanCodes);
                if ((binding.modifiers & ModShift) != 0) SendKey(VK_LSHIFT, false, useScanCodes);
                if ((binding.modifiers & ModCtrl) != 0) SendKey(VK_LCONTROL, false, useScanCodes);
            }
            break;
        }
        case BindingKind::MediaPlayPause:
            SendKey(VK_MEDIA_PLAY_PAUSE, pressed, false);
            break;
        case BindingKind::MediaNext:
            SendKey(VK_MEDIA_NEXT_TRACK, pressed, false);
            break;
        case BindingKind::MediaPrev:
            SendKey(VK_MEDIA_PREV_TRACK, pressed, false);
            break;
        case BindingKind::VolumeUp:
            SendKey(VK_VOLUME_UP, pressed, false);
            break;
        case BindingKind::VolumeDown:
            SendKey(VK_VOLUME_DOWN, pressed, false);
            break;
        case BindingKind::VolumeMute:
            SendKey(VK_VOLUME_MUTE, pressed, false);
            break;
        case BindingKind::OpenStartMenu:
            SendKey(VK_LWIN, pressed, useScanCodes);
            break;
        case BindingKind::Count:
            break;
    }
}
