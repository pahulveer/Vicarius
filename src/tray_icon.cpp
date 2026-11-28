#include "tray_icon.h"
#include "resource.h"

#include <cwchar>
#include <utility>

namespace {
constexpr wchar_t kWindowClassName[] = L"VicariusTrayWindowClass";
}  // namespace

TrayIcon::TrayIcon(
    HINSTANCE instance,
    Callback onOpenConsole,
    Callback onTogglePause,
    Callback onSwitchMode,
    Callback onToggleOsk,
    Callback onExit
)
    : instance_(instance),
      onOpenConsole_(std::move(onOpenConsole)),
      onTogglePause_(std::move(onTogglePause)),
      onSwitchMode_(std::move(onSwitchMode)),
      onToggleOsk_(std::move(onToggleOsk)),
      onExit_(std::move(onExit)) {}

TrayIcon::~TrayIcon() {
    if (iconAdded_) {
        Shell_NotifyIconW(NIM_DELETE, &nid_);
        iconAdded_ = false;
    }
    if (trayIcon_ != nullptr) {
        DestroyIcon(trayIcon_);
        trayIcon_ = nullptr;
    }
    if (hwnd_ != nullptr) {
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    UnregisterClassW(kWindowClassName, instance_);
}

bool TrayIcon::Initialize() {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = &TrayIcon::WindowProc;
    wc.hInstance = instance_;
    wc.lpszClassName = kWindowClassName;

    if (RegisterClassExW(&wc) == 0 && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return false;
    }

    hwnd_ = CreateWindowExW(
        0,
        kWindowClassName,
        L"Vicarius",
        0,
        0, 0, 0, 0,
        nullptr,
        nullptr,
        instance_,
        this
    );
    if (hwnd_ == nullptr) {
        return false;
    }

    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");
    return AddIcon();
}

void TrayIcon::SetPaused(bool paused) {
    if (isPaused_ == paused) {
        return;
    }
    isPaused_ = paused;
    UpdateTooltip();
}

void TrayIcon::SetMode(AppMode mode) {
    if (mode_ == mode) {
        return;
    }
    mode_ = mode;
    UpdateTooltip();
}

void TrayIcon::SetBatteryStatus(const BatteryStatus& status) {
    if (batteryStatus_.state == status.state &&
        batteryStatus_.percent == status.percent &&
        batteryStatus_.isEstimated == status.isEstimated) {
        return;
    }
    batteryStatus_ = status;
    UpdateTooltip();
}

bool TrayIcon::AddIcon() {
    if (trayIcon_ == nullptr) {
        trayIcon_ = static_cast<HICON>(LoadImageW(
            instance_,
            MAKEINTRESOURCEW(IDI_APP_ICON),
            IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON),
            GetSystemMetrics(SM_CYSMICON),
            LR_DEFAULTCOLOR
        ));
    }

    nid_ = {};
    nid_.cbSize = sizeof(NOTIFYICONDATAW);
    nid_.hWnd = hwnd_;
    nid_.uID = kTrayIconId;
    nid_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid_.uCallbackMessage = kTrayCallbackMsg;
    nid_.hIcon = trayIcon_ != nullptr ? trayIcon_ : LoadIconW(instance_, MAKEINTRESOURCEW(IDI_APP_ICON));
    std::wcsncpy(
        nid_.szTip,
        mode_ == AppMode::Game ? L"Vicarius - GAME MODE" : L"Vicarius - DESKTOP",
        _countof(nid_.szTip) - 1
    );

    iconAdded_ = Shell_NotifyIconW(NIM_ADD, &nid_) == TRUE;
    if (iconAdded_) {
        UpdateTooltip();
    }
    return iconAdded_;
}

