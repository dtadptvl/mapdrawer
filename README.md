# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware & Sampling-Aware Engine (`1.0.25`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical proportions and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `FEEDER` intact).
  - **Primary Profiles (`1.0.25`)**:
    - **Balanced (`SamplingFastSafeTrans`, default for new configs)**: Live-validated `1.0.24 Profile D` (`Mode 10`, `9.5 px / 6 ms` cruise = `1,583 px/s` nominal, `MinPrecisionSegPx=18`, `EndLandingZonePx=7 / 2.8 px`, `PreSplit=10ms` @ `1.6 px` anchor, `CornerBudget=51`, `BevelBudget=38`, `EndBudget=56`, selective seam opt, `2.0 px` retrace `>= 4.5 px`) paired with full validated `1.0.22` transitions (`52/22/15/24/12/36/14 ms` — `48 ms` stroke isolation + `37 ms` `Move -> LEFTDOWN` settling).
    - **High Quality (`Reference1014`)**: Conservative `3.0 px / 10 ms` baseline (`1.0.14` glyphs) for maximum reliability.
    - **Experimental `1.0.25`: Fast 1800 (`SamplingFast1800`)**: Derived strictly from `Balanced` changing only `CruiseStepPx = 10.8` (`1,800 px/s` nominal); identical transitions and vertex/endpoint/seam protection.
    - **Experimental `1.0.25`: Fast 2000 (`SamplingFast2000`)**: Derived strictly from `Balanced` changing only `CruiseStepPx = 12.0` (`2,000 px/s` nominal); identical transitions and vertex/endpoint/seam protection.
    - **Advanced / Diagnostics Submenu**: Preserves the previous `1.0.20` **`Balanced` legacy fallback** (`Fidelity1020`), `Fidelity1020Retrace`, `1.0.24` A/B controls (`SamplingRobust`, `SamplingRobust1100`, `SamplingRobust1300`), `SamplingStrokeRel`, **`SamplingFast` (`1.0.23`, clearly marked as having a known live rendering regression)**, `Fidelity1021`, and `1.0.9–1.0.20` historical profiles cleanly for backward compatibility.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for full version history (`1.0.9`–`1.0.25`).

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
- `src/config.*`: INI config persistence (`Version=25`, aliases `Balanced`/`SamplingFastSafeTrans`, `Fast1800`, `Fast2000`, `Balanced1020`, `HighQuality`), initializing fresh installs (`Version=0` / missing `[Timing]`) to validated **`Balanced` (`SamplingFastSafeTrans`)**, while preserving existing `Version=13..24` user selections (including `Fidelity1020` and legacy `Version<=24` `Profile=Balanced`) untouched and rescuing broken `1.0.16` defaults.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting `Balanced` (`SamplingFastSafeTrans`), **`Experimental 1.0.25 Fast 1800 / Fast 2000`** (`Mode 10` at `9.5 / 10.8 / 12.0 px` per `6 ms`), legacy `1.0.20 Balanced` (`Mode 6`), `Mode 7–9` controls, `1.0.23 SamplingFast`, historical modes `0–5`, and `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with focused primary **Timing Profile** menu (**Balanced**, **High Quality**, **Experimental 1.0.25: Fast 1800**, **Experimental 1.0.25: Fast 2000**) plus **Advanced / Diagnostics** (`1.0.20` fallbacks, `1.0.24 A/B`, `Stroke-Relative`, `1.0.21`, `1.0.23 Control` marked as known regression, and `1.0.9–1.0.20` controls), `SetWinEventHook` listeners, `RegisterHotKey` + `WH_KEYBOARD_LL` hotkey fallback, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` – `1.0.25` & Sampling Lab `v0.3.1`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: **Combined** landing+retrace produced complete stems and best glyph quality, while **Dwell Only** truncated endpoints.
3. **`1.0.21` localized defect root causes**: Fixed the `13.50 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), `'S'` stretched mid-bends (`CornerCosThreshold=0.48`), and compact `>= 14 px` `E`/`F` crossbars.
4. **`1.0.22` Sampling Lab `v0.3.1` insights (`40/40` usable zigzag trials)**:
   - Zigzag completeness rose steeply between `<= 45 ms` and `>= 50–60 ms` while minimap ink survived past `6500 ms` and faded by `8000 ms`.
5. **`1.0.23` -> `1.0.24` Live A/B Diagnosis & `1.0.25` Consolidation**:
   - Live Dota 2 testing confirmed all four `1.0.24` profiles (`A`, `B: 1100`, `C: 1300`, `D: Fast + Robust Transitions`) rendered cleanly, proving restored transitions (`52/22/15/24/12/36/14 ms` — `48 ms` stroke isolation + `37 ms` `Move -> LEFTDOWN`) eliminated the `1.0.23` diagonal connectors without altering Mode 10 geometry. **Profile D (`SamplingFastSafeTrans`)** is now the default **`Balanced`** profile.
   - **Mode 10 `shortCeilingPx` Audit (`768p / 1080p / 1440p`)**: Increasing cruise step alters `totalBoundary + max(cruisePx, 3.0)` inside `emitVelocityEnvelopeSegment()`: raising `9.5 -> 12.0 px` flips 1 segment in `FEEDER` at `1080p` (`2.2 + 4.5 + 12.0 = 18.7 > 18.0`, short count `5 -> 6`), while leaving all 13 other phrases unchanged across all three resolutions.
   - **Diminishing-Returns Limit at `1,800–2,000 px/s`**: On `I HAVE A BIG DICK` (`5.88s`), transitions (`2.08s`, `35.4%`) and dwells + deceleration (`~3.07s`, `52.1%`) dominate; straight cruise is only `~0.73s` (`12.5%`). Hence `Fast 1800` (`5.81s`, `-70 ms`) and `Fast 2000` (`5.75s`, `-130 ms`) offer modest speedups rather than reaching `~5.0s` without sacrificing transition safety or corner quality.

### Timing Profiles & Tray Organization (`config.ini`)

| Tray Menu Group | Profile Key | Engine & Parameters | Role |
|---|---|---|---|
| **Primary** *(Default for fresh installs)* | **`Balanced`** (`SamplingFastSafeTrans`) | `Mode 10`, `9.5 px / 6 ms` (`1,583 px/s` nom.), `MinPrecisionSegPx=18`, `EndLanding=7 / 2.8 px`, seam opt, `52/22/15/24/12/36/14 ms` trans | User-validated `1.0.24 Profile D` baseline |
| **Primary** | **`HighQuality`** (`Reference1014`) | `Mode 2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, conservative dwells | Conservative `1.0.14` reference fallback |
| **Primary** | **`SamplingFast1800`** (`Fast1800`) | Identical to `1.0.25 Balanced` except **`CruiseStepPx=10.8`** (`1,800 px/s` nominal) | Experimental cruise speed increase |
| **Primary** | **`SamplingFast2000`** (`Fast2000`) | Identical to `1.0.25 Balanced` except **`CruiseStepPx=12.0`** (`2,000 px/s` nominal) | Experimental cruise speed increase |
| **Advanced / Diagnostics** | `Fidelity1020`, `Fidelity1020Retrace`, `SamplingRobust`, `SamplingRobust1100`, `SamplingRobust1300`, `SamplingStrokeRel`, `SamplingFast` *(Known `1.0.23` regression)*, `Fidelity1021`, `Fidelity1020Land/Dwell`, `Fidelity1019*`, `ExpVel830*`, `Quality1014`, `Legacy109Exact`, `ExpFast400` | Preserved verbatim with original keys (`Balanced1020` alias for legacy `1.0.20`) | Backward compatibility & historical A/B controls |

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Deliverable executable (`MapDrawer.exe`, matching `build\Release\MapDrawer.exe`) | **419,840 bytes (~410.0 KB)**, PE `1.0.25.0`, SHA-256 `4780AB8DCBF39DCC34BA7641027A65D223E9F74132D9995B825EC2020D97BC1A` |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32.dll`, `gdiplus.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `KERNEL32.dll`) |
| Standalone idle footprint (3s sample) | **0.0312s CPU**, **1.32 MB** private memory (**0.14 MB** working set) |
| Overlay activation & render latency | **1.74 ms** (hint) / **3.11 ms** (input + preview) |
| Full CTest + unit test suite | **6/6 CTest passed** (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`; `mapdrawer_tests.exe`: `ALL UNIT TESTS PASSED`) |

Offline 14-phrase `1.0.25` comparison (`217x218 px`, 1080p):

| Input | `Balanced` (`9.5 px`: dur, Str, `M+D+T`, sh) | `Fast 1800` (`10.8 px`: dur, Str, sh) | `Fast 2000` (`12.0 px`: dur, Str, sh) |
|---|---|---|---|
| `IIII` | `0.92s` (`1583`, `0.28+0.20+0.44`, `0`) | `0.90s` (`1781`, `0`) | `0.89s` (`1966`, `0`) |
| `HHHH` | `2.67s` (`1590`, `0.76+0.59+1.32`, `0`) | `2.63s` (`1791`, `0`) | `2.60s` (`1965`, `0`) |
| `KKKK` | `2.12s` (`1586`, `0.69+0.55+0.88`, `0`) | `2.08s` (`1786`, `0`) | `2.05s` (`1982`, `0`) |
| `LLLL` | `1.22s` (`1589`, `0.42+0.36+0.44`, `0`) | `1.20s` (`1780`, `0`) | `1.18s` (`1935`, `0`) |
| `AAAA` | `2.11s` (`1567`, `0.66+0.57+0.88`, `0`) | `2.06s` (`1786`, `0`) | `2.03s` (`1976`, `0`) |
| `BBBB` | `3.28s` (`1586`, `1.43+1.40+0.44`, `32`) | `3.26s` (`1731`, `32`) | `3.24s` (`1851`, `32`) |
| `OOOO` | `2.14s` (`1570`, `0.86+0.84+0.44`, `0`) | `2.10s` (`1727`, `0`) | `2.04s` (`1979`, `0`) |
| `RRRR` | `2.78s` (`1564`, `1.01+0.89+0.88`, `4`) | `2.72s` (`1796`, `4`) | `2.69s` (`1954`, `4`) |
| `SSSS` | `1.98s` (`1573`, `0.73+0.80+0.44`, `0`) | `1.98s` (`1718`, `0`) | `1.94s` (`1934`, `0`) |
| `BUY BKB` | `3.88s` (`1550`, `1.54+1.45+0.88`, `24`) | `3.80s` (`1800`, `24`) | `3.78s` (`1916`, `24`) |
| `FEEDER` | `3.34s` (`1567`, `1.00+1.13+1.21`, `5`) | `3.30s` (`1780`, `5`) | `3.29s` (`1982`, `6`) |
| `UNDERSTAND` | `5.02s` (`1564`, `1.74+1.74+1.53`, `5`) | `4.92s` (`1796`, `5`) | `4.87s` (`1952`, `5`) |
| `STOP FEEDING MID` | `6.31s` (`1582`, `2.08+2.27+1.97`, `13`) | `6.23s` (`1766`, `13`) | `6.17s` (`1959`, `13`) |
| `I HAVE A BIG DICK` | `5.88s` (`1567`, `1.88+1.92+2.08`, `11`) | `5.81s` (`1767`, `11`) | `5.75s` (`1939`, `11`) |

Offline fidelity & synthetic full-stream connector summary across all 14 phrases:

| Profile | `DICK` | Eff. Cruise | `M + D + T` | `G33.3` (`Cr%`/`ExpEnd%`) | `StrRel49.5` (`Cr%`/`ExpEnd%`) | SynDelay (`Conn / MaxDev / Len`) | SynPoll `33.3ms` (`Conn / MaxDev`) |
|---|---|---|---|---|---|---|---|
| **`Balanced (9.5)`** | `5.88s` | `1,567 px/s` | `1.88 + 1.92 + 2.08s` | `99.8%` / `100.0%` | `92.9%` / `100.0%` | `0` / `0.7 px` / `0 px` | `0` / `1.5 px` |
| **`Fast 1800 (10.8)`** | `5.81s` | `1,767 px/s` | `1.81 + 1.92 + 2.08s` | `99.8%` / `100.0%` | `87.4%` / `100.0%` | `0` / `0.7 px` / `0 px` | `0` / `1.5 px` |
| **`Fast 2000 (12.0)`** | `5.75s` | `1,939 px/s` | `1.75 + 1.92 + 2.08s` | `99.8%` / `100.0%` | `83.9%` / `100.0%` | `0` / `0.7 px` / `0 px` | `0` / `1.5 px` |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`, static `/MT`), `6/6` CTest suites (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`), PE/SHA-256 verification of `build\Release\MapDrawer.exe` and `MapDrawer.exe`, `dumpbin /dependents`, exact scheduled event-stream identity between `1.0.25 Balanced` and `1.0.24 Profile D`, and a 3-second standalone idle process footprint check (`0.0312s` CPU, `1.32 MB` private memory) were directly observed in this session. `SynDelay` and `SynPoll` are synthetic robustness checks over full `MOVE`/`CTRL`/`LMB` streams (not verified internal Dota 2 client behavior). **`Balanced` (`SamplingFastSafeTrans`) was previously validated live in `1.0.24`; live Dota 2 rendering of `Fast 1800` and `Fast 2000` awaits in-game testing.**

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
