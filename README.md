# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware Stroke Planner & High-Speed Fidelity Engine (`1.0.19`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus selectable **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'` (eliminating the `180°` crossbar retrace), full `0.16` `'P'`/`'R'` spine seam + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical scale and word wrapping.
  - Time-budget & readability-aware layout: preserves `1.0.14` readable proportions (`{68, 60, 54} px` ceilings on 1080p, avoiding both `48 px` cramping and `84 px` ink bloat) and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `UNBELIEVABLE` -> `UNBELI / EVABLE`, `FEEDER` intact).
  - **`InterpolationMode=5` High-Speed Precision Envelope (`Fidelity1019`)**: Keeps `~835–864 px/s` straight-segment cruise (`5.1 px / 6 ms`) while eliminating `1.0.18`'s forced `0.65`-scaling cruise bug on short bevels, chamfers, spurs, and dots (`segLen <= entryShoulder + exitShoulder + max(cruiseStepPx, 6.0)` stays 100% in precision deceleration `<= 422 px/s`, bevels `333 px/s` with `15 ms` dwell, corners `250 px/s` with `24–25 ms` dwell, `49/37/22 ms` stroke isolation, `HoldCtrlThroughout=0`).
  - **Safe `1.0.14` Default Retained (`Reference1014`)** until live in-game Dota 2 testing validates `1.0.19`; tray menu & `config.ini` expose **`Reference1014`** (Default), **`Legacy109Exact`**, **`Quality1014`**, **`Fidelity1019`**, **`Fidelity1019Env`**, **`ExpVel830`**, **`ExpVel830Step8`**, **`ExpVel830Safe`**, and **`ExpFast400`**.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for version history (`1.0.9`–`1.0.19`) and root-cause findings.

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
- `src/config.*`: INI config persistence (`Version=19`, including `GlyphSet=0|1`), keeping `Reference1014` as safe default without silently overwriting existing `Version=18` or `Custom` user configs, rescuing broken `1.0.16` defaults cleanly, preserving `[Calibration]`, and resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting dense QPC (`InterpolationMode=2`), historical `1.0.14` adaptive (`3`), `1.0.18` velocity envelope (`4`), `1.0.19` short-segment precision velocity envelope (`5`, keeping `~830 px/s` straight runs with full short-segment deceleration and precision QPC tail), and restored `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Reference1014`, `Legacy109Exact`, `Quality1014`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `ExpFast400`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Engineering Findings (`1.0.9` / `1.0.14` / `1.0.18` / `1.0.19`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: Direct measurement of `1.0.9` (`b83824d`) proves its `GetTickCount()` waits quantized onto `15.625 ms` boundaries (`5 px / 15.63 ms = ~320 px/s`, `77.95 ms` transitions, `~15.6 ms` corners), completing `I HAVE A BIG DICK` in `6.48s` rather than its nominal `3.19s`.
2. **`1.0.18` `ExpVel830` straight speed worked, short segments clipped**: `ExpVel830` eliminated `1.0.17`'s layout cramping (`{68, 60, 54} px`) and QPC timer overshoot (`< 1.35 ms` `YieldProcessor` tail), delivering ~830 px/s straight runs, **but** its `totalBoundary > segLen * 0.65` rule forced the middle `35%` of short segments (`6.5–17 px` `'B'` bevels, `'D'` chamfers, `'G'` spur, `'?'` hook/dot) to run at `850 px/s` with `8 ms` bevel pauses — causing bevel clipping and dropped endpoints — while 1-stroke `'A'` still suffered crossbar loss on its `180°` retrace.
3. **`1.0.19` high-speed fidelity fix (`Fidelity1019`)**: Keeping `1.0.18` profiles intact as controls, **`InterpolationMode=5`** disables cruise forcing on short segments (`segLen <= entryShoulder + exitShoulder + max(cruiseStepPx, 6.0)`), tightens bevel stepping (`3.0 px / 9 ms`), allocates surgical dwells (`15 ms` bevel, `24 ms` corner, `28 ms` reversal, `25 ms` endpoint) + `49/37/22 ms` stroke isolation, and pairs with **`Targeted1019`** glyphs (2-stroke `'A'`, `0.16` `'P'`/`'R'` seams, `0.16` `'?'` dot) — staying within `+5.8% to +13.5%` of `ExpVel830` on real messages while still `39%–44%` faster than `Reference1014`.

### Timing Profiles & Live Testing Matrix (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu without rebuilding:

| Profile | Engine & Parameters | Scientific Role |
|---|---|---|
| **`Reference1014`** *(Default)* | `ScheduleQpc`, `InterpolationMode=2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically verified `1.0.14` safe baseline retained as default |
| **`Legacy109Exact`** *(Historical Control)* | `Legacy109Gtc` (`GetTickCount()`), exact `1.0.9` step/dwell logic, `5.0 px / 6 ms` nominal (`~320 px/s` actual) | Reproduces exact historical `1.0.9` execution behavior |
| **`Quality1014`** *(Historical Control)* | `ScheduleQpc`, `InterpolationMode=3` (`CruiseStepPx=7.5`, `45/14/16/18/.../6/22/12 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0` | Exact historical `1.0.14` `AdaptiveFast` preset |
| **`Fidelity1019`** *(Experimental 1.0.19)* | `ScheduleQpc`, `InterpolationMode=5`, `GlyphSet=1` (`Targeted1019`: 2-stroke `'A'`, strengthened `'P'`/`'R'`/`'?'`), `5.1 px / 6 ms` straight cruise (`850 nom -> ~835–864 px/s`), short-segment precision (`<= 422 px/s`, bevel `3.0 px / 9 ms`), `49/37/22 ms` transitions, `15/24/28/25 ms` dwells | Primary `1.0.19` high-speed fidelity candidate (envelope + targeted glyph fixes) |
| **`Fidelity1019Env`** *(1.0.19 A/B Control)* | Same `InterpolationMode=5` short-segment precision envelope & `15/24/28/25 ms` dwells on unchanged `GlyphSet=0` (`1.0.14` 1-stroke `'A'`) | Isolates envelope & dwell improvements from glyph path changes |
| **`ExpVel830`** *(1.0.18 Control)* | `ScheduleQpc`, `InterpolationMode=4`, `5.1 px / 6 ms` cruise (`0.65` short-segment scale), `46/34/20 ms` transitions, `8/18/24/20 ms` dwells | Unchanged `1.0.18` baseline for live A/B comparison |
| **`ExpVel830Step8`** *(1.0.18 Control)* | Same envelope as `ExpVel830` with `6.7 px / 8 ms` cruise (`838 px/s` nominal, `125 Hz`) | Unchanged `1.0.18` 8 ms cadence control |
| **`ExpVel830Safe`** *(1.0.18 Control)* | Same `5.1 px / 6 ms` envelope with `52/42/26 ms` transitions & `10/22/26/22 ms` dwells | Unchanged `1.0.18` safe-transition control |
| **`ExpFast400`** *(Fallback Candidate)* | `ScheduleQpc`, `InterpolationMode=2` (`4.0 px / 10 ms`), `48/38/22 ms` transitions, `12/18/20/18 ms` dwells | Uniform `400 px/s` dense fallback |

### Suggested Live Dota 2 Validation Protocol

Test in a Demo Hero / Lobby match using the same calibrated minimap and all regression inputs (`AAAA`, `IIII`, `LLLL`, `OOOO`, `BBBB`, `GG`, `FEEDER`, `BUY BKB`, `UNDERSTAND`, `STOP FEEDING MID`, `DO U GET IT?`, `I HAVE A BIG DICK`):
1. Confirm **`1.0.14 Reference`** *(Default)* or **`ExpVel830`** reproduces your baseline behavior.
2. Select **`Experimental 1.0.19: 830px/s Fidelity (Fidelity1019)`** from the tray menu: check `'A'` crossbar reliability (`AAAA`, `HAVE`, `UNDERSTAND`), `'B'` bevel consistency (`BUY BKB`, `BBBB`), `'D'`/`'G'`/`'C'`/`'K'`/`'R'`/`'S'`/`'?'` endpoints and corners (`DO U GET IT?`, `I HAVE A BIG DICK`), `'O'` seam closure, and straight-segment speed feel.
3. Optionally compare **`Fidelity1019Env`** to isolate envelope + dwell fixes from the `Targeted1019` glyph updates, or fall back cleanly to **`Reference1014`** / **`ExpFast400`**.
4. Report live results before promoting **`Fidelity1019`** to default in a future release.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`build\Release\MapDrawer.exe`) | **398,336 bytes (0.38 MB)** |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32`, `gdiplus`, `USER32`, `GDI32`, `WINMM`, `KERNEL32`) |
| Overlay activation & render latency | **3.10 ms** (hint) / **3.03 ms** (input + preview) |
| Offline unit, migration & diagnostic tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Schedule & velocity comparison on the calibrated `217x218 px` (1080p) minimap (`Fidelity1019` reports `% vs ExpVel830`, `M+D+T`, `events`, expected straight-segment speed vs average drawing speed; `Legacy109Exact` reports `Effective 15.625ms-tick / Nominal`):

