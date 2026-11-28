#pragma once

#include "battery_tracker.h"
#include "config.h"

#include <windows.h>
#include <shellapi.h>
#include <functional>

class TrayIcon {
public:
    using Callback = std::function<void()>;

    TrayIcon(
        HINSTANCE instance,
        Callback onOpenConsole,
        Callback onTogglePause,
        Callback onSwitchMode,
        Callback onToggleOsk,
        Callback onExit
    );
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    [[nodiscard]] bool Initialize();
    void SetPaused(bool paused);
    void SetMode(AppMode mode);
    void SetBatteryStatus(const BatteryStatus& status);

private:
    static LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    bool AddIcon();
    void UpdateTooltip();
    void ShowContextMenu();

    static constexpr UINT kTrayCallbackMsg = WM_APP + 1;
    static constexpr UINT kTrayIconId = 1;
    static constexpr UINT_PTR kMenuOpenConsole = 1000;
    static constexpr UINT_PTR kMenuTogglePause = 1001;
    static constexpr UINT_PTR kMenuSwitchMode = 1002;
    static constexpr UINT_PTR kMenuExit = 1003;
    static constexpr UINT_PTR kMenuToggleOsk = 1004;

    HINSTANCE instance_{nullptr};
    HWND hwnd_{nullptr};
    HICON trayIcon_{nullptr};
    UINT taskbarCreatedMsg_{0};
    NOTIFYICONDATAW nid_{};
    bool iconAdded_{false};
    bool isPaused_{false};
    AppMode mode_{AppMode::Desktop};
    BatteryStatus batteryStatus_{};

    Callback onOpenConsole_;
    Callback onTogglePause_;
    Callback onSwitchMode_;
    Callback onToggleOsk_;
    Callback onExit_;
};
