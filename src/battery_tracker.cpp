#include "battery_tracker.h"

#include <windows.h>
#include <setupapi.h>
#include <devpropdef.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cwchar>
#include <vector>

namespace {

// Windows Bluetooth battery level property: {104EA319-6EE2-4701-BD47-8DDBF425BBE5}, 2 (BYTE 0..100)
constexpr DEVPROPKEY kPkeyBtBattery = {
    {0x104EA319, 0x6EE2, 0x4701, {0xBD, 0x47, 0x8D, 0xDB, 0xF4, 0x25, 0xBB, 0xE5}},
    2
};

// Standard PnP device property keys (defined inline to avoid MinGW initguid linkage issues)
constexpr DEVPROPKEY kDevPkeyHardwareIds = {
    {0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}},
    3
};
constexpr DEVPROPKEY kDevPkeyFriendlyName = {
    {0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}},
    14
};
constexpr DEVPROPKEY kDevPkeyInstanceId = {
    {0x78C34FC8, 0x104A, 0x4ACA, {0x9E, 0xA4, 0x52, 0x4D, 0x52, 0x99, 0x6E, 0x57}},
    256
};

// Minimal XInput ABI definitions to avoid MinGW xinput.lib / header dependency.
struct XInputGamepadRaw {
    WORD wButtons;
    BYTE bLeftTrigger;
    BYTE bRightTrigger;
    SHORT sThumbLX;
    SHORT sThumbLY;
    SHORT sThumbRX;
    SHORT sThumbRY;
};

struct XInputStateRaw {
    DWORD dwPacketNumber;
    XInputGamepadRaw Gamepad;
};

struct XInputBatteryInfoRaw {
    BYTE BatteryType;
    BYTE BatteryLevel;
};

constexpr BYTE kXInputBatteryDevTypeGamepad = 0x00;
constexpr BYTE kXInputBatteryTypeDisconnected = 0x00;
constexpr BYTE kXInputBatteryTypeWired = 0x01;
constexpr BYTE kXInputBatteryTypeAlkaline = 0x02;
constexpr BYTE kXInputBatteryTypeNimh = 0x03;

constexpr BYTE kXInputBatteryLevelEmpty = 0x00;
constexpr BYTE kXInputBatteryLevelLow = 0x01;
constexpr BYTE kXInputBatteryLevelMedium = 0x02;
constexpr BYTE kXInputBatteryLevelFull = 0x03;

using FnXInputGetState = DWORD(WINAPI*)(DWORD, XInputStateRaw*);
using FnXInputGetBatteryInformation = DWORD(WINAPI*)(DWORD, BYTE, XInputBatteryInfoRaw*);

struct XInputApi {
    HMODULE module{nullptr};
    FnXInputGetState getState{nullptr};
    FnXInputGetBatteryInformation getBatteryInfo{nullptr};
    bool attempted{false};
};

XInputApi& GetXInputApi() {
    static XInputApi api;
    if (!api.attempted) {
        api.attempted = true;
        api.module = LoadLibraryW(L"xinput1_4.dll");
        if (api.module == nullptr) {
            api.module = LoadLibraryW(L"xinput1_3.dll");
        }
        if (api.module != nullptr) {
            api.getState = reinterpret_cast<FnXInputGetState>(
                reinterpret_cast<void*>(GetProcAddress(api.module, "XInputGetState"))
            );
            api.getBatteryInfo = reinterpret_cast<FnXInputGetBatteryInformation>(
                reinterpret_cast<void*>(GetProcAddress(api.module, "XInputGetBatteryInformation"))
            );
        }
    }
    return api;
}

std::wstring ToUpperWide(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& ch : out) {
        if (ch >= L'a' && ch <= L'z') {
            ch = static_cast<wchar_t>(ch - L'a' + L'A');
        }
    }
    return out;
}

std::wstring Utf8ToUpperWide(const std::string& utf8) {
    if (utf8.empty()) {
        return {};
    }
    const int needed = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (needed <= 1) {
        return {};
    }
    std::wstring wide(static_cast<std::size_t>(needed - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), needed);
    return ToUpperWide(wide);
}

