# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware Stroke Planner & Consolidated Fidelity Engine (`1.0.21`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical proportions and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `FEEDER` intact).
  - **Consolidated Standard & Experimental Profiles**:
    - **Balanced (`Fidelity1020`, default for new configs)**: User-validated `1.0.20` Combined engine (`~849–862 px/s` cruise, short-segment precision, `14 px` endpoint landing zone, `36 ms` dwell, conditional `3.5 px` stroke-aligned retrace on 2-vertex stems).
    - **High Quality (`Reference1014`)**: Conservative `3.0 px / 10 ms` baseline for maximum reliability.
    - **Fast (`Fidelity1020Retrace`)**: Faster stroke-aligned `4.0 px` endpoint retrace option (`~850 px/s`).
    - **Experimental `1.0.21` (`Fidelity1021`, `InterpolationMode=7`)**: Keeps `~850 px/s` straight speed while eliminating the `13.5 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), fixing `'S'` stretched-corner classification (`CornerCosThreshold=0.48`), protecting compact `>= 14 px` `'E'`/`'F'` crossbars, and trimming redundant stationary endpoint dwells (`30 ms` / `14+8 ms`).
    - **Advanced / Diagnostics Submenu**: Preserves all historical and isolated A/B controls (`Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830*`, `Quality1014`, `Legacy109Exact`, `ExpFast400`) without silently overwriting existing user `config.ini` profiles.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for full version history (`1.0.9`–`1.0.21`).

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
- `src/config.*`: INI config persistence (`Version=21`, friendly aliases `Balanced`/`HighQuality`/`Fast`), initializing fresh installs (`Version=0` / missing `[Timing]`) to validated **`Balanced` (`Fidelity1020`)** while preserving existing `Version=13..20` user configs untouched, rescuing broken `1.0.16` defaults, and persisting resolution-relative `[Calibration]`.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting `Balanced` (`Mode 6`), `Experimental 1.0.21` (`Mode 7`: `CornerCosThreshold=0.48`, `MinPrecisionSegPx=20.0`, `ShortApproachStep*`, trimmed stationary endpoint dwells), historical modes `0–5`, and restored `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with simplified **Timing Profile** switcher (**Balanced**, **High Quality**, **Fast**, **Experimental 1.0.21**, and **Advanced / Diagnostics** submenu), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` / `1.0.21`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: Among the four endpoint profiles tested interactively by the user (`Fidelity1020` Combined, `Landing Zone Only`, `Dwell Only`, `Retrace Only`), **Combined** produced complete vertical stems and best overall glyph quality, while **Dwell Only** still truncated endpoints — confirming controlled near-endpoint movement (`landing + retrace`) matters more than stationary dwell alone.
3. **`1.0.21` localized defect root causes**:
   - `'B'` bowls in `BBBB` (`56.5x68`) and `BUY BKB` (`60x60`) straddled a `13.50 px` `isShortPrecisionSegment` cliff: upper bevels (`12.2–13.3 px`) ran in precision while `13.58–14.96 px` bevels dropped into `850 px/s` cruise (`MinPrecisionSegPx=20.0` eliminates this inconsistency completely).
   - `'S'`'s `~66°` mid-bends scored `cosA = 0.378–0.402 >= 0.35` on vertically stretched `1080p` phrasing (`UNDERSTAND`, `STOP FEEDING MID`), missing sharp-corner handling (`CornerCosThreshold=0.48` fixes `'S'` without affecting `cosA >= 0.55` octagon bevels).
   - Compact `E`/`F` crossbars (`17.25 px` in `STOP FEEDING MID`) fell under `EndRetraceMinSegPx=18.0`, addressed by `14.0 px` while trimming redundant stationary dwell where `14 px` landing + retrace movement already operate (`36 -> 30 ms` continuous, `20+12 -> 14+8 ms` retrace).

### Timing Profiles & Tray Organization (`config.ini`)

| Tray Menu Group | Profile Key | Engine & Parameters | Scientific Role |
|---|---|---|---|
| **Standard** *(Default for fresh installs)* | **`Fidelity1020`** (`Balanced`) | `Mode 6`, `GlyphSet=1`, `~850 px/s` cruise, `14 px` landing (`2.2 px / 11 ms` core), `36 ms` dwell, cond. `3.5 px` stem retrace (`20+10+12 ms`) | User-verified `1.0.20` Combined baseline |
| **Standard** | **`Reference1014`** (`HighQuality`) | `Mode 2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Conservative `1.0.14` reference fallback |
| **Standard** | **`Fidelity1020Retrace`** (`Fast`) | `Mode 6`, `GlyphSet=1`, `8 px` landing, `4.0 px` retrace (`18+10+12 ms`) on segments `>= 18 px` | Fastest validated `~850 px/s` endpoint protection |
| **Experimental** | **`Fidelity1021`** | `Mode 7`, `GlyphSet=1`, `~850 px/s` cruise, `MinPrecisionSegPx=20.0`, `CornerCosThreshold=0.48`, `bevel 3.0px/9ms (17ms)`, `corner 26ms`, `endDwell 30ms`, cond. `3.5 px` retrace (`14+8 ms`, `>= 14 px`) | Candidate localized polish + trimmed endpoint dwells |
| **Advanced / Diagnostics** | `Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `Quality1014`, `Legacy109Exact`, `ExpFast400` | Preserved verbatim from `1.0.9`–`1.0.20` | Regression testing, A/B controls, INI compatibility |

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Deliverable executable (`build\Release\MapDrawer.exe`, attached to `v1.0.21`) | **406,016 bytes (~396.5 KB)**, PE `1.0.21.0`, SHA-256 `778E3475B48A4E45128A526047D111D4A45BF934E43BB0BD622B2AB6213B329B` |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32`, `gdiplus`, `USER32`, `GDI32`, `WINMM`, `KERNEL32`) |
| Overlay activation & render latency | **1.05 ms** (hint) / **2.26 ms** (input + preview) |
| Offline 18-phrase consolidation & diagnostic tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

