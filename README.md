# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware Stroke Planner & Endpoint Fidelity Engine (`1.0.20`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical scale and word wrapping.
  - Time-budget & readability-aware layout: preserves `1.0.14` readable proportions (`{68, 60, 54} px` ceilings on 1080p) and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `UNBELIEVABLE` -> `UNBELI / EVABLE`, `FEEDER` intact).
  - **`InterpolationMode=6` Endpoint-Hardened Velocity Envelope (`1.0.20`)**: Preserves `~843–862 px/s` straight-segment cruise and `1.0.19` short-segment full precision while fixing `shoulderEntryStart` (`clampStep < 2.0`) cruise overshoot and exposing three orthogonal terminal-endpoint improvements: adaptive **Endpoint Landing Zone** (`14–15 px`, `~200–320 px/s` deceleration), extended **Endpoint Dwell** (`36–42 ms`), and **Stroke-Aligned Endpoint Retrace** (`3.5–4.0 px` strictly along existing stroke ink before `LEFTUP`).
  - **Safe `1.0.14` Default Retained (`Reference1014`)** with existing `Version=18/19` user configs preserved untouched; tray menu & `config.ini` expose **`Reference1014`** (Default), **`Legacy109Exact`**, **`Quality1014`**, **`Fidelity1020`**, **`Fidelity1020Land`**, **`Fidelity1020Dwell`**, **`Fidelity1020Retrace`**, **`Fidelity1019`**, **`Fidelity1019Env`**, **`ExpVel830`**, **`ExpVel830Step8`**, **`ExpVel830Safe`**, and **`ExpFast400`**.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for version history (`1.0.9`–`1.0.20`) and root-cause findings.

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

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) supporting both `GlyphSet::Reference1014` and `GlyphSet::Targeted1019` (2-stroke `'A'` avoiding `180°` crossbar retrace, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, `0.16`-height `'?'` dot), `13`-point rounded-bevel `'B'`, rectangular `'O'`/`'0'`, and uppercase text normalization.
- `src/layout.*`: Smart readability-aware word wrapping (`UNDER / STAND`, `UNBELI / EVABLE`, short/medium words intact), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), readable time-budget height ceilings (`{68, 60, 54} px` on 1080p), `GlyphSet` forwarding, near-collinear cleanup, sequential reading order, and bounds clamping.
- `src/config.*`: INI config persistence (`Version=20`, including `GlyphSet` and `EndLandingZonePx` / `EndCoreZonePx` / `EndApproachStep*` / `EndRetrace*` parameters), keeping `Reference1014` as safe default without silently overwriting existing `Version=18/19` or `Custom` user configs, rescuing broken `1.0.16` defaults cleanly, preserving `[Calibration]`, and resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting dense QPC (`InterpolationMode=2`), historical `1.0.14` adaptive (`3`), `1.0.18` velocity envelope (`4`), `1.0.19` short-segment precision envelope (`5`), `1.0.20` endpoint-hardened envelope (`6`, landing zone + overshoot fix + stroke-aligned terminal retrace `emitEndpointRetrace`), and restored `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Reference1014`, `Legacy109Exact`, `Quality1014`, `Fidelity1020`, `Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1020Retrace`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `ExpFast400`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Engineering Findings (`1.0.9` / `1.0.14` / `1.0.18` / `1.0.19` / `1.0.20`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: Direct measurement of `1.0.9` (`b83824d`) proves its `GetTickCount()` waits quantized onto `15.625 ms` boundaries (`5 px / 15.63 ms = ~320 px/s`, `77.95 ms` transitions, `~15.6 ms` corners), completing `I HAVE A BIG DICK` in `6.48s` rather than its nominal `3.19s`.
2. **`1.0.18`–`1.0.19` straight speed & short-segment precision**: Restoring `{68, 60, 54} px` layout ceilings and QPC `< 1.35 ms` `YieldProcessor` finish achieved `~830 px/s` straight runs, while `InterpolationMode=5` (`Fidelity1019`) + `Targeted1019` fixed short bevel/hook cruise bugs and `'A'` crossbars.
3. **`1.0.20` endpoint truncation root cause on independent stems (`I`, `H`, `K`, `T`)**:
   - Inspection of `emitVelocityEnvelopeSegment()` showed `50, 54, 60 px` vertical stems hit `0 < (shoulderEntryStart - d) < 1.5 px` (`0.2–1.3 px`), skipping deceleration clamping and firing a `5.1 px / 6 ms` (`850 px/s`) cruise hop straight into the last `~3–4 px`.
   - Unlike continuous `C`, `D`, `G` vertical segments (which pause `24 ms` at an internal corner and hold `LEFTDOWN` for another `100+ ms` along their horizontal leg), independent `I`/`H`/`K`/`T` straight stems covered their final `16 px` in only `~54–56 ms` (`4` moves including `25 ms` `endDwellMs`) right before `LEFTUP` — leaving too little deceleration and dwell before stroke release.
   - `InterpolationMode=6` (`Fidelity1020`, `Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1020Retrace`) eliminates shoulder overshoot and isolates terminal landing deceleration (`~80–95 ms` across final `16 px`), extended `42 ms` endpoint dwell, and backward stroke-aligned retrace (`0` overshoot / `<= 1.05 px` rounding bound along stroke ink) for independent testing.

### Timing Profiles & Live Testing Matrix (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu without rebuilding:

| Profile | Engine & Parameters | Scientific Role |
|---|---|---|
| **`Reference1014`** *(Default)* | `ScheduleQpc`, `InterpolationMode=2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically verified `1.0.14` safe baseline retained as default |
| **`Legacy109Exact`** *(Historical Control)* | `Legacy109Gtc` (`GetTickCount()`), exact `1.0.9` step/dwell logic, `5.0 px / 6 ms` nominal (`~320 px/s` actual) | Reproduces exact historical `1.0.9` execution behavior |
| **`Quality1014`** *(Historical Control)* | `ScheduleQpc`, `InterpolationMode=3` (`CruiseStepPx=7.5`, `45/14/16/18/.../6/22/12 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0` | Exact historical `1.0.14` `AdaptiveFast` preset |
| **`Fidelity1020`** *(Experimental 1.0.20 Combined)* | `ScheduleQpc`, `InterpolationMode=6`, `GlyphSet=1`, `850 nom -> ~843–862 px/s` cruise, `14 px` terminal landing (`7 px` core @ `2.2 px / 11 ms`), `36 ms` dwell, conditional `3.5 px` retrace (`20 ms` pre + `10 ms` step + `12 ms` post) only on 2-vertex straight strokes `>= 18 px` | Combined `1.0.20` endpoint fidelity candidate (`~+4.8%..+10.1%` vs `Fidelity1019` on phrases) |
| **`Fidelity1020Land`** *(1.0.20 Control)* | Same `Mode 6` + `15 px` adaptive terminal landing zone (`7.5 px` core @ `2.1 px / 11 ms`, `3.2 px / 10 ms` shoulder), `25 ms` dwell, zero retrace | Isolates extended terminal landing zone independently |
| **`Fidelity1020Dwell`** *(1.0.20 Control)* | Same `Mode 6` + overshoot fix, `8 px` landing zone, `42 ms` terminal `endDwellMs`, zero retrace | Isolates extended terminal dwell (`> 33 ms`) independently |
| **`Fidelity1020Retrace`** *(1.0.20 Control)* | Same `Mode 6` + overshoot fix, `8 px` zone, `18 ms` endpoint hold + `4.0 px` backward retrace (`2 x 2.0 px` @ `10 ms`) + `12 ms` post-hold on segments `>= 18 px` | Isolates stroke-aligned terminal retracing independently |
| **`Fidelity1019`** *(1.0.19 Control)* | `ScheduleQpc`, `InterpolationMode=5`, `GlyphSet=1` (`Targeted1019`), `5.1 px / 6 ms` cruise, short-segment precision, `15/24/28/25 ms` dwells | Unchanged `1.0.19` baseline for live A/B comparison |
| **`Fidelity1019Env`** *(1.0.19 A/B Control)* | Same `InterpolationMode=5` precision envelope on unchanged `GlyphSet=0` (`1.0.14` glyphs) | Unchanged `1.0.19` envelope-only control |
| **`ExpVel830`** *(1.0.18 Control)* | `ScheduleQpc`, `InterpolationMode=4`, `5.1 px / 6 ms` cruise, `46/34/20 ms` transitions, `8/18/24/20 ms` dwells | Unchanged `1.0.18` control |
| **`ExpVel830Step8`** *(1.0.18 Control)* | Same envelope as `ExpVel830` with `6.7 px / 8 ms` cruise (`838 px/s`, `125 Hz`) | Unchanged `1.0.18` 8 ms cadence control |
| **`ExpVel830Safe`** *(1.0.18 Control)* | Same `5.1 px / 6 ms` envelope with `52/42/26 ms` transitions & `10/22/26/22 ms` dwells | Unchanged `1.0.18` safe-transition control |
| **`ExpFast400`** *(Fallback Candidate)* | `ScheduleQpc`, `InterpolationMode=2` (`4.0 px / 10 ms`), `48/38/22 ms` transitions | Uniform `400 px/s` dense fallback |

### Suggested Live Dota 2 Validation Protocol

Test in a Demo Hero / Lobby match using identical minimap calibration across the regression inputs (`IIII`, `HHHH`, `KKKK`, `TTTT`, `LLLL`, `CCCC`, `OOOO`, `AAAA`, `BBBB`, `BUY BKB`, `I HAVE A BIG DICK`, `DO U GET IT?`, `UNDERSTAND`, `STOP FEEDING MID`):
1. Confirm **`1.0.19 Control (Fidelity1019)`** reproduces your baseline stem truncation on `IIII`, `HHHH`, `KKKK`, `I HAVE A BIG DICK`.
2. Test the three isolated `1.0.20` hypotheses independently (**`Fidelity1020Land`**, **`Fidelity1020Dwell`**, **`Fidelity1020Retrace`**) and then **`Experimental 1.0.20: Endpoint Fidelity Combined (Fidelity1020)`**: verify complete `I`/`H`/`K`/`T` stems, zero `'C'`/`'D'`/`'G'`/`'O'`/`'B'` regression, complete `'A'`/`'B'`, and crisp readable phrases before fade.
3. Report which mechanism(s) resolve truncation best in Dota 2 before promoting a profile to default.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe` & `build\Release\MapDrawer.exe`) | **403,968 bytes (~394.5 KB)** *(identical SHA-256)* |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32`, `gdiplus`, `USER32`, `GDI32`, `WINMM`, `KERNEL32`) |
| Idle memory & CPU (3s window on `MapDrawer.exe`) | **0.14 MB Working Set / 1.30 MB Private / 0% CPU** |
| Overlay activation & render latency | **1.05 ms** (hint) / **2.75 ms** (input + preview) |
| Offline unit, diagnostic & regression tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

14-phrase schedule & velocity comparison vs **`Fidelity1019`** on the calibrated `217x218 px` (1080p) minimap (`Fidelity1020` reports `% vs Fidelity1019`, `M+D+T`, and straight cruise `px/s`):

| Input | `Ref1014` *(Default)* | **`Fidelity1019`** *(Baseline)* | `LandOnly` *(`+%`)* | `Dwell42` *(`+%`)* | `Retrace4` *(`+%`)* | **`Fidelity1020`** *(`+% vs 1019`, `M+D+T`, `Str px/s`)* |
|---|---:|---:|---:|---:|---:|---:|
| `IIII` | `1.74s` | `0.95s` (`86`) | `1.06s` (`+11.8%`) | `1.02s` (`+7.2%`) | `1.01s` (`+6.3%`) | **`1.09s`** (`+14.7%`, `0.52+0.13+0.44`, `862`) |
| `HHHH` | `4.78s` | `2.70s` (`230`) | `3.04s` (`+12.6%`) | `2.90s` (`+7.6%`) | `2.88s` (`+6.7%`) | **`3.12s`** (`+15.7%`, `1.44+0.38+1.30`, `857`) |
| `KKKK` | `4.06s` | `2.25s` (`210`) | `2.47s` (`+10.0%`) | `2.37s` (`+5.5%`) | `2.35s` (`+4.8%`) | **`2.54s`** (`+13.2%`, `1.30+0.37+0.87`, `851`) |
| `TTTT` | `3.06s` | `1.75s` (`146`) | `1.98s` (`+13.0%`) | `1.89s` (`+7.8%`) | `1.87s` (`+6.8%`) | **`2.04s`** (`+16.2%`, `0.91+0.26+0.87`, `854`) |
| `LLLL` | `2.38s` | `1.31s` (`126`) | `1.43s` (`+9.1%`) | `1.38s` (`+5.2%`) | `1.37s` (`+4.6%`) | **`1.43s`** (`+8.8%`, `0.75+0.24+0.44`, `851`) |
| `CCCC` | `3.02s` | `1.69s` (`166`) | `1.80s` (`+6.6%`) | `1.75s` (`+4.0%`) | `1.75s` (`+3.6%`) | **`1.80s`** (`+6.9%`, `1.03+0.34+0.44`, `843`) |
| `OOOO` | `4.34s` | `2.40s` (`246`) | `2.54s` (`+5.7%`) | `2.49s` (`+3.7%`) | `2.48s` (`+3.3%`) | **`2.59s`** (`+7.7%`, `1.62+0.53+0.44`, `849`) |
| `AAAA` | `3.78s` | `2.33s` (`214`) | `2.48s` (`+6.7%`) | `2.43s` (`+4.3%`) | `2.41s` (`+3.6%`) | **`2.59s`** (`+11.5%`, `1.34+0.38+0.87`, `851`) |
| `BBBB` | `5.62s` | `3.08s` (`310`) | `3.15s` (`+2.1%`) | `3.16s` (`+2.6%`) | `3.09s` (`+0.4%`) | **`3.23s`** (`+4.8%`, `1.88+0.91+0.44`, `849`) |
| `BUY BKB` | `6.66s` | `3.73s` (`356`) | `3.96s` (`+6.2%`) | `3.92s` (`+5.0%`) | `3.86s` (`+3.4%`) | **`4.05s`** (`+8.6%`, `2.23+0.95+0.87`, `852`) |
| `I HAVE A BIG DICK` | `9.96s` | `5.94s` (`524`) | `6.39s` (`+7.7%`) | `6.29s` (`+5.9%`) | `6.22s` (`+4.7%`) | **`6.53s`** (`+10.0%`, `3.23+1.24+2.06`, `858`) |
| `DO U GET IT?` | `7.29s` | `4.23s` (`379`) | `4.56s` (`+7.8%`) | `4.48s` (`+5.8%`) | `4.41s` (`+4.1%`) | **`4.66s`** (`+10.1%`, `2.33+0.92+1.41`, `849`) |
| `UNDERSTAND` | `8.97s` | `5.21s` (`486`) | `5.59s` (`+7.4%`) | `5.47s` (`+5.1%`) | `5.43s` (`+4.2%`) | **`5.72s`** (`+9.8%`, `3.09+1.11+1.52`, `850`) |
| `STOP FEEDING MID` | `10.36s` | `6.25s` (`543`) | `6.68s` (`+6.8%`) | `6.59s` (`+5.4%`) | `6.48s` (`+3.6%`) | **`6.85s`** (`+9.5%`, `3.43+1.47+1.95`, `856`) |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`), `mapdrawer_tests.exe` unit/INI/endpoint-pattern (`12–68 px` V/H/Diag/L/repeated) & 14-phrase schedule diagnostics, `dumpbin /dependents` static CRT check, SHA-256 verification of both root `MapDrawer.exe` and `build\Release\MapDrawer.exe` (`403,968` bytes, `1.0.20.0`), and 3-second idle RAM/CPU measurement were directly verified in this session. Because automated shell sessions run on a non-interactive desktop without an attached Dota 2 or Parsec/DeskIn session, `testSimulatedCanvasExecution` was skipped cleanly, and **live in-game Dota 2 endpoint registration, visual quality on `I`/`H`/`K`/`T`, fade behavior, and Parsec/DeskIn interaction remain unverified here** until tested interactively by the user. `Reference1014` therefore remains the safe default.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
