# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Geometry-Aware Stroke Planner & Performance Engine (`1.0.16`)**:
  - Restored `1.0.14` glyph geometry (`A-Z`, `0-9`, common punctuation): clean separated strokes avoiding `180°` foldbacks on `E, F, H, K, R, T, Y, 3`, 13-point rounded-bevel dual-bowl `B`, rectangular `O`/`0`, and full `0.16` straight-edge seam overlaps on closed paths (`O, D, Q, 0, 8, B, P, R`).
  - Smart readability-aware word wrapping: keeps short/medium words intact (`FEEDER`, `ROSHAN`, `GOOD / JOB`, `STOP / FEEDING / MID`) while automatically splitting excessively narrow words at compound/affix/syllable boundaries (`UNDERSTAND` -> `UNDER / STAND`, `UNBELIEVABLE` -> `UNBELI / EVABLE`), with readable height caps (`58/52/48 px` on 1080p) so text stays crisp without excessive ink travel.
  - **`Balanced1016`** default timing recovers **`1.0.9`** speed (`6 ms` deterministic QPC stepping, `6.5 px` straight cruise) while retaining **`1.0.14`** adaptive corner/reversal/endpoint precision zones (`2.0–3.5 px` inside `4.5 px` vertex pockets, `7–16 ms` corner dwells, and `48 ms` guaranteed QPC pen-up isolation with `HoldCtrlThroughout=0`).
  - Selectable fallbacks via the system tray menu or `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`: **`Balanced1016`** (Default), **`Quality1014`** (`1.0.14` Adaptive Fast), **`Reference1014`** (`3.0 px / 10 ms` safe fallback), **`Legacy109`** (`5.0 px / 6 ms` QPC classic pacing), and **`HoldCtrl1016`** (`Balanced1016` + continuous `Ctrl`).
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks with persistent GDI+ `UpdateLayeredWindow` surfaces, estimated duration display (`~X.XXs`) matching the exact shared schedule, `dwExtraInfo`-tagged `SendInput` allowing external Parsec/DeskIn input without feedback loops, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for version history from `1.0.9` through `1.0.16`.

## Hotkeys & Controls

Hotkeys are registered **only while `dota2.exe` is the foreground window**:

| Shortcut | Action |
|---|---|
| `Ctrl + Shift + Enter` | Open the text input & real-time preview overlay (if calibrated) |
| `Ctrl + Shift + Delete` | Start / redo on-screen drag calibration of the minimap area |

While the text input overlay is open:

| Key | Action |
|---|---|
| `A-Z`, `0-9`, punctuation, `Space` | Append uppercase character (intercepted before reaching Dota 2) |
| `Backspace` | Delete last character (`Ctrl + Backspace` deletes last word) |
| `Ctrl + U` / `Ctrl + Delete` | Clear input text |
| `Enter` | Close dialog and draw on the minimap |
| `Esc` | Cancel without drawing |

While drag calibration is active:

- **Left-click and drag** across the drawable minimap rectangle (minimum `40x40 px`).
- **`Esc` or Right-click** cancels calibration.

## First Launch & Calibration

1. Launch `MapDrawer.exe`.
2. When no valid calibration exists, a centered non-activating hint displays:
   `Ctrl + Shift + Del to calibrate`
3. Focus Dota 2 (in a match, demo hero, or lobby with the minimap visible) and press **`Ctrl + Shift + Delete`**.
4. Drag a rectangle over the minimap's drawable area.
5. Upon completion, a compact non-activating status bar stays visible **above** the calibrated minimap (without covering it) while Dota 2 is focused:
   ```
   Ctrl + Shift + Enter: Draw
   Ctrl + Shift + Del: Recalibrate
   ```
6. Calibration persists across restarts in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and rescales relative to Dota 2's live client rect and height across resolution/aspect changes.

## Build Instructions

### Prerequisites

