#pragma once

#include <SDL3/SDL.h>

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <string>
#include <thread>

enum class BatteryState {
    Disconnected,
    Wired,
    DongleOrWired,
    OnBattery,
    Charging,
    Charged,
    Unknown
};

struct BatteryStatus {
    BatteryState state{BatteryState::Disconnected};
    int percent{-1};       // -1 if unavailable, 0..100 if valid
    bool isEstimated{false}; // true when derived from 4-step XInput tiers
    std::string source;    // "SDL", "BT", "XInput"

    // Diagnostic telemetry for hover tooltip
    std::string deviceName;
    std::uint16_t vendor{0};
    std::uint16_t product{0};
    std::string rawSdlState;
    std::string rawXInputType;

    bool operator==(const BatteryStatus& other) const noexcept = default;
};

class BatteryTracker {
public:
    BatteryTracker();
    ~BatteryTracker();

    BatteryTracker(const BatteryTracker&) = delete;
    BatteryTracker& operator=(const BatteryTracker&) = delete;

    void OnGamepadAdded(SDL_Gamepad* pad);
    void OnBatteryUpdated(SDL_JoystickID id, SDL_PowerState powerState, int percent, SDL_Gamepad* activePad = nullptr);
    void OnGamepadRemoved(SDL_JoystickID id, SDL_Gamepad* nextActivePad);

    void Update(SDL_Gamepad* activePad, Uint64 nowMs);
    void ForceRefresh(SDL_Gamepad* activePad);

    [[nodiscard]] BatteryStatus GetStatus() const;

private:
    static constexpr Uint64 kRefreshIntervalMs = 5000;

    struct DeviceQuery {
        std::uint64_t generation{0};
        SDL_JoystickID joystickId{0};
        std::uint16_t vendor{0};
        std::uint16_t product{0};
        int playerIndex{-1};
        SDL_GamepadType gamepadType{SDL_GAMEPAD_TYPE_UNKNOWN};
        SDL_PowerState sdlPowerState{SDL_POWERSTATE_UNKNOWN};
        int sdlPercent{-1};
        bool isBluetoothBus{false};
        bool isXInputUsb{false};
        std::string name;
        std::string path;
        std::string rawSdlStateStr;
    };

    void RefreshInternal(SDL_Gamepad* pad, bool forceWorker);
    void EnqueueWorker(DeviceQuery query);
    void WorkerLoop();

    [[nodiscard]] static BatteryStatus QueryTier2Bluetooth(const DeviceQuery& query);
    [[nodiscard]] static BatteryStatus QueryTier3XInput(const DeviceQuery& query, std::string& outXInputType);

    mutable std::mutex statusMutex_;
    BatteryStatus status_{};
    SDL_JoystickID activeJoystickId_{0};
    Uint64 lastRefreshMs_{0};

    std::atomic<std::uint64_t> generation_{0};

    std::mutex workerMutex_;
    std::condition_variable workerCv_;
    bool workerStop_{false};
    bool hasPendingQuery_{false};
    DeviceQuery pendingQuery_{};
    std::thread workerThread_;
};