18-phrase schedule & velocity comparison on the calibrated `217x218 px` (1080p) minimap (**Balanced `Fidelity1020`** vs **Experimental `Fidelity1021`**):

| Input | `HighQuality` (`Ref1014`) | `Fast` (`Retrace4`) | **`Balanced` (`Fidelity1020`, Str `px/s`)** | **`Exp1021` (`+% vs Bal`, `M+D+T`, `ev`, Str `px/s`)** |
|---|---:|---:|---:|---|
| `IIII` | `1.74s` | `1.01s` | `1.09s` (`862`) | **`1.05s`** (`-3.7%`, `0.52+0.09+0.44`, `98`, `862`) |
| `HHHH` | `4.78s` | `2.88s` | `3.12s` (`857`) | **`3.00s`** (`-3.8%`, `1.44+0.26+1.30`, `266`, `857`) |
| `KKKK` | `4.06s` | `2.35s` | `2.54s` (`851`) | **`2.49s`** (`-2.2%`, `1.30+0.31+0.87`, `226`, `851`) |
| `TTTT` | `3.06s` | `1.87s` | `2.04s` (`854`) | **`1.96s`** (`-3.9%`, `0.91+0.18+0.87`, `170`, `854`) |
| `LLLL` | `2.38s` | `1.37s` | `1.43s` (`851`) | **`1.41s`** (`-1.1%`, `0.75+0.22+0.44`, `130`, `851`) |
| `AAAA` | `3.78s` | `2.41s` | `2.59s` (`851`) | **`2.53s`** (`-2.5%`, `1.34+0.32+0.87`, `226`, `851`) |
| `BBBB` | `5.62s` | `3.09s` | `3.23s` (`849`) | **`3.48s`** (`+7.8%`, `2.07+0.98+0.44`, `326`, `850`) |
| `DDDD` | `4.38s` | `2.39s` | `2.50s` (`859`) | **`2.52s`** (`+1.0%`, `1.48+0.60+0.44`, `246`, `859`) |
| `OOOO` | `4.34s` | `2.48s` | `2.59s` (`849`) | **`2.59s`** (`+0.3%`, `1.62+0.54+0.44`, `254`, `849`) |
| `RRRR` | `5.18s` | `3.09s` | `3.26s` (`862`) | **`3.27s`** (`+0.4%`, `1.78+0.62+0.87`, `298`, `862`) |
| `SSSS` | `3.70s` | `2.25s` | `2.31s` (`835`) | **`2.31s`** (`+0.3%`, `1.34+0.54+0.44`, `214`, `835`) |
| `GGGG` | `3.98s` | `2.36s` | `2.36s` (`852`) | **`2.41s`** (`+2.4%`, `1.44+0.54+0.44`, `230`, `851`) |
| `FEEDER` | `5.54s` | `3.51s` | `3.65s` (`852`) | **`3.66s`** (`+0.4%`, `1.77+0.70+1.19`, `300`, `850`) |
| `BUY BKB` | `6.66s` | `3.86s` | `4.05s` (`852`) | **`4.23s`** (`+4.4%`, `2.39+0.97+0.87`, `385`, `849`) |
| `UNDERSTAND` | `8.97s` | `5.43s` | `5.72s` (`850`) | **`5.75s`** (`+0.7%`, `3.17+1.07+1.52`, `516`, `850`) |
| `STOP FEEDING MID` | `10.36s` | `6.48s` | `6.85s` (`856`) | **`6.97s`** (`+1.7%`, `3.61+1.41+1.95`, `586`, `854`) |
| `DO U GET IT?` | `7.29s` | `4.41s` | `4.66s` (`849`) | **`4.68s`** (`+0.6%`, `2.41+0.86+1.41`, `407`, `850`) |
| `I HAVE A BIG DICK` | `9.96s` | `6.22s` | `6.53s` (`858`) | **`6.50s`** (`-0.6%`, `3.29+1.14+2.06`, `563`, `857`) |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`), `mapdrawer_tests.exe` 18-phrase consolidation/endpoint/INI/overlay diagnostics (`ALL UNIT TESTS PASSED`), `dumpbin /dependents` static CRT check, and `build\Release\MapDrawer.exe` PE/SHA-256 verification (`406,016` bytes, `1.0.21.0`) were directly observed in this session. Note that a live `MapDrawer.exe` (`PID 33720`, `1.0.20`) held both the single-instance mutex and a Windows file lock preventing `build.bat` from overwriting the root `MapDrawer.exe` (`6D81F541...`) or launching a standalone `1.0.21` idle-CPU process check, so **live idle CPU/RAM of `1.0.21`**, **live Dota 2 validation of `Experimental 1.0.21` (`B`/`D`/`R`/`S`/`G`/trimmed endpoint dwells)**, and **interactive Parsec/DeskIn runtime checks remain unverified here** — hence **`Balanced`** retains the user-verified `Fidelity1020` profile unchanged and `1.0.21` optimizations are exposed experimentally.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
