<div align="center">

<img src="assets/vicarius.png" alt="Vicarius Logo" width="120" />

# VICARIUS

*Act in place of another — a lightweight C++20 Windows controller-to-mouse & keyboard engine wrapped in a smooth Manga UI.*

[![Windows 10/11](https://img.shields.io/badge/Windows-10%20%2F%2011-0A0C10?style=for-the-badge&logo=windows&logoColor=FFB000)](https://github.com/pahulveer/Vicarius/releases/latest)
[![C++20](https://img.shields.io/badge/C%2B%2B-20-0A0C10?style=for-the-badge&logo=cplusplus&logoColor=FFB000)](https://github.com/pahulveer/Vicarius)
[![SDL3](https://img.shields.io/badge/SDL-3.4.20-0A0C10?style=for-the-badge&labelColor=0A0C10&color=FFB000)](https://github.com/libsdl-org/SDL)
[![DirectX 11 + ImGui](https://img.shields.io/badge/DirectX%2011-Dear%20ImGui-0A0C10?style=for-the-badge&labelColor=0A0C10&color=FFB000)](https://github.com/ocornut/imgui)
[![Latest Release](https://img.shields.io/github/v/release/pahulveer/Vicarius?style=for-the-badge&labelColor=0A0C10&color=FFB000)](https://github.com/pahulveer/Vicarius/releases/latest)
[![MIT License](https://img.shields.io/badge/License-MIT-0A0C10?style=for-the-badge&labelColor=0A0C10&color=FFB000)](LICENSE)

[**Live Website**](https://pahulveer.github.io/Vicarius/) &nbsp;•&nbsp; [**Download Windows Installer (`.exe`)**](https://github.com/pahulveer/Vicarius/releases/latest) &nbsp;•&nbsp; [**Download Portable Edition (`.zip`)**](https://github.com/pahulveer/Vicarius/releases/latest)

</div>

---

## UI Preview

<!--
Drop screenshots into docs/ and uncomment below when ready:
<div align="center">
  <img src="docs/overview.png" alt="Vicarius Overview" width="48%" />
  <img src="docs/keymap.png" alt="Vicarius Keymap" width="48%" />
</div>
-->

---

## Core Features

| Feature | Highlights |
| :--- | :--- |
| **Manga-Inspired DirectX 11 UI** | Dual themes (**Manga Paper** `#F6F5F0` & **Neo-Manga Dark** `#0A0C10` with `#FFB000` Warm Amber accents), slanted ink panels, embedded **Agdasima** typography, animated 2.5D joystick indicator, hover-revealed info tooltips, and ~0% GPU usage when hidden to the System Tray. |
| **Dual-Mode Engine (`DESKTOP` & `GAME`)** | Smooth sub-pixel desktop cursor + 8-way hardware scan-code `WASD`, 3D camera look, outer-ring auto-sprint, and up to **500 Hz** polling (`SDL_DelayPrecise` + `timeBeginPeriod(1)`). |
| **100% Flexible Mapping** | Assign **either stick** to Mouse Cursor, 3D Look, Smooth Scroll, WASD, Arrow Keys, or Custom 4-Way keys; one-click **Swap Sticks / Triggers**; **Hold / Toggle / Repeat** activation modes; **Shift-Layer**; and customizable **System Chords**. |
| **Real Hardware Calibration** | Live stick drift zeroing, dual-stick radar, customizable acceleration curve, inner/outer deadzones, and trigger press/release hysteresis. |
| **Manga On-Screen Keyboard (OSK)** | Zero-focus-stealing DirectX 11 overlay (`WS_EX_NOACTIVATE`) with **`ABC`**, **`123`**, **`SYM`**, and customizable 8-slot **`MACRO`** layers, controller navigation, Unicode + scan-code injection, adjustable scale/opacity/docking, and optional Windows Touch Keyboard fallback. |
| **Smart Battery Telemetry & Auto-Start** | Multi-tier SDL3 / Windows Bluetooth / XInput detection (with honest `[ USB / 2.4G ]` dongle handling) and optional silent Windows startup (`--minimized`). |

---

## Quick Start & Default Chords

Plug in any Xbox, DualSense/DualShock, Switch Pro, or generic SDL-compatible controller via USB or Bluetooth and launch `Vicarius.exe`.

### Default System Chords

| Chord | Action |
| :--- | :--- |
| **`LB + RB + Start`** | Pause / Resume controller input |
| **`LB + RB + Back`** | Toggle between **Desktop Mode** and **Game Mode** |
| **`L3 + R3`** | Toggle the **Manga On-Screen Keyboard (OSK)** |
| **`System Tray Icon`** | Left-click to open console, right-click for quick actions (including **Toggle On-Screen Keyboard**) |

> **Tip (Xbox Game Bar):** On Windows 10/11, Xbox Game Bar intercepts the **Guide / Home** button by default. To let Vicarius handle it cleanly, open **Windows Settings → Gaming → Game Bar** and turn off *"Allow your controller to open Game Bar"*.

### Manga On-Screen Keyboard (OSK) Controls

Press **`L3 + R3`** (customizable in `02 // KEYMAP → SYSTEM CHORDS`) or use the System Tray menu to pop up the OSK over any app without stealing keyboard focus:

- **`D-Pad / Left Stick`:** Navigate keys (with hold-to-repeat)
- **`A`:** Type focused key &nbsp;•&nbsp; **`X`:** Backspace &nbsp;•&nbsp; **`Y`:** Space
- **`LB`:** Shift (double-tap for **Caps Lock**) &nbsp;•&nbsp; **`RB`:** Cycle layer (`ABC` → `123` → `SYM` → `MACRO`)
- **`LT / RT`:** Move text caret Left / Right &nbsp;•&nbsp; **`Start`:** Enter &nbsp;•&nbsp; **`B`:** Close OSK

### Quick Profiles

- **`DEFAULT`:** Left Stick cursor, Right Stick smooth scroll, `RT` Left Click, `LT` Right Click, D-Pad navigation, `Guide` Start Menu.
- **`MEDIA`:** Optimized for couch media playback (`A` Space, `B` Fullscreen `F`, `X` Escape, `Y` Mute, Bumpers/D-Pad media & volume).
- **`SOUTHPAW`:** Mirrors sticks and triggers for left-handed control in either Desktop or Game mode.
- **`FPS GAME`:** Left Stick `WASD` + outer-ring Auto-Sprint (`Left Shift`), Right Stick 3D camera look, `RT`/`LT` fire/aim, `A`/`B`/`X`/`Y` action keys.

### Installed vs. Portable Mode

| Edition | Config Location (`vicarius.ini`) | Best For |
| :--- | :--- | :--- |
| **Windows Installer (`.exe`)** | `%APPDATA%\Vicarius\vicarius.ini` | Standard installation in `Program Files`, Start Menu & optional Windows startup (`--minimized`). |
| **Portable (`.zip`)** | Next to `Vicarius.exe` (via `portable.flag`) | USB drives, zero-install setups, and keeping all settings self-contained in one folder. |

---

## Anti-Cheat Transparency Note

Vicarius injects input using standard Win32 `SendInput` with hardware scan codes (`KEYEVENTF_SCANCODE`). It works across Windows desktop apps, browsers, emulators, and single-player / indie PC games. Kernel-level anti-cheats (such as **Riot Vanguard**) intentionally block software-injected input by design.

---

## Build From Source & Packaging

Vicarius is a zero-dependency standalone C++20 application. CMake automatically fetches and statically builds **SDL3** (`release-3.4.20`) and **Dear ImGui** (`v1.91.8`) via `FetchContent`.

### MinGW-w64 (GCC + CMake)

```powershell
cmake -B build -G "MinGW Makefiles" -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

### One-Click Release Packaging

Builds `Vicarius.exe` in Release mode, verifies zero external MinGW DLL dependencies, and generates both `dist\Vicarius-Portable-v1.0.0.zip` and `dist\Vicarius-Setup-v1.0.0.exe` (via Inno Setup 6):

```powershell
.\package.ps1
```

---

## Credits & Licenses

- **Vicarius** — Licensed under the [MIT License](LICENSE).
- **[SDL3](https://github.com/libsdl-org/SDL)** — `zlib` License.
- **[Dear ImGui](https://github.com/ocornut/imgui)** — `MIT` License.
- **[Agdasima](https://github.com/google/fonts/tree/main/ofl/agdasima)** — Embedded typography licensed under **SIL Open Font License 1.1** ([`assets/fonts/OFL.txt`](assets/fonts/OFL.txt)).
- **[Inno Setup 6](https://jrsoftware.org/isinfo.php)** — Windows installer compiler.