std::wstring ReadDeviceStringProperty(HDEVINFO devInfo, SP_DEVINFO_DATA& devData, const DEVPROPKEY& key) {
    DEVPROPTYPE propType = 0;
    DWORD reqSize = 0;
    SetupDiGetDevicePropertyW(devInfo, &devData, &key, &propType, nullptr, 0, &reqSize, 0);
    if (reqSize == 0 || (propType != DEVPROP_TYPE_STRING && propType != DEVPROP_TYPE_STRING_LIST)) {
        return {};
    }
    std::vector<BYTE> buf(reqSize, 0);
    if (!SetupDiGetDevicePropertyW(devInfo, &devData, &key, &propType, buf.data(), reqSize, &reqSize, 0)) {
        return {};
    }
    if (propType == DEVPROP_TYPE_STRING) {
        const auto* wstr = reinterpret_cast<const wchar_t*>(buf.data());
        return std::wstring(wstr);
    }
    // DEVPROP_TYPE_STRING_LIST: join null-separated strings with spaces for substring matching
    const auto* p = reinterpret_cast<const wchar_t*>(buf.data());
    const wchar_t* end = reinterpret_cast<const wchar_t*>(buf.data() + buf.size());
    std::wstring joined;
    while (p < end && *p != L'\0') {
        if (!joined.empty()) {
            joined += L' ';
        }
        joined += p;
        p += std::wcslen(p) + 1;
    }
    return joined;
}

bool ContainsAllTokens(const std::wstring& haystack, const std::wstring& a, const std::wstring& b) {
    return haystack.find(a) != std::wstring::npos && haystack.find(b) != std::wstring::npos;
}

std::string ToLowerAscii(const std::string& s) {
    std::string out = s;
    for (char& ch : out) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch - 'A' + 'a');
        }
    }
    return out;
}

bool IsBluetoothPath(const std::string& path) {
    if (path.empty()) {
        return false;
    }
    const std::string low = ToLowerAscii(path);
    if (low.find("usb") != std::string::npos || low.find("ig_") != std::string::npos) {
        return false;
    }
    return low.find("bth") != std::string::npos ||
           low.find("bthenum") != std::string::npos ||
           low.find("bthle") != std::string::npos ||
           low.find("00001124") != std::string::npos ||
           low.find("00001812") != std::string::npos;
}

bool IsXInputUsbDevice(
    std::uint16_t vendor,
    std::uint16_t product,
    SDL_GamepadType type,
    const std::string& path
) {
    if (IsBluetoothPath(path)) {
        return false;
    }
    if (vendor == 0x045E && product == 0x028E) {
        return true;
    }
    if (type == SDL_GAMEPAD_TYPE_XBOX360) {
        return true;
    }
    const std::string low = ToLowerAscii(path);
    if (low.find("ig_") != std::string::npos || low.find("xinput") != std::string::npos) {
        return true;
    }
    if (type == SDL_GAMEPAD_TYPE_XBOXONE && low.find("usb") != std::string::npos) {
        return true;
    }
    return false;
}

std::string FormatRawSdlState(SDL_PowerState state, int pct) {
    const char* name = "UNKNOWN";
    switch (state) {
        case SDL_POWERSTATE_ERROR:      name = "ERROR"; break;
        case SDL_POWERSTATE_UNKNOWN:    name = "UNKNOWN"; break;
        case SDL_POWERSTATE_ON_BATTERY: name = "ON_BATTERY"; break;
        case SDL_POWERSTATE_NO_BATTERY: name = "NO_BATTERY"; break;
        case SDL_POWERSTATE_CHARGING:   name = "CHARGING"; break;
        case SDL_POWERSTATE_CHARGED:    name = "CHARGED"; break;
        default:                        name = "UNKNOWN"; break;
    }
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%s (%d%%)", name, pct);
    return std::string(buf);
}

const char* XInputTypeToString(BYTE batteryType) {
    switch (batteryType) {
        case kXInputBatteryTypeDisconnected: return "DISCONNECTED";
        case kXInputBatteryTypeWired:        return "WIRED";
        case kXInputBatteryTypeAlkaline:     return "ALKALINE";
        case kXInputBatteryTypeNimh:         return "NIMH";
        default:                             return "UNKNOWN";
    }
}

