#pragma once

#include "battery_tracker.h"
#include "config.h"
#include "manga_osk.h"

#include <SDL3/SDL.h>
#include <windows.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>

class InputHandler {
public:
    using PauseCallback = std::function<void(bool)>;
    using ModeCallback = std::function<void(AppMode)>;
    using ConfigCallback = std::function<void(const VicariusConfig&)>;
    using OskToggleCallback = std::function<void()>;
    using OskInputCallback = std::function<void(const OskGamepadState&, std::uint64_t)>;

    explicit InputHandler(
        PauseCallback onPauseChanged = nullptr,
        ModeCallback onModeChanged = nullptr,
        ConfigCallback onConfigChanged = nullptr
    );
    ~InputHandler();

    InputHandler(const InputHandler&) = delete;
    InputHandler& operator=(const InputHandler&) = delete;

    [[nodiscard]] bool Initialize();
    void Update();

    void SetConfig(const VicariusConfig& config);
    [[nodiscard]] VicariusConfig GetConfig() const;

    void SetPaused(bool paused);
    void TogglePaused();
    [[nodiscard]] bool IsPaused() const noexcept { return paused_; }

    void SetMode(AppMode mode);
    void ToggleMode();
    [[nodiscard]] AppMode GetMode() const noexcept { return mode_; }

    void StartStickZeroing();
    [[nodiscard]] bool IsZeroing() const noexcept { return zeroing_; }
    [[nodiscard]] float GetZeroProgress() const noexcept;

    void SetSuppressChords(bool suppress) noexcept { suppressChords_ = suppress; }
    [[nodiscard]] std::uint32_t GetLiveButtonMask() const noexcept { return liveButtonMask_; }

    void SetOskCallbacks(OskToggleCallback onToggle, OskInputCallback onInput);
    void SetOskActive(bool active);
    [[nodiscard]] bool IsOskActive() const noexcept { return oskActive_; }

    [[nodiscard]] bool IsControllerConnected() const;
    [[nodiscard]] std::string GetConnectedGamepadName() const;

    [[nodiscard]] BatteryStatus GetBatteryStatus() const;
    void ForceRefreshBattery();
    void ReleaseAllHeldInputs();

    [[nodiscard]] float GetRawLeftX() const noexcept { return rawLeftX_; }
    [[nodiscard]] float GetRawLeftY() const noexcept { return rawLeftY_; }
    [[nodiscard]] float GetCalLeftX() const noexcept { return calLeftX_; }
    [[nodiscard]] float GetCalLeftY() const noexcept { return calLeftY_; }

    [[nodiscard]] float GetRawRightX() const noexcept { return rawRightX_; }
    [[nodiscard]] float GetRawRightY() const noexcept { return rawRightY_; }
    [[nodiscard]] float GetCalRightX() const noexcept { return calRightX_; }
    [[nodiscard]] float GetCalRightY() const noexcept { return calRightY_; }

    [[nodiscard]] float GetLeftTriggerValue() const noexcept { return leftTrigger_; }
    [[nodiscard]] float GetRightTriggerValue() const noexcept { return rightTrigger_; }

    [[nodiscard]] bool IsInputPressed(ControllerInput input) const noexcept;
    [[nodiscard]] bool IsInputLatched(ControllerInput input) const noexcept;
    [[nodiscard]] bool IsShiftLayerActive() const noexcept { return shiftActive_; }
    [[nodiscard]] bool IsSniperActive() const noexcept { return sniperActive_; }
    [[nodiscard]] bool IsAutoSprintActive() const noexcept {
        return stickRuntime_[0].outerRingHeld || stickRuntime_[1].outerRingHeld;
    }

private:
    static constexpr std::size_t kInputCount = static_cast<std::size_t>(ControllerInput::Count);
    static constexpr Uint64 kZeroDurationMs = 400;
    static constexpr Uint64 kRepeatInitialDelayMs = 350;
    static constexpr Uint64 kRepeatIntervalMs = 80;