- Windows 10 / 11 (x64)
- Visual Studio 2022 (or Build Tools 2022) with MSVC C++ toolchain and Windows 10/11 SDK
- CMake 3.20+
- (Optional, to regenerate `assets/app_icon.ico`) Python 3 with Pillow & NumPy

### Build Release EXE & Run Unit Tests

Run `build.bat` from the repository root, or execute via CMake in a `x64 Native Tools Command Prompt for VS 2022`:

```bat
cmake -S . -B build
cmake --build build --config Release --target MapDrawer mapdrawer_tests
copy /Y build\Release\MapDrawer.exe MapDrawer.exe
build\Release\mapdrawer_tests.exe
```

`MapDrawer.exe` statically links the MSVC CRT (`/MT`) and embeds `assets/app_icon.ico` + Per-Monitor DPI Awareness V2 manifest, importing only standard Windows system DLLs (`KERNEL32`, `USER32`, `GDI32`, `SHELL32`, `WINMM`, `gdiplus`).

## Architecture & Configuration

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) avoiding `180°` foldbacks on `E, F, H, K, R, T, Y, 3`, `1.0.14` 13-point rounded-bevel `B`, rectangular `O`/`0`, full `0.16` straight-edge seam overlaps on closed paths (`O, D, Q, 0, 8, B, P, R`), and uppercase text normalization.
- `src/layout.*`: Smart readability-aware word wrapping (`UNDER / STAND`, `UNBELI / EVABLE`, short/medium words intact), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), time-aware height ceilings (`48–58 px` on 1080p), near-collinear cleanup, sequential reading order, and bounds clamping.
- `src/config.*`: INI config persistence (`Version=16`), clean auto-migration from pre-`1.0.16` timing settings to `Balanced1016` while preserving `[Calibration]`, and resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector (`InterpolationMode=0/1/2/3`, where `3` skips micro-substeps on tiny edges and accelerates straight runs while decelerating in `4.5 px` corner/bevel/reversal/endpoint zones), QPC high-resolution waiting, `dwExtraInfo` self-input tagging, shared `estimateExecution`, and focus-loss safety guard.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Balanced1016`, `Quality1014`, `Reference1014`, `Legacy109`, `HoldCtrl1016`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Timing Tuning & Selectable Profiles (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu or edited directly without rebuilding:

| Profile | Mode & Ctrl Behavior | Intent |
|---|---|---|
| **`Balanced1016`** *(Default)* | `InterpolationMode=3` (`CruiseStepPx=6.5`, `MoveStepMs=6`, `2.0–3.5 px` inside `4.5 px` vertex zones, `7–16 ms` corner/end dwells, `48 ms` pen-up isolation), `HoldCtrlThroughout=0` | `1.0.16` default: recovers `1.0.9` speed while preserving `1.0.14` glyphs and vertex precision |
| **`Quality1014`** | `InterpolationMode=3`, `1.0.14` conservative adaptive pacing, `HoldCtrlThroughout=0` | More conservative `1.0.14` adaptive speed fallback |
| **`Reference1014`** | `InterpolationMode=2` (`3.0 px / 10 ms`), `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically tested `1.0.13` / `1.0.14` slow maximum-fidelity fallback |
| **`Legacy109`** | `InterpolationMode=2` (`5.0 px / 6 ms`), `60/7/12/10/.../3/24/10 ms`, `HoldCtrlThroughout=0` | Exact `1.0.9` pacing driven by deterministic QPC waits |
| **`HoldCtrl1016`** *(Experimental)* | Same as `Balanced1016` with `HoldCtrlThroughout=1` (`CtrlSettleMs=10`, `PostReleaseSettleMs=28`) | Isolates session-long `Ctrl` holding during drawing |