bool TryTranslateXInputBattery(
    const XInputBatteryInfoRaw& info,
    bool overrideChargingToDongle,
    BatteryStatus& out
) {
    if (info.BatteryType == kXInputBatteryTypeWired) {
        out.state = overrideChargingToDongle ? BatteryState::DongleOrWired : BatteryState::Wired;
        out.percent = -1;
        out.isEstimated = false;
        out.source = "XInput";
        return true;
    }
    if (info.BatteryType == kXInputBatteryTypeAlkaline || info.BatteryType == kXInputBatteryTypeNimh) {
        int pct = 70;
        switch (info.BatteryLevel) {
            case kXInputBatteryLevelEmpty:  pct = 10; break;
            case kXInputBatteryLevelLow:    pct = 35; break;
            case kXInputBatteryLevelMedium: pct = 70; break;
            case kXInputBatteryLevelFull:   pct = 100; break;
            default:                        pct = 70; break;
        }
        out.state = BatteryState::OnBattery;
        out.percent = pct;
        out.isEstimated = true;
        out.source = "XInput";
        return true;
    }
    return false;
}

}  // namespace

BatteryTracker::BatteryTracker() {
    workerThread_ = std::thread(&BatteryTracker::WorkerLoop, this);
}

BatteryTracker::~BatteryTracker() {
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        workerStop_ = true;
        hasPendingQuery_ = false;
    }
    workerCv_.notify_all();
    if (workerThread_.joinable()) {
        workerThread_.join();
    }
}

void BatteryTracker::OnGamepadAdded(SDL_Gamepad* pad) {
    if (pad == nullptr) {
        return;
    }
    lastRefreshMs_ = SDL_GetTicks();
    RefreshInternal(pad, true);
}

void BatteryTracker::OnBatteryUpdated(SDL_JoystickID id, SDL_PowerState powerState, int percent, SDL_Gamepad* activePad) {
    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        if (activeJoystickId_ != 0 && id != activeJoystickId_) {
            return;
        }
    }

    if (activePad != nullptr) {
        const char* rawPath = SDL_GetGamepadPath(activePad);
        const std::string path = rawPath != nullptr ? std::string(rawPath) : std::string();
        const bool isXInputUsb = IsXInputUsbDevice(
            SDL_GetGamepadVendor(activePad),
            SDL_GetGamepadProduct(activePad),
            SDL_GetGamepadType(activePad),
            path
        );
        if ((powerState == SDL_POWERSTATE_CHARGING || powerState == SDL_POWERSTATE_CHARGED) &&
            (isXInputUsb || (powerState == SDL_POWERSTATE_CHARGING && percent < 0))) {
            RefreshInternal(activePad, true);
            return;
        }
    }

    if (powerState == SDL_POWERSTATE_CHARGING && percent >= 0 && percent <= 100) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_.state = BatteryState::Charging;
        status_.percent = percent;
        status_.isEstimated = false;
        status_.source = "SDL";
        status_.rawSdlState = FormatRawSdlState(powerState, percent);
        return;
    }
    if (powerState == SDL_POWERSTATE_CHARGED) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_.state = BatteryState::Charged;
        status_.percent = 100;
        status_.isEstimated = false;
        status_.source = "SDL";
        status_.rawSdlState = FormatRawSdlState(powerState, percent);
        return;
    }
    if (powerState == SDL_POWERSTATE_ON_BATTERY && percent >= 0 && percent <= 100) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_.state = BatteryState::OnBattery;
        status_.percent = percent;
        status_.isEstimated = false;
        status_.source = "SDL";
        status_.rawSdlState = FormatRawSdlState(powerState, percent);
        return;
    }
}

void BatteryTracker::OnGamepadRemoved(SDL_JoystickID id, SDL_Gamepad* nextActivePad) {
    generation_.fetch_add(1, std::memory_order_relaxed);
    if (nextActivePad == nullptr) {
        std::lock_guard<std::mutex> lock(statusMutex_);
        activeJoystickId_ = 0;
        status_ = BatteryStatus{};
        return;
    }
    if (id == activeJoystickId_ || activeJoystickId_ == 0) {
        lastRefreshMs_ = SDL_GetTicks();
        RefreshInternal(nextActivePad, true);
    }
}

void BatteryTracker::Update(SDL_Gamepad* activePad, Uint64 nowMs) {
    if (activePad == nullptr) {
        return;
    }
    if (lastRefreshMs_ == 0 || (nowMs - lastRefreshMs_) >= kRefreshIntervalMs) {
        lastRefreshMs_ = nowMs;
        RefreshInternal(activePad, false);
    }
}