| Input (`Scale px`) | `Ref1014` *(Default)* | `Leg109GTC` (`Eff / Nom`) | `ExpVel830` *(1.0.18 Control)* | `Fidelity1019Env` *(`+%`)* | **`Fidelity1019`** *(`+% vs 830`, `M+D+T`, `ev`, `Str/Avg`)* |
|---|---:|---:|---:|---:|---:|
| `AAAA` (`54.0x68.0`) | `3.78s` (`282`) | `2.94 / 1.39s` | `2.11s` (`226`) | `2.28s` (`+8.2%`) | **`2.33s`** (`+10.2%`, `1.14+0.31+0.87`, `214`, `835/457`) |
| `IIII` (`68.0x68.0`) | `1.74s` (`114`) | `1.25 / 0.65s` | `0.90s` (`86`) | `0.95s` (`+5.8%`) | **`0.95s`** (`+5.8%`, `0.41+0.10+0.44`, `86`, `846/531`) |
| `LLLL` (`61.0x68.0`) | `2.38s` (`166`) | `1.75 / 0.87s` | `1.24s` (`126`) | `1.31s` (`+6.1%`) | **`1.31s`** (`+6.1%`, `0.68+0.20+0.44`, `126`, `840/483`) |
| `OOOO` (`58.0x68.0`) | `4.34s` (`326`) | `3.25 / 1.55s` | `2.25s` (`246`) | `2.40s` (`+6.6%`) | **`2.40s`** (`+6.6%`, `1.48+0.48+0.44`, `246`, `848/455`) |
| `BBBB` (`56.5x68.0`) | `5.62s` (`386`) | `3.75 / 1.71s` | `2.58s` (`302`) | `3.08s` (`+19.6%`) | **`3.08s`** (`+19.6%`, `1.78+0.87+0.44`, `310`, `812/386`) |
| `GG` (`68.0x68.0`) | `2.14s` (`160`) | `1.66 / 0.80s` | `1.12s` (`124`) | `1.20s` (`+6.6%`) | **`1.20s`** (`+6.6%`, `0.73+0.24+0.22`, `124`, `864/441`) |
| `FEEDER` (`38.0x55.1`) | `5.54s` (`340`) | `3.58 / 1.89s` | `3.00s` (`274`) | `3.26s` (`+8.6%`) | **`3.27s`** (`+9.0%`, `1.43+0.65+1.19`, `276`, `851/383`) |
| `BUY BKB` (`60.0x60.0`) | `6.66s` (`447`) | `4.56 / 2.16s` | `3.29s` (`353`) | `3.73s` (`+13.5%`) | **`3.73s`** (`+13.5%`, `1.99+0.87+0.87`, `356`, `821/407`) |
| `UNDERSTAND` (`44.5x60.0`) | `8.97s` (`614`) | `6.33 / 3.07s` | `4.76s` (`486`) | `5.18s` (`+8.9%`) | **`5.21s`** (`+9.5%`, `2.71+0.98+1.52`, `486`, `846/429`) |
| `STOP FEEDING MID` (`34.5x50.0`) | `10.36s` (`657`) | `7.03 / 3.58s` | `5.71s` (`541`) | `6.25s` (`+9.3%`) | **`6.25s`** (`+9.5%`, `3.02+1.29+1.95`, `543`, `839/375`) |
| `DO U GET IT?` (`54.0x54.0`) | `7.29s` (`469`) | `4.94 / 2.48s` | `3.87s` (`376`) | `4.23s` (`+9.4%`) | **`4.23s`** (`+9.4%`, `2.02+0.80+1.41`, `379`, `844/411`) |
| `I HAVE A BIG DICK` (`44.5x54.0`) | `9.96s` (`648`) | `6.86 / 3.41s` | `5.39s` (`528`) | `5.90s` (`+9.6%`) | **`5.94s`** (`+10.3%`, `2.81+1.07+2.06`, `524`, `847/408`) |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`), `mapdrawer_tests.exe` unit/INI/geometry/envelope diagnostics, `dumpbin /dependents` static CRT check, preview PNG inspection, and executable size (`398,336` bytes) were directly verified in this session. Because automated shell sessions run on a non-interactive desktop without an attached Dota 2 or Parsec/DeskIn session (and an already-running `MapDrawer.exe` instance held the single-instance mutex and file lock on the root `MapDrawer.exe`), `testSimulatedCanvasExecution` was skipped cleanly, and **live in-game Dota 2 rendering fidelity, speed perception, fade behavior, and Parsec/DeskIn interaction remain unverified here** until tested interactively by the user. `Reference1014` therefore remains the safe default.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
