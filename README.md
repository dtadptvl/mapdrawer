# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Geometry-Aware Stroke Planner & Speed Engine (`V15`)**:
  - Refined geometric glyph set (`A-Z`, `0-9`, common punctuation) eliminating error-prone `180°` retraced foldbacks on `E, F, H, K, R, T, Y, 3`, pointed dual-bowl `B` reducing micro-segments, rectangular `O`/`0`, and straight-edge seam overlaps on closed paths (`O, D, Q, 0, 8, B, P, R`).
  - Smart readability-aware word wrapping: keeps short/medium words intact (`FEEDER`, `ROSHAN`, `GOOD / JOB`, `STOP / FEEDING / MID`) while automatically splitting excessively narrow words at meaningful compound/affix/syllable boundaries (`UNDERSTAND` -> `UNDER / STAND`, `UNBELIEVABLE` -> `UNBELI / EVABLE`), with time-aware readable height caps (`46–56 px`) so short messages don't double ink distance.
  - Selectable timing profiles via the system tray menu or `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`: **`Reference`** (verified `3.0 px / 10 ms` safe fallback default, `HoldCtrlThroughout=0`), **`AdaptiveVelocity`** (velocity-isolated), **`AdaptiveFast`** (V14 balanced candidate), **`Speed`** (V15 high-speed communication profile: `10.5 px / 8 ms` cruise, `3.5 px` corner/end zones, `42 ms` inter-stroke release gap, `HoldCtrlThroughout=0`), and **`AdaptiveHoldCtrl`** (isolates continuous `Ctrl` holding).
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks with persistent GDI+ `UpdateLayeredWindow` surfaces, estimated duration display (`~X.XXs`) matching the exact shared schedule, `dwExtraInfo`-tagged `SendInput` allowing external Parsec/DeskIn input without feedback loops, original cursor restoration, and instant focus-loss abort.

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

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) avoiding `180°` foldbacks on `E, F, H, K, R, T, Y, 3`, pointed dual-bowl `B`, rectangular `O`/`0`, straight-edge seam overlaps on closed paths (`O, D, Q, 0, 8, B, P, R`), and uppercase text normalization.
- `src/layout.*`: Smart readability-aware word wrapping (keeping medium words whole and splitting overly narrow long words at compound/syllable boundaries such as `UNDER / STAND`), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), time-aware height ceilings (`46–56 px`), near-collinear cleanup, deterministic reading order, and bounds clamping.
- `src/config.*`: INI config persistence (`Timing v14/V15` presets preserving existing manual V13/Reference settings and calibration) and resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector (`InterpolationMode=0/1/2/3`, where `3` skips micro-substeps on tiny edges and accelerates straight runs while decelerating in corner/reversal/endpoint pockets), tagging all drawing, modifier, cleanup, and cursor-restore events via `dwExtraInfo`, shared `estimateExecution`, and focus-loss safety guard.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Reference`, `AdaptiveVelocity`, `AdaptiveFast`, `Speed`, `AdaptiveHoldCtrl`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Timing Tuning & Selectable Profiles (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu or edited directly without rebuilding:

| Profile | Mode & Ctrl Behavior | Intent |
|---|---|---|
| **`Reference`** *(Default)* | `InterpolationMode=2` (`3.0 px / 10 ms`), `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically verified readable baseline preserved as safe default |
| **`AdaptiveVelocity`** *(Experimental)* | `InterpolationMode=3` (`CruiseStepPx=6.5`), Reference pauses (`HoldCtrlThroughout=0`) | Isolates straight-run acceleration + vertex precision zones |
| **`AdaptiveFast`** *(Experimental)* | `InterpolationMode=3` (`CruiseStepPx=7.5`, `4.5 px` zones at `2.0–2.5 px`), trimmed dwells (`14–22 ms`), `HoldCtrlThroughout=0` | Balanced conservative speed candidate |
| **`Speed`** *(Experimental V15)* | `InterpolationMode=3` (`CruiseStepPx=10.5`, `MoveStepMs=8`, `3.5 px` corner/end zones at `3.5 px`), lean dwells (`4–16 ms`), `HoldCtrlThroughout=0` | Fast practical communication profile prioritizing total time before fade |
| **`AdaptiveHoldCtrl`** *(Experimental)* | Same as `AdaptiveFast` with `HoldCtrlThroughout=1` | Isolates session-long `Ctrl` holding |