void BatteryTracker::ForceRefresh(SDL_Gamepad* activePad) {
    if (activePad == nullptr) {
        return;
    }
    lastRefreshMs_ = SDL_GetTicks();
    RefreshInternal(activePad, true);
}

BatteryStatus BatteryTracker::GetStatus() const {
    std::lock_guard<std::mutex> lock(statusMutex_);
    return status_;
}

void BatteryTracker::RefreshInternal(SDL_Gamepad* pad, bool forceWorker) {
    if (pad == nullptr) {
        return;
    }

    const SDL_JoystickID joyId = SDL_GetGamepadID(pad);
    const std::uint16_t vendor = SDL_GetGamepadVendor(pad);
    const std::uint16_t product = SDL_GetGamepadProduct(pad);
    const SDL_GamepadType gpType = SDL_GetGamepadType(pad);
    const char* rawName = SDL_GetGamepadName(pad);
    const std::string devName = rawName != nullptr ? std::string(rawName) : std::string("Generic Gamepad");
    const char* rawPath = SDL_GetGamepadPath(pad);
    const std::string devPath = rawPath != nullptr ? std::string(rawPath) : std::string();

    const bool isBluetooth = IsBluetoothPath(devPath);
    const bool isXInputUsb = IsXInputUsbDevice(vendor, product, gpType, devPath);

    int pct = -1;
    const SDL_PowerState sdlState = SDL_GetGamepadPowerInfo(pad, &pct);
    const std::string sdlStateStr = FormatRawSdlState(sdlState, pct);

    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        activeJoystickId_ = joyId;
    }

    // Tier 1: SDL3 Native (never trust CHARGING/CHARGED on XInput USB dongles or when percent < 0 on Xbox/XInput)
    const bool suspectCharging = isXInputUsb || (sdlState == SDL_POWERSTATE_CHARGING && pct < 0);
    if (sdlState == SDL_POWERSTATE_CHARGING && !suspectCharging && pct >= 0 && pct <= 100) {
        generation_.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_.state = BatteryState::Charging;
        status_.percent = pct;
        status_.isEstimated = false;
        status_.source = "SDL";
        status_.deviceName = devName;
        status_.vendor = vendor;
        status_.product = product;
        status_.rawSdlState = sdlStateStr;
        status_.rawXInputType = "N/A";
        return;
    }
    if (sdlState == SDL_POWERSTATE_CHARGED && !suspectCharging) {
        generation_.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_.state = BatteryState::Charged;
        status_.percent = 100;
        status_.isEstimated = false;
        status_.source = "SDL";
        status_.deviceName = devName;
        status_.vendor = vendor;
        status_.product = product;
        status_.rawSdlState = sdlStateStr;
        status_.rawXInputType = "N/A";
        return;
    }
    if (sdlState == SDL_POWERSTATE_ON_BATTERY && pct >= 0 && pct <= 100) {
        generation_.fetch_add(1, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(statusMutex_);
        status_.state = BatteryState::OnBattery;
        status_.percent = pct;
        status_.isEstimated = false;
        status_.source = "SDL";
        status_.deviceName = devName;
        status_.vendor = vendor;
        status_.product = product;
        status_.rawSdlState = sdlStateStr;
        status_.rawXInputType = "N/A";
        return;
    }

    // Tier 1 returned UNKNOWN, NO_BATTERY, ON_BATTERY with percent < 0, or suspect CHARGING -> offload Tier 2 & 3
    (void)forceWorker;
    DeviceQuery query{};
    query.generation = generation_.fetch_add(1, std::memory_order_relaxed) + 1;
    query.joystickId = joyId;
    query.vendor = vendor;
    query.product = product;
    query.playerIndex = SDL_GetGamepadPlayerIndex(pad);
    query.gamepadType = gpType;
    query.sdlPowerState = sdlState;
    query.sdlPercent = pct;
    query.isBluetoothBus = isBluetooth;
    query.isXInputUsb = isXInputUsb;
    query.name = devName;
    query.path = devPath;
    query.rawSdlStateStr = sdlStateStr;

    {
        std::lock_guard<std::mutex> lock(statusMutex_);
        if (status_.state == BatteryState::Disconnected) {
            status_.state = isXInputUsb
                ? BatteryState::DongleOrWired
                : ((sdlState == SDL_POWERSTATE_NO_BATTERY) ? BatteryState::Wired : BatteryState::Unknown);
            status_.percent = -1;
            status_.isEstimated = false;
            status_.source.clear();
            status_.deviceName = devName;
            status_.vendor = vendor;
            status_.product = product;
            status_.rawSdlState = sdlStateStr;
            status_.rawXInputType = "PENDING";
        }
    }

    EnqueueWorker(std::move(query));
}