void TrayIcon::UpdateTooltip() {
    if (!iconAdded_) {
        return;
    }
    const wchar_t* base = L"Vicarius \u2014 DESKTOP";
    if (mode_ == AppMode::Game) {
        base = isPaused_ ? L"Vicarius \u2014 GAME MODE (Paused)" : L"Vicarius \u2014 GAME MODE";
    } else {
        base = isPaused_ ? L"Vicarius \u2014 DESKTOP (Paused)" : L"Vicarius \u2014 DESKTOP";
    }

    wchar_t batSuffix[32]{};
    if (batteryStatus_.state == BatteryState::OnBattery && batteryStatus_.percent >= 0) {
        std::swprintf(
            batSuffix,
            _countof(batSuffix),
            batteryStatus_.isEstimated ? L" | ~%d%%" : L" | %d%%",
            batteryStatus_.percent
        );
    } else if (batteryStatus_.state == BatteryState::Charging) {
        if (batteryStatus_.percent >= 0) {
            std::swprintf(batSuffix, _countof(batSuffix), L" | CHG %d%%", batteryStatus_.percent);
        } else {
            std::wcsncpy(batSuffix, L" | CHG", _countof(batSuffix) - 1);
        }
    } else if (batteryStatus_.state == BatteryState::Charged) {
        std::wcsncpy(batSuffix, L" | FULL 100%", _countof(batSuffix) - 1);
    }

    wchar_t tip[128]{};
    std::swprintf(tip, _countof(tip), L"%ls%ls", base, batSuffix);
    std::wcsncpy(nid_.szTip, tip, _countof(nid_.szTip) - 1);
    nid_.szTip[_countof(nid_.szTip) - 1] = L'\0';
    nid_.uFlags = NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void TrayIcon::ShowContextMenu() {
    HMENU menu = CreatePopupMenu();
    if (menu == nullptr) {
        return;
    }

    AppendMenuW(menu, MF_STRING, kMenuOpenConsole, L"Open Console");
    AppendMenuW(menu, MF_STRING, kMenuToggleOsk, L"Toggle On-Screen Keyboard");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(
        menu,
        MF_STRING,
        kMenuSwitchMode,
        mode_ == AppMode::Game ? L"Switch Mode (to Desktop)" : L"Switch Mode (to Game)"
    );
    AppendMenuW(menu, MF_STRING, kMenuTogglePause, isPaused_ ? L"Resume" : L"Pause");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, L"Exit");
    SetMenuDefaultItem(menu, kMenuOpenConsole, FALSE);

    POINT pt{};
    GetCursorPos(&pt);

    SetForegroundWindow(hwnd_);
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd_, nullptr);
    PostMessageW(hwnd_, WM_NULL, 0, 0);

    DestroyMenu(menu);
}

LRESULT CALLBACK TrayIcon::WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    TrayIcon* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<TrayIcon*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_ = hwnd;
    } else {
        self = reinterpret_cast<TrayIcon*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self != nullptr) {
        return self->HandleMessage(msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT TrayIcon::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == taskbarCreatedMsg_ && taskbarCreatedMsg_ != 0) {
        AddIcon();
        return 0;
    }

    switch (msg) {
        case kTrayCallbackMsg: {
            const UINT mouseMsg = LOWORD(lParam);
            if (mouseMsg == WM_RBUTTONUP || mouseMsg == WM_CONTEXTMENU) {
                ShowContextMenu();
            } else if (mouseMsg == WM_LBUTTONUP || mouseMsg == WM_LBUTTONDBLCLK) {
                if (onOpenConsole_) {
                    onOpenConsole_();
                }
            }
            return 0;
        }
        case WM_COMMAND: {
            const UINT_PTR cmdId = LOWORD(wParam);
            if (cmdId == kMenuOpenConsole && onOpenConsole_) {
                onOpenConsole_();
            } else if (cmdId == kMenuToggleOsk && onToggleOsk_) {
                onToggleOsk_();
            } else if (cmdId == kMenuSwitchMode && onSwitchMode_) {
                onSwitchMode_();
            } else if (cmdId == kMenuTogglePause && onTogglePause_) {
                onTogglePause_();
            } else if (cmdId == kMenuExit && onExit_) {
                onExit_();
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd_, msg, wParam, lParam);
    }
}