    struct StickRuntimeState {
        float remX{0.0f};
        float remY{0.0f};
        float scrollRemX{0.0f};
        float scrollRemY{0.0f};
        std::array<bool, 4> dirHeld{};
        std::array<ActionBinding, 4> activeDirBindings{};
        bool outerRingHeld{false};
        ActionBinding activeOuterRingBinding{};
    };

    void ProcessEvents();
    void ProcessGamepad(SDL_Gamepad* gamepad, float dt);
    void UpdateCalibrationSampling();
    void ComputeStickVector(
        float x,
        float y,
        float curve,
        float innerDeadzone,
        float outerThreshold,
        float& outX,
        float& outY
    ) const;

    void ProcessStick(int stickIdx, float calX, float calY, const StickConfig& sc, const VicariusConfig& cfg, float dt);
    void ReleaseStickState(int stickIdx);

    void UpdateInputSlot(ControllerInput slot, bool pressed, const ProfileConfig& profile, bool useShiftLayer, bool useHardwareScanCodes);

    [[nodiscard]] SDL_Gamepad* GetActiveGamepad() const;
    [[nodiscard]] const ProfileConfig& GetActiveProfile() const noexcept {
        return (mode_ == AppMode::Game) ? config_.gameProfile : config_.desktopProfile;
    }

    static void SendMouseMove(int dx, int dy);
    static void SendMouseWheel(int delta, bool horizontal);
    static void SendMouseButton(DWORD downFlag, DWORD upFlag, bool pressed);
    static void SendMouseXButton(DWORD xButton, bool pressed);
    static void SendKey(WORD vk, bool pressed, bool useScanCodes);
    static void SendBinding(const ActionBinding& binding, bool pressed, bool useScanCodes);
    static bool IsExtendedVk(WORD vk) noexcept;
    static bool IsMediaOrVolumeVk(WORD vk) noexcept;

    mutable std::mutex configMutex_;
    VicariusConfig config_;
    std::unordered_map<SDL_JoystickID, SDL_Gamepad*> gamepads_;
    BatteryTracker batteryTracker_;
    PauseCallback onPauseChanged_;
    ModeCallback onModeChanged_;
    ConfigCallback onConfigChanged_;
    OskToggleCallback onOskToggle_;
    OskInputCallback onOskInput_;

    bool hasLastTickTime_{false};
    std::chrono::steady_clock::time_point lastTickTime_{};

    bool initialized_{false};
    bool paused_{false};
    AppMode mode_{AppMode::Desktop};
    bool suppressChords_{false};
    bool oskActive_{false};
    std::uint32_t oskWaitReleaseMask_{0};
    bool prevPauseChordPressed_{false};
    bool prevModeChordPressed_{false};
    bool prevSwapChordPressed_{false};
    bool prevOskChordPressed_{false};
    bool shiftActive_{false};
    bool sniperActive_{false};

    // Stick calibration sampling
    bool zeroing_{false};
    Uint64 zeroStartTicks_{0};
    double zeroSumLX_{0.0};
    double zeroSumLY_{0.0};
    double zeroSumRX_{0.0};
    double zeroSumRY_{0.0};
    int zeroSamples_{0};

    // Live telemetry
    float rawLeftX_{0.0f}, rawLeftY_{0.0f};
    float calLeftX_{0.0f}, calLeftY_{0.0f};
    float rawRightX_{0.0f}, rawRightY_{0.0f};
    float calRightX_{0.0f}, calRightY_{0.0f};
    float leftTrigger_{0.0f}, rightTrigger_{0.0f};
    std::uint32_t liveButtonMask_{0};

    // Trigger hysteresis states
    bool ltTriggerState_{false};
    bool rtTriggerState_{false};

    // Per-stick runtime state (0 = Left, 1 = Right)
    std::array<StickRuntimeState, 2> stickRuntime_{};

    // Per-button/trigger state
    std::array<bool, kInputCount> liveInputState_{};
    std::array<bool, kInputCount> prevInputState_{};
    std::array<bool, kInputCount> logicalHeld_{};
    std::array<bool, kInputCount> toggleLatched_{};
    std::array<ActionBinding, kInputCount> activeBindings_{};
    std::array<Uint64, kInputCount> repeatStartTick_{};
    std::array<Uint64, kInputCount> lastRepeatTick_{};
};
