# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware Stroke Planner & High-Speed Engine (`1.0.18`)**:
  - Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, and `0.16` straight-edge seam overlaps on `O, D, Q, 0, 8, B, P, R`).
  - Time-budget & readability-aware layout: preserves `1.0.14` readable proportions (`{68, 60, 54} px` ceilings on 1080p, avoiding both `48 px` cramping and `84 px` ink bloat) and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `UNBELIEVABLE` -> `UNBELI / EVABLE`, `FEEDER` intact).
  - **`InterpolationMode=4` Asymmetric Velocity Envelope (`~830 px/s` straight cruise)** with precision QPC finish (`< 1.35 ms` active-draw yield tail): cruises straight interiors cleanly at `5.1 px / 6 ms` (`835–864 px/s` straight speed), decelerates cleanly over `~8 px` approach shoulders (`422 px/s` -> `250 px/s` at corners/endpoints, `200 px/s` at reversals, `438 px/s` across bevels), never skips waits on micro-segments, and enforces `46/34/20 ms` (`ExpVel830`) or `52/42/26 ms` (`ExpVel830Safe`) stroke isolation (`HoldCtrlThroughout=0`).
  - **Safe `1.0.14` Default Retained (`Reference1014`)** until live in-game Dota 2 testing validates faster modes; tray menu & `config.ini` expose **`Reference1014`** (Default), **`Legacy109Exact`**, **`Quality1014`**, **`ExpVel830`**, **`ExpVel830Step8`**, **`ExpVel830Safe`**, and **`ExpFast400`**.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks, estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for version history (`1.0.9`–`1.0.18`) and root-cause findings.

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
- `src/layout.*`: Smart readability-aware word wrapping (`UNDER / STAND`, `UNBELI / EVABLE`, short/medium words intact), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), readable time-budget height ceilings (`{68, 60, 54} px` on 1080p preserving `1.0.14` glyph clarity without `84 px` bloat), near-collinear cleanup, sequential reading order, and bounds clamping.
- `src/config.*`: INI config persistence (`Version=18`), keeping `Reference1014` as safe default without silently promoting experimental profiles, rescuing broken `1.0.16` defaults cleanly, preserving `[Calibration]` and manual `Version=13` / `Custom` settings, and resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting dense QPC (`InterpolationMode=2`), historical `1.0.14` adaptive (`3`), `1.0.18` asymmetric velocity envelope (`4`, `~830 px/s` straight runs with precision QPC tail finish), and restored `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`), plus velocity/phase diagnostics (`ExecutionEstimate`, `DrawStats`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Reference1014`, `Legacy109Exact`, `Quality1014`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `ExpFast400`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Engineering Findings (`1.0.9` / `1.0.14` / `1.0.17` / `1.0.18`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: Direct measurement of `1.0.9` (`b83824d`) proves its `GetTickCount()` waits quantized onto `15.625 ms` boundaries (`5 px / 15.63 ms = ~320 px/s`, `77.95 ms` transitions, `~15.6 ms` corners), completing `I HAVE A BIG DICK` in `6.48s` rather than its nominal `3.19s`.
2. **Why `1.0.17` looked slightly worse than `1.0.14`**: `1.0.15`–`1.0.17` capped line heights at `{58, 52, 48} px`, cramping 2–3 line glyphs relative to `1.0.14` (`54.5 px` 3-line, `84 px` 2-line) while keeping `300 px/s` QPC (`SleepOnly` overshooting `+1.0–1.2 ms` per wait, e.g. `10 ms -> 11.21 ms` avg).
3. **`1.0.18` variable-speed solution**: Restores `{68, 60, 54} px` proportions, eliminates QPC `Sleep(1)` overshoot via a `< 1.35 ms` active-draw yield tail (`5.22s` nominal -> `5.25s` real clock), and uses an asymmetric velocity envelope (`InterpolationMode=4`): brief vertex takeoffs, `~830 px/s` interior straight runs (`5.1 px / 6 ms` or `6.7 px / 8 ms`), `~8 px` corner-approach deceleration (`422 -> 250 px/s`), zero wait skipping, and safe `46/34/20 ms` (`100 ms`) or `52/42/26 ms` (`120 ms`) stroke isolation.

### Timing Profiles & Live Testing Matrix (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu without rebuilding:

| Profile | Engine & Parameters | Scientific Role |
|---|---|---|
| **`Reference1014`** *(Default)* | `ScheduleQpc`, `InterpolationMode=2` (`3.0 px / 10 ms`), `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically verified `1.0.14` safe baseline retained as default |
| **`Legacy109Exact`** *(Historical Control)* | `Legacy109Gtc` (`GetTickCount()`), exact `1.0.9` step/dwell logic, `5.0 px / 6 ms` nominal (`~320 px/s` actual) | Reproduces exact historical `1.0.9` execution behavior |
| **`Quality1014`** *(Historical Control)* | `ScheduleQpc`, `InterpolationMode=3` (`CruiseStepPx=7.5`, `45/14/16/18/.../6/22/12 ms`), `HoldCtrlThroughout=0` | Exact historical `1.0.14` `AdaptiveFast` preset |
| **`ExpVel830`** *(Experimental 1.0.18)* | `ScheduleQpc`, `InterpolationMode=4`, `5.1 px / 6 ms` cruise (`850 nom -> ~835–864 px/s` straight), `3.8 px / 9 ms` approach, `2.5 px / 10 ms` corner/end, `3.5 px / 8 ms` bevel, `46/34/20 ms` transitions, `8/18/24/20 ms` dwells | Primary `~830 px/s` asymmetric velocity candidate |
| **`ExpVel830Step8`** *(Experimental 1.0.18)* | Same envelope as `ExpVel830` with `6.7 px / 8 ms` cruise (`838 px/s` nominal, `125 Hz`) | Tests `8 ms` cruise step cadence with ~10–14% fewer input events |
| **`ExpVel830Safe`** *(Experimental 1.0.18)* | Same `5.1 px / 6 ms` velocity envelope with conservative `52/42/26 ms` transitions & `10/22/26/22 ms` dwells | Isolates extra pen-up transition safety margin at `830 px/s` |
| **`ExpFast400`** *(Fallback Candidate)* | `ScheduleQpc`, `InterpolationMode=2` (`4.0 px / 10 ms`), `48/38/22 ms` transitions, `12/18/20/18 ms` dwells | Fastest uniform dense alternative if `830 px/s` straight cruise clips in-game |

### Suggested Live Dota 2 Validation Protocol

Test in a Demo Hero / Lobby match using the same calibrated minimap and all 11 regression inputs (`IIII`, `LLLL`, `OOOO`, `BBBB`, `GG`, `FEEDER`, `BUY BKB`, `UNDERSTAND`, `STOP FEEDING MID`, `DO U GET IT?`, `I HAVE A BIG DICK`):
1. Confirm **`1.0.14 Reference`** *(Default)* draws cleanly at the restored `{68, 60, 54} px` layout proportions.
2. Test **`Experimental 1.0.18: 830px/s Adaptive (ExpVel830)`**: verify zero diagonal connections, complete strokes, crisp `'B'`/`'D'`/`'R'`/`'S'`/`'K'`/`'8'` shapes, consistent repeated letters, and low fade across `I HAVE A BIG DICK` and `STOP FEEDING MID`.
3. If `ExpVel830` shows any connection or bevel sensitivity, compare **`ExpVel830Safe`** (`120 ms` transitions) and **`ExpVel830Step8`** (`8 ms` cruise), or **`ExpFast400`** (`400 px/s` uniform dense).
4. Report live results before promoting an experimental profile to default.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **395,776 bytes (0.38 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.13 MB / 1.31 MB** |
| Idle CPU usage (3s window) | **0.00%** |
| Overlay activation & render latency | **0.94 ms** (hint) / **2.09 ms** (input + preview) |
| Offline unit, migration & diagnostic tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Schedule & velocity comparison on the calibrated `217x218 px` (1080p) minimap (`ExpVel830` reports `M+D+T`, `events`, expected straight-segment speed vs average drawing speed; `Legacy109Exact` reports `Effective 15.625ms-tick / Nominal`):

| Input (`Scale px`) | Real `1.0.9` Meas. (`b83824d`) | `Ref1014` *(Default)* | `Leg109GTC` (`Eff / Nom`) | `Qual1014` | `ExpFast400` | **`ExpVel830`** *(M+D+T, ev, Straight / Avg)* | `ExpVel830Step8` | `ExpVel830Safe` |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `IIII` (`68.0x68.0`) | `1.49s` | `1.74s` (`114`) | `1.25 / 0.65s` | `0.87s` | `1.15s` | **`0.90s`** (`0.41+0.08+0.41`, `86`, `846/553`) | `0.89s` (`74`) | `0.99s` |
| `LLLL` (`61.0x68.0`) | `1.62s` | `2.38s` (`166`) | `1.75 / 0.87s` | `1.20s` | `1.58s` | **`1.24s`** (`0.68+0.15+0.41`, `126`, `840/509`) | `1.24s` (`110`) | `1.35s` |
| `OOOO` (`58.0x68.0`) | `2.88s` | `4.34s` (`326`) | `3.25 / 1.55s` | `2.25s` | `2.92s` | **`2.25s`** (`1.48+0.37+0.41`, `246`, `848/484`) | `2.27s` (`218`) | `2.41s` |
| `BBBB` (`56.5x68.0`) | `3.31s` | `5.62s` (`386`) | `3.75 / 1.71s` | `2.79s` | `3.47s` | **`2.58s`** (`1.62+0.55+0.41`, `302`, `801/470`) | `2.64s` (`278`) | `2.79s` |
| `GG` (`68.0x68.0`) | `2.00s` | `2.14s` (`160`) | `1.66 / 0.80s` | `1.11s` | `1.42s` | **`1.12s`** (`0.73+0.18+0.21`, `124`, `864/469`) | `1.13s` (`108`) | `1.21s` |
| `FEEDER` (`38.0x55.1`) | `2.95s` | `5.54s` (`340`) | `3.58 / 1.89s` | `2.91s` | `3.54s` | **`3.00s`** (`1.41+0.49+1.11`, `274`, `854/418`) | `3.04s` (`256`) | `3.31s` |
| `BUY BKB` (`60.0x60.0`) | `5.68s` | `6.66s` (`447`) | `4.56 / 2.16s` | `3.39s` | `4.21s` | **`3.29s`** (`1.90+0.59+0.81`, `353`, `835/469`) | `3.30s` (`321`) | `3.57s` |
| `UNDERSTAND` (`44.5x60.0`) | `3.24s` *(21px)* | `8.97s` (`614`) | `6.33 / 3.07s` | `4.80s` | `5.88s` | **`4.76s`** (`2.70+0.75+1.31`, `486`, `845/464`) | `4.81s` (`444`) | `5.14s` |
| `STOP FEEDING MID` (`34.5x50.0`) | `5.65s` | `10.36s` (`657`) | `7.03 / 3.58s` | `5.63s` | `6.65s` | **`5.71s`** (`2.94+0.97+1.81`, `541`, `840/412`) | `5.82s` (`514`) | `6.24s` |
| `DO U GET IT?` (`54.0x54.0`) | `4.89s` | `7.29s` (`469`) | `4.94 / 2.48s` | `3.74s` | `4.71s` | **`3.87s`** (`1.98+0.58+1.31`, `376`, `846/452`) | `3.87s` (`340`) | `4.23s` |
| `I HAVE A BIG DICK` (`44.5x54.0`) | `6.48s` | `9.96s` (`648`) | `6.86 / 3.41s` | `5.28s` | `6.50s` | **`5.39s`** (`2.84+0.84+1.71`, `528`, `845/441`) | `5.44s` (`484`) | `5.87s` |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`), `mapdrawer_tests.exe` unit & velocity-envelope diagnostics, Windows QPC timer calibration (`SleepOnly` vs `<1.35 ms` `YieldProcessor` tail), preview PNG inspection, executable size, and idle RAM/CPU were directly verified in this environment. Because automated shell sessions run on a non-interactive desktop (`SetForegroundWindow`/`SendInput` blocked) without an attached Dota 2 instance or Parsec/DeskIn client, `testSimulatedCanvasExecution` was skipped cleanly, and **live in-game Dota 2 visual quality, fade behavior, absence of unintended connections/clipping at `~830 px/s`, and live Parsec/DeskIn testing remain unverified here** until tested interactively by the user. `Reference1014` therefore remains the safe default.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
