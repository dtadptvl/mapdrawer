# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware & Sampling-Aware Engine (`1.0.22`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical proportions and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `FEEDER` intact).
  - **Standard & Experimental Profiles**:
    - **Balanced (`Fidelity1020`, default for new configs)**: Unchanged user-validated `1.0.20` Combined engine (`~849–862 px/s` cruise, short-segment precision, `14 px` endpoint landing zone, `36 ms` dwell, conditional `3.5 px` stroke-aligned retrace on 2-vertex stems).
    - **High Quality (`Reference1014`)**: Conservative `3.0 px / 10 ms` baseline for maximum reliability.
    - **Fast (`Fidelity1020Retrace`)**: Faster stroke-aligned `4.0 px` endpoint retrace option (`~850 px/s`).
    - **Experimental `1.0.22`: Sampling-Aware Robust (`SamplingRobust`, `InterpolationMode=8`)**: Phase-independent protection informed by [Sampling Lab v0.3.1](docs/sampling-research.md): adds pre-arrival split dwell (`VertexPreSplitMs=13`) right before final `~2 px` landing onto corners/endpoints, near-vertex budgeted holds (`CornerBudgetMs=45`, `BevelBudgetMs=29`, `EndBudgetMs=50`), and compact single-step `2.0 px` endpoint retrace across all segments `>= 6.5 px` (`~850 px/s` straight speed, `48 ms` transition guard) without fixed `50 ms` waits everywhere.
    - **Experimental `1.0.22`: Sampling-Aware Stroke-Relative (`SamplingStrokeRel`, `InterpolationMode=9`)**: QPC/virtual stroke-relative timing origin anchored at `MOUSEEVENTF_LEFTDOWN` (`StrokePeriodMs=49.5`, `StrokePhaseMarginMs=6.5`), pacing corner approach/dwells and holding endpoints across predicted sample boundaries before compact `2.0 px` backtrack, with safe min/max floor bounds if a non-stroke-relative sampler applies.
    - **Experimental `1.0.21` (`Fidelity1021`, `InterpolationMode=7`)**: Retained for A/B comparison alongside **`Balanced`**.
    - **Advanced / Diagnostics Submenu**: Preserves all historical and isolated A/B controls (`Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830*`, `Quality1014`, `Legacy109Exact`, `ExpFast400`) without silently overwriting existing user `config.ini` profiles.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for full version history (`1.0.9`–`1.0.22`).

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
- `src/config.*`: INI config persistence (`Version=22`, friendly aliases `Balanced`/`HighQuality`/`Fast`), initializing fresh installs (`Version=0` / missing `[Timing]`) to validated **`Balanced` (`Fidelity1020`)** while preserving existing `Version=13..21` user configs untouched, rescuing broken `1.0.16` defaults, and persisting resolution-relative `[Calibration]` plus `1.0.22` `SamplingRobust`/`SamplingStrokeRel` parameters.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting `Balanced` (`Mode 6`), `Experimental 1.0.21` (`Mode 7`), **`Experimental 1.0.22 SamplingRobust`** (`Mode 8`: pre-arrival split + budgeted vertex/endpoint protection + compact `2.0 px` retrace), **`Experimental 1.0.22 SamplingStrokeRel`** (`Mode 9`: QPC `LEFTDOWN`-relative tick alignment), historical modes `0–5`, and restored `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with focused **Timing Profile** switcher (**Balanced**, **High Quality**, **Fast**, **Experimental 1.0.22: Sampling-Aware Robust**, **Experimental 1.0.22: Sampling-Aware Stroke-Relative**, **Experimental 1.0.21**, and **Advanced / Diagnostics** submenu), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` – `1.0.22` & Sampling Lab `v0.3.1`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: Among the four endpoint profiles tested interactively (`Fidelity1020` Combined, `Landing Zone Only`, `Dwell Only`, `Retrace Only`), **Combined** produced complete vertical stems and best overall glyph quality, while **Dwell Only** truncated endpoints — confirming controlled near-endpoint movement (`landing + retrace`) matters more than stationary dwell alone.
3. **`1.0.21` localized defect root causes**: Fixed the `13.50 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), `'S'` stretched mid-bends (`CornerCosThreshold=0.48`), and compact `>= 14 px` `E`/`F` crossbars.
4. **`1.0.22` Sampling Lab `v0.3.1` insights (`40/40` usable zigzag trials)**:
   - Zigzag visible completeness rose steeply between `<= 45 ms` (`0.26–0.40`, `<= 5.71%` retained vertices) and `>= 50–60 ms` (`0.59–0.68`, `80.62%` peak amplitude at `55–60 ms`), while minimap ink survived past `6500 ms` and faded by `8000 ms`.
   - Descriptive fits ranked **`stroke-relative-period`** (`49.500 ms`, trial holdout `4.413 px`) and **`elapsed-time-gate`** (`46.000 ms`, `4.610 px`) ahead of `displacement-gate` (`18.0 px`, `4.797 px`) and `trailing-event-coalescing` (`50.0 ms`, `5.120 px`); however, paired holdouts across `33.33 / 38–40 / 49–50 ms` do not yet prove a single fixed clock constant.
   - `SamplingRobust` (`Mode 8`) uses pre-arrival split dwell (`VertexPreSplitMs=13`) + budgeted vertex/endpoint holds + `2.0 px` continuous/stem retrace (`EndRetraceMinSegPx=6.5`) to survive periodic (`33.3–49.5 ms`), elapsed-gate (`46 ms`), and coalescing (`50 ms`) paths simultaneously without losing `~850 px/s` straight speed. `SamplingStrokeRel` (`Mode 9`) tests QPC `LEFTDOWN`-origin alignment around `49.5 ms` while keeping safe fallback floors.

### Timing Profiles & Tray Organization (`config.ini`)

| Tray Menu Group | Profile Key | Engine & Parameters | Scientific Role |
|---|---|---|---|
| **Standard** *(Default for fresh installs)* | **`Fidelity1020`** (`Balanced`) | `Mode 6`, `GlyphSet=1`, `~850 px/s` cruise, `14 px` landing (`2.2 px / 11 ms` core), `36 ms` dwell, cond. `3.5 px` stem retrace (`20+10+12 ms`) | User-verified `1.0.20` Combined baseline |
| **Standard** | **`Reference1014`** (`HighQuality`) | `Mode 2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Conservative `1.0.14` reference fallback |
| **Standard** | **`Fidelity1020Retrace`** (`Fast`) | `Mode 6`, `GlyphSet=1`, `8 px` landing, `4.0 px` retrace (`18+10+12 ms`) on segments `>= 18 px` | Fastest validated `~850 px/s` endpoint protection |
| **Experimental `1.0.22`** | **`SamplingRobust`** (`SamplingAwareRobust`) | `Mode 8`, `GlyphSet=1`, `~850 px/s`, `MinPrecisionSegPx=21`, `PreSplit=13ms`, `Corner=45ms`, `Bevel=29ms`, `End=50ms`, `2.0 px` retrace (`>= 6.5 px`, all strokes) | Phase-independent protection across `33.3–50 ms` models |
| **Experimental `1.0.22`** | **`SamplingStrokeRel`** (`SamplingAwareStrokeRel`) | `Mode 9`, `GlyphSet=1`, `~850 px/s`, QPC `LEFTDOWN` period `49.5 ms`, margin `6.5 ms`, `PreSplit=10ms`, `2.0 px` retrace (`>= 6.5 px`) | Experimental stroke-relative timing testbed |
| **Experimental `1.0.21`** | **`Fidelity1021`** | `Mode 7`, `GlyphSet=1`, `~850 px/s` cruise, `MinPrecisionSegPx=20.0`, `CornerCosThreshold=0.48`, trimmed endpoint dwells | Candidate localized polish + trimmed endpoint dwells |
| **Advanced / Diagnostics** | `Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `Quality1014`, `Legacy109Exact`, `ExpFast400` | Preserved verbatim from `1.0.9`–`1.0.20` | Regression testing, A/B controls, INI compatibility |

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Deliverable executable (`MapDrawer.exe`, matching `build\Release\MapDrawer.exe`) | **414,720 bytes (~405.0 KB)**, PE `1.0.22.0`, SHA-256 `BEB918F6067CCB8951DFD538F266B422CD595A655A2D9240C0A3516104D2A581` |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32.dll`, `gdiplus.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `KERNEL32.dll`) |
| Standalone idle footprint (3s sample) | **`0%` CPU**, **1.32 MB** private memory (**0.14 MB** working set) |
| Overlay activation & render latency | **1.07 ms** (hint) / **2.91 ms** (input + preview) |
| Full CTest + offline sampling verification | **6/6 CTest passed** (`unit_tests` + all 5 Sampling Lab tests; `mapdrawer_tests.exe`: `ALL UNIT TESTS PASSED`) |

Offline 18-phrase duration & multi-hypothesis sampling comparison (`217x218 px`, 1080p):

| Input | `Balanced` (`Fidelity1020`) | `Exp1021` | `SamplingRobust` (`1.0.22`, `+% vs Bal`) | `SamplingStrokeRel` (`1.0.22`, `+%`, Str `px/s`) |
|---|---:|---:|---:|---|
| `IIII` | `1.09s` | `1.05s` | `1.11s` (`+1.7%`) | `1.07s` (`-1.7%`, `847`) |
| `HHHH` | `3.12s` | `3.00s` | `3.17s` (`+1.5%`) | `3.14s` (`+0.7%`, `847`) |
| `KKKK` | `2.54s` | `2.49s` | `2.62s` (`+3.2%`) | `2.68s` (`+5.3%`, `851`) |
| `TTTT` | `2.04s` | `1.96s` | `2.07s` (`+1.5%`) | `2.08s` (`+2.1%`, `846`) |
| `LLLL` | `1.43s` | `1.41s` | `1.50s` (`+5.2%`) | `1.56s` (`+9.1%`, `843`) |
| `AAAA` | `2.59s` | `2.53s` | `2.64s` (`+1.6%`) | `2.56s` (`-1.5%`, `851`) |
| `BBBB` | `3.23s` | `3.48s` | `3.93s` (`+21.7%`) | `4.01s` (`+24.1%`, `853`) |
| `DDDD` | `2.50s` | `2.52s` | `2.82s` (`+12.9%`) | `3.00s` (`+19.9%`, `869`) |
| `OOOO` | `2.59s` | `2.59s` | `2.78s` (`+7.3%`) | `2.80s` (`+8.3%`, `855`) |
| `RRRR` | `3.26s` | `3.27s` | `3.48s` (`+6.8%`) | `3.48s` (`+6.7%`, `854`) |
| `SSSS` | `2.31s` | `2.31s` | `2.49s` (`+8.1%`) | `2.75s` (`+19.2%`, `859`) |
| `GGGG` | `2.36s` | `2.41s` | `2.63s` (`+11.6%`) | `2.80s` (`+18.7%`, `859`) |
| `FEEDER` | `3.65s` | `3.66s` | `3.96s` (`+8.7%`) | `4.18s` (`+14.5%`, `846`) |
| `BUY BKB` | `4.05s` | `4.23s` | `4.56s` (`+12.7%`) | `4.69s` (`+15.7%`, `851`) |
| `UNDERSTAND` | `5.72s` | `5.75s` | `6.27s` (`+9.6%`) | `6.49s` (`+13.6%`, `852`) |
| `STOP FEEDING MID` | `6.85s` | `6.97s` | `7.53s` (`+9.9%`) | `7.69s` (`+12.3%`, `859`) |
| `DO U GET IT?` | `4.66s` | `4.68s` | `5.08s` (`+9.2%`) | `5.32s` (`+14.2%`, `854`) |
| `I HAVE A BIG DICK` | `6.53s` | `6.50s` | `7.07s` (`+8.2%`) | `7.30s` (`+11.7%`, `856`) |

Offline multi-hypothesis summary across all 18 inputs (Corner% within `2.5 px` / End% within `2.5 px` / WorstTip / Shape RMSE):

| Candidate Hypothesis | `Balanced` (`Fidelity1020`) | `SamplingRobust` (`1.0.22`) | `SamplingStrokeRel` (`1.0.22`) |
|---|---|---|---|
| `Global 33.3 ms` (10 phases) | `85.2%` / `100.0%` / `2.3 px` / `0.32 px` | **`95.3%` / `100.0%` / `2.5 px` / `0.30 px`** | `93.9%` / `100.0%` / `2.4 px` / `0.30 px` |
| `Global 38.0 ms` (10 phases) | `78.9%` / `100.0%` / `2.4 px` / `0.38 px` | **`92.4%` / `100.0%` / `2.5 px` / `0.34 px`** | `91.4%` / `100.0%` / `2.4 px` / `0.35 px` |
| `Global 40.0 ms` (10 phases) | `77.7%` / `100.0%` / `2.4 px` / `0.41 px` | **`91.5%` / `100.0%` / `2.5 px` / `0.36 px`** | `90.6%` / `100.0%` / `2.4 px` / `0.37 px` |
| `StrokeRel 49.5 ms` | `66.9%` / `96.8%` / `3.3 px` / `0.42 px` | `87.4%` / `100.0%` / `2.5 px` / `0.34 px` | **`98.7%` / `100.0%` / `2.5 px` / `0.24 px`** |
| `Elapsed 46.0 ms` | `48.9%` / `71.6%` / `14.9 px` / `0.69 px` | **`77.3%` / `100.0%` / `2.4 px` / `0.33 px`** | `69.7%` / `100.0%` / `2.5 px` / `0.40 px` |
| `Coalesce 50.0 ms` | `59.9%` / `77.4%` / `5.0 px` / `0.54 px` | **`82.3%` / `100.0%` / `2.5 px` / `0.40 px`** | `75.1%` / `85.8%` / `4.0 px` / `0.42 px` |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`, static `/MT`), `6/6` CTest suites (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`), PE/SHA-256 verification of `build\Release\MapDrawer.exe` and `MapDrawer.exe`, `dumpbin /dependents`, and a 3-second standalone idle process footprint check (`0%` CPU, `1.32 MB` private memory) were directly observed in this session. Because this headless automation environment has no foreground `dota2.exe` window or active remote desktop session, **live in-game Dota 2 rendering of `SamplingRobust` and `SamplingStrokeRel`**, **live fade-margin validation at `~7.0–7.5s`**, and **interactive Parsec/DeskIn runtime checks remain unverified until user in-game testing** — hence **`Balanced` (`Fidelity1020`)** remains the default profile unchanged.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