On first launch of `1.0.16`, any existing pre-`1.0.16` `[Timing]` section (`Version <= 15`) is migrated once to **`Balanced1016`** (`Version=16`) while preserving `[Calibration]` untouched. Changing `Profile=` in `config.ini` or the tray menu switches presets cleanly; manual numeric edits under `Profile=Custom` persist automatically.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **384,000 bytes (0.37 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.14 MB / 1.31 MB** |
| Idle CPU usage (3s window) | **0.00%** |
| Overlay activation & render latency | **1.36 ms** (hint) / **2.44 ms** (input + preview) |
| Unit, layout, smart-wrap, seam, UI-cache, hook & profile tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Schedule estimate comparison on the calibrated `217x218 px` (1080p) minimap comparing historical snapshots (`1.0.9`, `1.0.14 Reference`, `1.0.15 Speed`) and `1.0.16` profiles:

| Input | Historical `1.0.9` (`b83824d`) | Historical `1.0.14 Ref` (`0cf2e49`) | Historical `1.0.15 Speed` (`66519a2`) | **`1.0.16 Balanced`** *(Default)* | `1.0.14 Quality` (`Quality1014`) | `1.0.9 Classic` (`Legacy109` + `1.0.14` glyphs) | `1.0.16 + HoldCtrl` |
|---|---:|---:|---:|---:|---:|---:|---:|
| `GG` | `0.93s` | `2.44s` | `0.58s` | **`0.73s`** (`98` ev) | `1.01s` | `0.68s` | `0.72s` |
| `FEEDER` | `1.56s` | `5.54s` | `1.66s` | **`2.07s`** (`258` ev) | `2.91s` | `1.87s` | `2.01s` |
| `BUY BKB` | `2.53s` | `8.08s` | `1.78s` | **`2.16s`** (`288` ev) | `3.10s` | `2.02s` | `2.11s` |
| `UNDERSTAND` | `1.81s` *(tiny 21px)* | `6.42s` | `2.66s` | **`3.30s`** (`UNDER / STAND`) | `4.64s` | `2.95s` | `3.23s` |
| `STOP FEEDING MID` | `2.95s` | `10.36s` | `3.14s` | **`3.94s`** (`497` ev) | `5.54s` | `3.43s` | `3.84s` |
| `DO U GET IT?` | `2.40s` | `7.37s` | `2.08s` | **`2.56s`** (`324` ev) | `3.57s` | `2.32s` | `2.48s` |
| `I HAVE A BIG DICK` | `3.19s` | `10.04s` | `3.01s` | **`3.66s`** (`464` ev) | `5.15s` | `3.25s` | `3.57s` |
| `OOOO` | `1.37s` | `4.78s` | `1.19s` | **`1.51s`** (`206` ev) | `2.13s` | `1.43s` | `1.49s` |
| `BBBB` | `1.51s` | `6.02s` | `1.50s` | **`1.80s`** (`254` ev) | `2.56s` | `1.63s` | `1.78s` |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`), `mapdrawer_tests.exe` unit tests (resolution adaptation, smart word wrapping, time-aware height caps, `1.0.14` 13-point rounded `'B'`, closed-path seam overlaps, UI caching, overlay latency, focus abort, `dwExtraInfo` self-input tagging, external `LLKHF_INJECTED`/`LLMHF_INJECTED` hook acceptance, `ModifierTracker`, `VK_PACKET` decoding, `Version <= 15` to `Version=16` migration preserving calibration, tray profile switching, and schedule benchmarks), generated PNG preview inspection, executable size, and idle RAM/CPU were directly verified in this environment. Because automated shell sessions run on a non-interactive desktop (`SetForegroundWindow`/`SendInput` blocked) without an attached Dota 2 instance or Parsec/DeskIn client, `testSimulatedCanvasExecution` was skipped cleanly, and live in-game Dota 2 visual quality/fade verification and live Parsec/DeskIn remote-desktop testing of `1.0.16` remain to be verified by the user (`Reference1014` and `Legacy109` remain one-click fallbacks in the tray menu).

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