void BatteryTracker::EnqueueWorker(DeviceQuery query) {
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        pendingQuery_ = std::move(query);
        hasPendingQuery_ = true;
    }
    workerCv_.notify_one();
}

void BatteryTracker::WorkerLoop() {
    while (true) {
        DeviceQuery query{};
        {
            std::unique_lock<std::mutex> lock(workerMutex_);
            workerCv_.wait(lock, [this]() {
                return workerStop_ || hasPendingQuery_;
            });
            if (workerStop_) {
                return;
            }
            query = std::move(pendingQuery_);
            hasPendingQuery_ = false;
        }

        // Tier 2: Windows Bluetooth Battery Property (ONLY when bus is genuinely Bluetooth)
        BatteryStatus resolved{};
        resolved.state = BatteryState::Unknown;
        if (query.isBluetoothBus) {
            resolved = QueryTier2Bluetooth(query);
        }

        // Tier 3: Win32 XInput Fallback & Cross-Check
        std::string xinputTypeStr = "N/A";
        if (resolved.state == BatteryState::Unknown) {
            resolved = QueryTier3XInput(query, xinputTypeStr);
        }

        // Final fallback when all tiers return unknown / no battery / overridden charging
        if (resolved.state == BatteryState::Unknown) {
            if (query.isXInputUsb ||
                query.sdlPowerState == SDL_POWERSTATE_CHARGING ||
                query.sdlPowerState == SDL_POWERSTATE_CHARGED) {
                resolved.state = BatteryState::DongleOrWired;
                resolved.percent = -1;
                resolved.isEstimated = false;
                resolved.source = (xinputTypeStr != "N/A") ? "XInput" : "SDL";
            } else if (query.sdlPowerState == SDL_POWERSTATE_NO_BATTERY) {
                resolved.state = BatteryState::Wired;
                resolved.percent = -1;
                resolved.isEstimated = false;
                resolved.source = "SDL";
            } else {
                resolved.state = BatteryState::Unknown;
                resolved.percent = -1;
                resolved.isEstimated = false;
                resolved.source.clear();
            }
        }

        resolved.deviceName = query.name;
        resolved.vendor = query.vendor;
        resolved.product = query.product;
        resolved.rawSdlState = query.rawSdlStateStr;
        resolved.rawXInputType = xinputTypeStr;

        if (query.generation == generation_.load(std::memory_order_relaxed)) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            if (activeJoystickId_ == query.joystickId) {
                status_ = std::move(resolved);
            }
        }
    }
}