Existing manual `Version=13` `[Timing]` settings are preserved untouched on load. Changing `Profile=` in `config.ini` switches presets cleanly while leaving custom edits under `Profile=<name>` or `Profile=Custom` intact.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **383,488 bytes (0.37 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.15 MB / 1.31 MB** |
| Idle CPU usage (3s window) | **0.00%** |
| Overlay activation & render latency | **1.79 ms** (hint) / **2.86 ms** (input + preview) |
| Unit, layout, smart-wrap, seam, UI-cache, hook & speed tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Schedule estimate comparison on the calibrated `217x218 px` minimap across V15 benchmark inputs (`Reference` safe default vs. experimental faster profiles):

| Input | Layout (`lines`, `W x H px`) | `Reference` (Default) | `AdaptiveVelocity` | `AdaptiveFast` | `Speed` (V15) | `AdaptiveHoldCtrl` |
|---|---|---:|---:|---:|---:|---:|
| `GG` | `1` (`56.0x56.0`) | `1.86s` | `1.52s` | `1.01s` | **`0.58s`** (`70` ev) | `1.00s` |
| `FEEDER` | `1` (`38.0x55.1`) | `5.52s` | `4.80s` | `2.86s` | **`1.66s`** (`188` ev) | `2.72s` |
| `ROSHAN` | `1` (`37.0x53.6`) | `5.41s` | `4.66s` | `2.92s` | **`1.71s`** (`193` ev) | `2.81s` |
| `BUY BKB` | `2` (`50.0x50.0`) | `5.79s` | `4.91s` | `3.02s` | **`1.78s`** (`215` ev) | `2.92s` |
| `UNDERSTAND` | `2` (`44.5x50.0`, `UNDER / STAND`) | `8.39s` | `7.23s` | `4.57s` | **`2.66s`** (`305` ev) | `4.40s` |
| `UNBELIEVABLE` | `2` (`37.5x50.0`, `UNBELI / EVABLE`) | `8.90s` | `7.71s` | `4.80s` | **`2.88s`** (`331` ev) | `4.61s` |
| `GOOD JOB` | `2` (`50.0x50.0`) | `6.29s` | `5.22s` | `3.36s` | **`1.88s`** (`226` ev) | `3.27s` |
| `STOP FEEDING MID` | `3` (`34.5x46.0`) | `10.06s` | `8.80s` | `5.42s` | **`3.14s`** (`357` ev) | `5.18s` |
| `DO U GET IT?` | `3` (`46.0x46.0`) | `6.72s` | `5.83s` | `3.49s` | **`2.08s`** (`239` ev) | `3.32s` |
| `I HAVE A BIG DICK` | `3` (`44.5x46.0`) | `9.40s` | `8.15s` | `5.06s` | **`3.01s`** (`342` ev) | `4.83s` |
| `OOOO` | `1` (`56.0x56.0`) | `3.98s` | `3.14s` | `2.09s` | **`1.19s`** (`142` ev) | `2.04s` |
| `BBBB` | `1` (`56.0x56.0`) | `4.92s` | `4.08s` | `2.53s` | **`1.50s`** (`190` ev) | `2.48s` |

> **Verification scope note**: Offline build, unit tests (`mapdrawer_tests.exe` covering resolution adaptation, smart word wrapping, time-aware scale caps, closed-path seam overlaps, UI caching, overlay latency, focus abort, `dwExtraInfo` self-input tagging, external `LLKHF_INJECTED`/`LLMHF_INJECTED` hook acceptance, `ModifierTracker`, `VK_PACKET` decoding, config preservation/switching, and schedule target estimates), preview PNG inspection, executable size, and idle RAM/CPU were directly verified in this environment. Because automated shell sessions run on a non-interactive desktop (`SetForegroundWindow`/`SendInput` blocked) without an attached Dota 2 instance or Parsec/DeskIn client, `testSimulatedCanvasExecution` was skipped cleanly, and live in-game Dota 2 evaluation of **`Speed`** / **`AdaptiveFast`** / **`AdaptiveVelocity`** / **`AdaptiveHoldCtrl`** (actual fade retention, readability at high speed, closed-seam closure, corner fidelity, and live Parsec/DeskIn interaction) remains unverified here. `Reference` remains the default fallback until live in-game testing validates the faster profiles.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
