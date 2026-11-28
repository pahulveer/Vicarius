#include "config.h"
#include "gui_window.h"
#include "input_handler.h"
#include "manga_osk.h"
#include "tray_icon.h"
#include "win_utils.h"

#include <SDL3/SDL.h>
#include <windows.h>
#include <mmsystem.h>

#include <memory>

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPSTR /*lpCmdLine*/, int /*nCmdShow*/) {
    // Prevent multiple instances from fighting over cursor/game input.
    HANDLE instanceMutex = CreateMutexW(nullptr, TRUE, L"Vicarius_SingleInstance_Mutex");
    if (instanceMutex != nullptr && GetLastError() == ERROR_ALREADY_EXISTS) {
        if (HWND existingHwnd = FindWindowW(GuiWindow::kWindowClassName, nullptr); existingHwnd != nullptr) {
            SendMessageTimeoutW(existingHwnd, GuiWindow::kShowWindowMsg, 0, 0, SMTO_ABORTIFHUNG, 1000, nullptr);
        }
        CloseHandle(instanceMutex);
        return 0;
    }

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    VicariusConfig config;
    LoadConfigFromIni(config);

    const bool startMinimized = win_utils::HasCommandLineFlag(L"--minimized") || config.startMinimizedToTray;

    bool running = true;
    std::unique_ptr<TrayIcon> trayIcon;

    InputHandler inputHandler(
        [&trayIcon](bool paused) {
            if (trayIcon) {
                trayIcon->SetPaused(paused);
            }
        },
        [&trayIcon](AppMode mode) {
            if (trayIcon) {
                trayIcon->SetMode(mode);
            }
        },
        [&config](const VicariusConfig& calibrated) {
            config = calibrated;
            SaveConfigToIni(config);
        }
    );
    inputHandler.SetConfig(config);

    if (!inputHandler.Initialize()) {
        if (instanceMutex != nullptr) {
            CloseHandle(instanceMutex);
        }
        return 1;
    }

    auto guiWindow = std::make_unique<GuiWindow>(hInstance, inputHandler, config);
    if (!guiWindow->Initialize()) {
        if (instanceMutex != nullptr) {
            CloseHandle(instanceMutex);
        }
        return 1;
    }

    std::unique_ptr<MangaOsk> mangaOsk;
    mangaOsk = std::make_unique<MangaOsk>(
        hInstance,
        config,
        [&config, &inputHandler]() {
            inputHandler.SetConfig(config);
            SaveConfigToIni(config);
        },
        [&inputHandler]() {
            inputHandler.SetOskActive(false);
        }
    );
    if (!mangaOsk->Initialize()) {
        if (instanceMutex != nullptr) {
            CloseHandle(instanceMutex);
        }
        return 1;
    }

    inputHandler.SetOskCallbacks(
        [&mangaOsk, &inputHandler]() {
            mangaOsk->Toggle();
            inputHandler.SetOskActive(mangaOsk->IsVisible());
        },
        [&mangaOsk](const OskGamepadState& oskState, std::uint64_t nowMs) {
            mangaOsk->ProcessGamepad(oskState, nowMs);
        }
    );

    trayIcon = std::make_unique<TrayIcon>(
        hInstance,
        [&guiWindow]() { guiWindow->Show(); },
        [&inputHandler]() { inputHandler.TogglePaused(); },
        [&inputHandler]() { inputHandler.ToggleMode(); },
        [&mangaOsk, &inputHandler]() {
            mangaOsk->Toggle();
            inputHandler.SetOskActive(mangaOsk->IsVisible());
        },
        [&running]() { running = false; }
    );

    if (!trayIcon->Initialize()) {
        if (instanceMutex != nullptr) {
            CloseHandle(instanceMutex);
        }
        return 1;
    }

    if (!startMinimized) {
        guiWindow->Show();
    }

    bool highResTimerActive = false;

    while (running) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        if (!running) {
            break;
        }

        inputHandler.Update();
        if (trayIcon) {
            trayIcon->SetBatteryStatus(inputHandler.GetBatteryStatus());
        }

        const bool wantHighRes = (inputHandler.GetMode() == AppMode::Game && !inputHandler.IsPaused());
        if (wantHighRes && !highResTimerActive) {
            timeBeginPeriod(1);
            highResTimerActive = true;
        } else if (!wantHighRes && highResTimerActive) {
            timeEndPeriod(1);
            highResTimerActive = false;
        }

        if (guiWindow->IsVisible()) {
            guiWindow->Render();
        }
        if (mangaOsk->IsVisible()) {
            mangaOsk->Render();
        }
        if (!guiWindow->IsVisible() && !mangaOsk->IsVisible()) {
            if (wantHighRes) {
                const Uint64 delayNs = (config.gamePollingHz == 500)
                    ? 2'000'000ULL
                    : ((config.gamePollingHz == 250) ? 4'000'000ULL : 8'000'000ULL);
                SDL_DelayPrecise(delayNs);
            } else {
                SDL_Delay(8);  // ~125 Hz polling in Desktop Mode
            }
        }
    }

    if (highResTimerActive) {
        timeEndPeriod(1);
    }

    trayIcon.reset();
    mangaOsk.reset();
    guiWindow.reset();
    if (instanceMutex != nullptr) {
        CloseHandle(instanceMutex);
    }
    return 0;
}