BatteryStatus BatteryTracker::QueryTier2Bluetooth(const DeviceQuery& query) {
    BatteryStatus result{};
    result.state = BatteryState::Unknown;

    HDEVINFO devInfo = SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_ALLCLASSES | DIGCF_PRESENT);
    if (devInfo == INVALID_HANDLE_VALUE) {
        return result;
    }

    const std::wstring targetNameUpper = Utf8ToUpperWide(query.name);
    wchar_t vidBuf[16]{};
    wchar_t pidBuf[16]{};
    if (query.vendor != 0 && query.product != 0) {
        std::swprintf(vidBuf, _countof(vidBuf), L"%04X", query.vendor);
        std::swprintf(pidBuf, _countof(pidBuf), L"%04X", query.product);
    }

    SP_DEVINFO_DATA devData{};
    devData.cbSize = sizeof(SP_DEVINFO_DATA);

    for (DWORD i = 0; SetupDiEnumDeviceInfo(devInfo, i, &devData); ++i) {
        DEVPROPTYPE propType = 0;
        BYTE batteryByte = 0;
        DWORD reqSize = 0;
        if (!SetupDiGetDevicePropertyW(
                devInfo,
                &devData,
                &kPkeyBtBattery,
                &propType,
                &batteryByte,
                sizeof(batteryByte),
                &reqSize,
                0)) {
            continue;
        }
        if (propType != DEVPROP_TYPE_BYTE || batteryByte > 100) {
            continue;
        }

        const std::wstring instanceId = ToUpperWide(ReadDeviceStringProperty(devInfo, devData, kDevPkeyInstanceId));
        const std::wstring hwIds = ToUpperWide(ReadDeviceStringProperty(devInfo, devData, kDevPkeyHardwareIds));
        const std::wstring friendlyName = ToUpperWide(ReadDeviceStringProperty(devInfo, devData, kDevPkeyFriendlyName));

        const bool isBluetoothDev =
            instanceId.find(L"BTHENUM") != std::wstring::npos ||
            instanceId.find(L"BTHLE") != std::wstring::npos ||
            hwIds.find(L"BTHENUM") != std::wstring::npos ||
            hwIds.find(L"BTHLE") != std::wstring::npos;

        bool matched = false;
        if (query.vendor != 0 && query.product != 0) {
            const std::wstring vidTag1 = std::wstring(L"VID_") + vidBuf;
            const std::wstring pidTag1 = std::wstring(L"PID_") + pidBuf;
            const std::wstring vidTag2 = std::wstring(L"VID&0002") + vidBuf;
            const std::wstring pidTag2 = std::wstring(L"PID&") + pidBuf;
            const std::wstring vidTag3 = std::wstring(L"VID&") + vidBuf;

            if (ContainsAllTokens(instanceId, vidTag1, pidTag1) ||
                ContainsAllTokens(instanceId, vidTag2, pidTag2) ||
                ContainsAllTokens(instanceId, vidTag3, pidTag2) ||
                ContainsAllTokens(hwIds, vidTag1, pidTag1) ||
                ContainsAllTokens(hwIds, vidTag2, pidTag2) ||
                ContainsAllTokens(hwIds, vidTag3, pidTag2)) {
                matched = true;
            }
        }

        if (!matched && isBluetoothDev && !targetNameUpper.empty() && !friendlyName.empty()) {
            if (friendlyName.find(targetNameUpper) != std::wstring::npos ||
                targetNameUpper.find(friendlyName) != std::wstring::npos) {
                matched = true;
            }
        }

        if (matched) {
            result.state = BatteryState::OnBattery;
            result.percent = static_cast<int>(batteryByte);
            result.isEstimated = false;
            result.source = "BT";
            break;
        }
    }

    SetupDiDestroyDeviceInfoList(devInfo);
    return result;
}

BatteryStatus BatteryTracker::QueryTier3XInput(const DeviceQuery& query, std::string& outXInputType) {
    BatteryStatus result{};
    result.state = BatteryState::Unknown;
    outXInputType = "N/A";

    XInputApi& api = GetXInputApi();
    if (api.getBatteryInfo == nullptr) {
        return result;
    }

    const bool overrideCharging = query.isXInputUsb ||
                                  query.sdlPowerState == SDL_POWERSTATE_CHARGING ||
                                  query.sdlPowerState == SDL_POWERSTATE_CHARGED;

    if (query.playerIndex >= 0 && query.playerIndex < 4) {
        XInputBatteryInfoRaw info{};
        if (api.getBatteryInfo(static_cast<DWORD>(query.playerIndex), kXInputBatteryDevTypeGamepad, &info) == ERROR_SUCCESS) {
            outXInputType = XInputTypeToString(info.BatteryType);
            if (info.BatteryType != kXInputBatteryTypeDisconnected) {
                if (TryTranslateXInputBattery(info, overrideCharging, result)) {
                    return result;
                }
            }
        }
    }

    for (DWORD slot = 0; slot < 4; ++slot) {
        if (static_cast<int>(slot) == query.playerIndex) {
            continue;
        }
        if (api.getState != nullptr) {
            XInputStateRaw state{};
            if (api.getState(slot, &state) != ERROR_SUCCESS) {
                continue;
            }
        }
        XInputBatteryInfoRaw info{};
        if (api.getBatteryInfo(slot, kXInputBatteryDevTypeGamepad, &info) == ERROR_SUCCESS) {
            outXInputType = XInputTypeToString(info.BatteryType);
            if (info.BatteryType != kXInputBatteryTypeDisconnected) {
                if (TryTranslateXInputBattery(info, overrideCharging, result)) {
                    return result;
                }
            }
        }
    }

    return result;
}
