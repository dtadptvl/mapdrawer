# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Geometry-Aware Stroke Planner & Diagnostic Execution Engine (`1.0.17`)**:
  - Clean geometric glyph set (`1.0.14` rounded-bevel dual-bowl `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, and `0.16` straight-edge seam overlaps on `O, D, Q, 0, 8, B, P, R`).
  - Smart readability-aware word wrapping: keeps short/medium words intact (`FEEDER`, `ROSHAN`, `GOOD / JOB`, `STOP / FEEDING / MID`) while splitting overly narrow long words (`UNDERSTAND` -> `UNDER / STAND`, `UNBELIEVABLE` -> `UNBELI / EVABLE`).
  - **Safe `1.0.14` Reference Default (`Reference1014`)**: Known empirically acceptable `3.0 px / 10 ms` dense QPC baseline (`HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms`) retained as default until faster experimental profiles are live-verified in Dota 2.
  - **Restored Historical Controls & Controlled Experiments** via tray menu or `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`: **`Legacy109Exact`** (exact `1.0.9` `GetTickCount` `5px/6ms` implementation), **`Quality1014`** (`1.0.14` `AdaptiveFast`), **`ExpLean300`** (`3px/10ms` + lean `48/38/22 ms` transitions), **`ExpStep333`** (`5px/15ms` QPC matching `1.0.9` real wall speed), and **`ExpFast400`** (`4px/10ms` + lean transitions).
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks with persistent GDI+ `UpdateLayeredWindow` surfaces, estimated duration display (`~X.XXs`), `dwExtraInfo`-tagged `SendInput` allowing external Parsec/DeskIn input without feedback loops, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for root-cause analysis and version history (`1.0.9`–`1.0.17`).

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
- `src/config.*`: INI config persistence (`Version=17`), safe recovery from `1.0.16` experimental auto-promotion back to `Reference1014`, preservation of manual pre-`1.0.16` and `Custom` settings preserving `[Calibration]`, and resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting both deterministic QPC schedules (`ExecutionMode::ScheduleQpc`) and restored exact `1.0.9` `GetTickCount()` execution (`ExecutionMode::Legacy109Gtc`), `dwExtraInfo` self-input tagging, shared `estimateExecution` & live `DrawStats` phase timing (`move`/`dwell`/`transition`), and focus-loss safety guard.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Reference1014`, `Legacy109Exact`, `Quality1014`, `ExpLean300`, `ExpStep333`, `ExpFast400`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Root Cause Summary (`1.0.9` vs `1.0.14` vs `1.0.16`)

1. **`1.0.9` real timing vs nominal timing**: Empirical measurement of `1.0.9` (`b83824d`) on Windows proves its `GetTickCount()` wait loop phase-locked onto `15.625 ms` OS ticks. Instead of nominal `5 px / 6 ms` (`833 px/s`) and `27/19/10 ms` waits, `1.0.9` actually executed at **`5 px / 15.63 ms` (`~320 px/s`)**, **`31.2 ms` pre-move + `31.3 ms` pre-down + `15.5 ms` post-down (`78 ms` stroke isolation)**, and **`15.6 ms` corner dwells** (`6.48s` real wall time on `I HAVE A BIG DICK`).
2. **Why `1.0.16` failed in live Dota 2**: `1.0.16` ran `1.0.9`'s small *nominal* numbers through a `1 ms` QPC timer (`26 ms` pre-move `< 33.3 ms` Dota tick, `22 ms` pre-down, `8 ms` Ctrl settle, `12 ms` post-down) and `6.5 px / 6 ms` (`1083 px/s`) adaptive cruising, causing diagonal stroke bridges, dropped short strokes, inconsistent glyph phase, and distortion — compounded by silent migration to default.
3. **`1.0.17` recovery design**: Keeps `1.0.14 Reference` as safe default (`Reference1014`), restores the exact `1.0.9` execution path as `Legacy109Exact`, retains historical `Quality1014`, and exposes three single-variable dense QPC experiments with `48 ms` pre-move + `38 ms` pre-down + `22 ms` post-down (`108 ms`) stroke isolation.

### Timing Profiles & Live Testing Matrix (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu without rebuilding:

| Profile | Engine & Parameters | Scientific Role |
|---|---|---|
| **`Reference1014`** *(Default)* | `ScheduleQpc`, `InterpolationMode=2` (`3.0 px / 10 ms`), `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically verified safe acceptable-quality baseline |
| **`Legacy109Exact`** *(Historical Control)* | `Legacy109Gtc` (`GetTickCount()`), exact `1.0.9` step/dwell logic, `5.0 px / 6 ms` nominal (`~320 px/s` actual) | Reproduces exact historical `1.0.9` execution on `1.0.14` glyph paths |
| **`Quality1014`** *(Historical Control)* | `ScheduleQpc`, `InterpolationMode=3` (`CruiseStepPx=7.5`, `45/14/16/18/.../6/22/12 ms`), `HoldCtrlThroughout=0` | Exact historical `1.0.14` `AdaptiveFast` preset |
| **`ExpLean300`** *(Experimental)* | `ScheduleQpc`, `3.0 px / 10 ms` (`300 px/s`), `48 ms` pre-move, `38 ms` pre-down, `22 ms` post-down, `12/18 ms` dwells | Isolates trimmed dwells & `>1`-tick transitions at unchanged `1.0.14` velocity |
| **`ExpStep333`** *(Experimental)* | `ScheduleQpc`, `5.0 px / 15 ms` (`333 px/s`), same `48/38/22 ms` transitions & `12/18 ms` dwells | Reproduces `1.0.9`'s real effective `~320 px/s` speed deterministically on QPC |
| **`ExpFast400`** *(Experimental)* | `ScheduleQpc`, `4.0 px / 10 ms` (`400 px/s`), same `48/38/22 ms` transitions & `12/18 ms` dwells | Isolates `+33%` velocity step (`400 px/s`) over `Reference1014` |

When upgrading from `1.0.16` (`Version=16`, `Profile=Balanced1016` or `HoldCtrl1016`), `loadConfig()` automatically restores **`Reference1014`** while preserving `[Calibration]`. Manual `Version=13` or `Profile=Custom` configurations are preserved untouched.

### Suggested Live Dota 2 Validation Protocol

Test in a Demo Hero / Lobby match using the same calibrated minimap and phrases (`IIII`, `OOOO`, `BBBB`, `FEEDER`, `BUY BKB`, `UNDERSTAND`, `STOP FEEDING MID`, `DO U GET IT?`, `I HAVE A BIG DICK`):
1. Confirm **`1.0.14 Reference`** draws cleanly as baseline.
2. Switch tray menu to **`1.0.9 Historical Control`** to verify `GetTickCount()` control behavior vs `Reference`.
3. Test **`ExpLean300`** -> **`ExpStep333`** -> **`ExpFast400`** in order; check for zero diagonal bridges, zero missing strokes, consistent repeated glyphs, and complete message readability before fade.
4. Report which profile works cleanly before promoting any faster profile to default.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **389,120 bytes (0.37 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.15 MB / 1.30 MB** |
| Idle CPU usage (3s window) | **0.00%** |
| Overlay activation & render latency | **0.94 ms** (hint) / **2.17 ms** (input + preview) |
| Offline unit, migration & diagnostic tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Schedule estimate comparison on the calibrated `217x218 px` (1080p) minimap (`Total(Move+Dwell+Trans, events)` where shown; `Legacy109Exact` reports `Effective 15.625ms-tick / Nominal`):

| Input | Real `1.0.9` Meas. (`b83824d`) | `Ref1014` *(Default)* | `Leg109GTC` (`Eff / Nom`, `ev`) | `Qual1014` | `ExpLean300` | `ExpStep333` | `ExpFast400` *(M+D+T, ev)* |
|---|---:|---:|---:|---:|---:|---:|---:|
| `IIII` | `1.49s` | `1.62s` (`0.76+0.16+0.70`, `102`) | `1.12s / 0.60s` (`70`) | `0.83s` (`70`) | `1.27s` (`102`) | `1.17s` (`70`) | **`1.07s`** (`0.56+0.07+0.44`, `82`) |
| `LLLL` | `1.62s` | `2.22s` (`1.20+0.32+0.70`, `150`) | `1.62s / 0.83s` (`102`) | `1.16s` (`102`) | `1.78s` (`150`) | `1.66s` (`102`) | **`1.46s`** (`0.88+0.14+0.44`, `118`) |
| `OOOO` | `2.88s` | `4.06s` (`2.56+0.80+0.70`, `298`) | `3.00s / 1.45s` (`190`) | `2.13s` (`194`) | `3.36s` (`298`) | `3.02s` (`190`) | **`2.72s`** (`1.92+0.36+0.44`, `234`) |
| `BBBB` | `3.31s` | `5.42s` (`2.96+1.76+0.70`, `366`) | `3.62s / 1.66s` (`230`) | `2.56s` (`238`) | `4.07s` (`366`) | `3.51s` (`230`) | **`3.35s`** (`2.24+0.67+0.44`, `294`) |
| `GG` | `2.00s` | `1.96s` (`1.20+0.40+0.36`, `142`) | `1.41s / 0.71s` (`88`) | `1.01s` (`92`) | `1.60s` (`142`) | `1.39s` (`88`) | **`1.24s`** (`0.84+0.18+0.22`, `106`) |
| `FEEDER` | `2.95s` | `5.54s` (`2.55+1.10+1.89`, `340`) | `3.58s / 1.89s` (`229`) | `2.91s` (`251`) | `4.22s` (`340`) | `3.83s` (`229`) | **`3.54s`** (`1.86+0.48+1.20`, `271`) |
| `BUY BKB` | `5.68s` | `6.17s` (`3.11+1.68+1.38`, `398`) | `4.27s / 2.05s` (`271`) | `3.10s` (`279`) | `4.65s` (`398`) | `4.30s` (`271`) | **`3.74s`** (`2.20+0.67+0.87`, `307`) |
| `UNDERSTAND` | `3.24s` *(21px)* | `8.59s` (`4.64+1.72+2.23`, `575`) | `6.02s / 2.97s` (`383`) | `4.64s` (`405`) | `6.81s` (`575`) | `6.25s` (`383`) | **`5.58s`** (`3.41+0.76+1.41`, `452`) |
| `STOP FEEDING MID` | `5.65s` | `10.11s` (`4.84+2.19+3.08`, `632`) | `6.73s / 3.46s` (`429`) | `5.54s` (`480`) | `7.75s` (`632`) | `7.12s` (`429`) | **`6.42s`** (`3.51+0.96+1.95`, `499`) |
| `DO U GET IT?` | `4.89s` | `6.80s` (`3.18+1.40+2.23`, `421`) | `4.58s / 2.35s` (`291`) | `3.57s` (`310`) | `5.18s` (`421`) | `4.83s` (`291`) | **`4.34s`** (`2.34+0.59+1.41`, `337`) |
| `I HAVE A BIG DICK` | `6.48s` | `9.53s` (`4.68+1.94+2.91`, `605`) | `6.48s / 3.27s` (`413`) | `5.15s` (`445`) | `7.36s` (`605`) | `6.82s` (`413`) | **`6.09s`** (`3.41+0.84+1.84`, `478`) |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`), `mapdrawer_tests.exe` unit & diagnostic tests, Windows `GetTickCount()` real-clock measurement of `1.0.9`, executable size, and idle RAM/CPU were directly verified in this environment. Because automated shell sessions run on a non-interactive desktop (`SetForegroundWindow`/`SendInput` blocked) without an attached Dota 2 instance or Parsec/DeskIn client, `testSimulatedCanvasExecution` was skipped cleanly, and **live in-game Dota 2 visual quality, fade behavior, zero unintended connections, and Parsec/DeskIn end-to-end verification remain unverified here** until tested interactively by the user. `Reference1014` therefore remains the safe default.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
