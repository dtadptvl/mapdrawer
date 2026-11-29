# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware & Sampling-Aware Engine (`1.0.24`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical proportions and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `FEEDER` intact).
  - **Standard & `1.0.24` Controlled A/B Profiles**:
    - **Balanced (`Fidelity1020`, default for new configs)**: Unchanged user-validated `1.0.20` Combined engine (`~849–862 px/s` cruise, short-segment precision, `14 px` endpoint landing zone, `36 ms` dwell, conditional `3.5 px` stroke-aligned retrace on 2-vertex stems).
    - **High Quality (`Reference1014`)**: Conservative `3.0 px / 10 ms` baseline for maximum reliability.
    - **Fast (`Fidelity1020Retrace`)**: Faster stroke-aligned `4.0 px` endpoint retrace option (`~850 px/s`).
    - **A/B Profile A — `SamplingRobust` (`~850 px/s`, `Mode 8`)**: Live-validated `1.0.22` Robust control (`52/22/15/24/12/36/14 ms` transitions, `14 px` landing, `2.0 px` retrace `>= 6.5 px`).
    - **A/B Profile B — `SamplingRobust1100` (`6.6 px / 6 ms`, `Mode 8`)**: Derived from `SamplingRobust` changing **only** cruise step (`1,100 px/s` nominal), keeping identical corner/endpoint protection, retrace, and transitions.
    - **A/B Profile C — `SamplingRobust1300` (`7.8 px / 6 ms`, `Mode 8`)**: Derived from `SamplingRobust` changing **only** cruise step (`1,300 px/s` nominal), keeping identical corner/endpoint protection, retrace, and transitions.
    - **A/B Profile D — `SamplingFastSafeTrans` (`9.5 px / 6 ms`, `Mode 10`)**: Preserves exact `1.0.23` Mode 10 drawing/seam/landing behavior (`~1,567 px/s`) while restoring **all 7 `1.0.22 SamplingRobust` transition timings** (`52/22/15/24/12/36/14 ms`) to isolate whether short `17 ms` `Move -> LEFTDOWN` settling caused the `1.0.23` live connectors.
    - **Experimental `1.0.22` Stroke-Relative (`SamplingStrokeRel`, `Mode 9`)** & **Experimental `1.0.21` (`Fidelity1021`, `Mode 7`)**: Retained alongside **`Balanced`**.
    - **Advanced / Diagnostics Submenu**: Preserves historical controls and **`SamplingFast` (`1.0.23`, clearly marked as having a known live rendering regression)** without silently overwriting existing user `config.ini` profiles.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for full version history (`1.0.9`–`1.0.24`).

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
- `src/config.*`: INI config persistence (`Version=24`, friendly aliases `Balanced`/`HighQuality`/`Fast`/`Robust1100`/`Robust1300`/`FastTransFix`), initializing fresh installs (`Version=0` / missing `[Timing]`) to validated **`Balanced` (`Fidelity1020`)** while preserving existing `Version=13..23` user configs untouched, rescuing broken `1.0.16` defaults, and persisting resolution-relative `[Calibration]` plus `1.0.22` (`SamplingRobust`/`SamplingStrokeRel`), `1.0.23` (`SamplingFast`), and `1.0.24` (`SamplingRobust1100`/`SamplingRobust1300`/`SamplingFastSafeTrans`) parameters.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting `Balanced` (`Mode 6`), `Experimental 1.0.21` (`Mode 7`), **`Mode 8` Sampling-Aware Robust family** (`SamplingRobust` `5.1 px`, `SamplingRobust1100` `6.6 px`, `SamplingRobust1300` `7.8 px`), **`SamplingStrokeRel`** (`Mode 9`), **`Mode 10`** (`SamplingFastSafeTrans` & `1.0.23 SamplingFast`), historical modes `0–5`, and restored `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with focused **Timing Profile** switcher (**Balanced**, **High Quality**, **Fast**, **1.0.24 A/B A/B/C/D** (`SamplingRobust`, `SamplingRobust1100`, `SamplingRobust1300`, `SamplingFastSafeTrans`), **Stroke-Relative**, **1.0.21**, and **Advanced / Diagnostics** including `1.0.23 Control` clearly marked with its known live regression), `SetWinEventHook` listeners, `RegisterHotKey` + `WH_KEYBOARD_LL` hotkey fallback, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` – `1.0.24` & Sampling Lab `v0.3.1`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: Among the four endpoint profiles tested interactively (`Fidelity1020` Combined, `Landing Zone Only`, `Dwell Only`, `Retrace Only`), **Combined** produced complete vertical stems and best overall glyph quality, while **Dwell Only** truncated endpoints — confirming controlled near-endpoint movement (`landing + retrace`) matters more than stationary dwell alone.
3. **`1.0.21` localized defect root causes**: Fixed the `13.50 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), `'S'` stretched mid-bends (`CornerCosThreshold=0.48`), and compact `>= 14 px` `E`/`F` crossbars.
4. **`1.0.22` Sampling Lab `v0.3.1` insights (`40/40` usable zigzag trials)**:
   - Zigzag visible completeness rose steeply between `<= 45 ms` (`0.26–0.40`, `<= 5.71%` retained vertices) and `>= 50–60 ms` (`0.59–0.68`, `80.62%` peak amplitude at `55–60 ms`), while minimap ink survived past `6500 ms` and faded by `8000 ms`.
   - Descriptive fits ranked **`stroke-relative-period`** (`49.500 ms`) and **`elapsed-time-gate`** (`46.000 ms`) lowest among tested proxies, ahead of `displacement-gate` (`18.0 px`) and `trailing-event-coalescing` (`50.0 ms`).
   - Live Dota 2 testing confirmed both `1.0.22 SamplingRobust` and `SamplingStrokeRel` produced good glyph quality, though slower than desired (`7.07s` / `7.30s` on `I HAVE A BIG DICK`).
5. **`1.0.23` Live Regression Root-Cause Diagnosis (`1.0.24` Controlled A/B Strategy)**:
   - Live Dota 2 testing of `1.0.23 SamplingFast` produced severe unintended diagonal connectors across strokes/lines, distorted `H`/`A`/`B`/`G`/`K` glyphs, and missing corners despite passing offline tests.
   - Code review identified: (a) shortening move-to-`LEFTDOWN` settling from `37 ms` (`22 + 15`) to `17 ms` (`9 + 8`) + shorter `InitialSettleMs` (`52 -> 36`) / `FinalSettleMs` (`14 -> 8`), simultaneous with `850 -> 1583 px/s` cruise, shrunk `14 -> 7 px` landing zones, and seam skipping; and (b) `extractStrokeTraces()` masking transition bugs by segmenting strokes strictly at `LEFTDOWN`/`LEFTUP` without simulating inter-stroke movement or delayed Ctrl/cursor commits.
   - `1.0.24` isolates **Profile A (`SamplingRobust`)**, **B (`SamplingRobust1100`, cruise `6.6 px` only)**, **C (`SamplingRobust1300`, cruise `7.8 px` only)**, and **D (`SamplingFastSafeTrans`, `Mode 10` + `1.0.22` transitions)** in one executable so live Dota 2 testing can separate transition timing effects from cruise speed effects.

### Timing Profiles & Tray Organization (`config.ini`)

| Tray Menu Group | Profile Key | Engine & Parameters | Role |
|---|---|---|---|
| **Standard** *(Default for fresh installs)* | **`Fidelity1020`** (`Balanced`) | `Mode 6`, `GlyphSet=1`, `~850 px/s` cruise, `14 px` landing, `36 ms` dwell, cond. `3.5 px` stem retrace | User-verified `1.0.20` Combined baseline |
| **Standard** | **`Reference1014`** (`HighQuality`) | `Mode 2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, conservative dwells | Conservative `1.0.14` reference fallback |
| **Standard** | **`Fidelity1020Retrace`** (`Fast`) | `Mode 6`, `GlyphSet=1`, `8 px` landing, `4.0 px` retrace (`>= 18 px`) | Validated `~850 px/s` endpoint retrace option |
| **`1.0.24` A/B Profile A** | **`SamplingRobust`** (`SamplingAwareRobust`) | `Mode 8`, `5.1 px / 6 ms` (`850 px/s`), `52/22/15/24/12/36/14 ms` transitions, `14 px` landing (`7 px` core), `2.0 px` retrace | Live-validated `1.0.22` Robust control |
| **`1.0.24` A/B Profile B** | **`SamplingRobust1100`** (`Robust1100`) | Identical to `SamplingRobust` except **`CruiseStepPx=6.6`** (`1,100 px/s` nominal) | Tests whether `1,100 px/s` cruise stays clean |
| **`1.0.24` A/B Profile C** | **`SamplingRobust1300`** (`Robust1300`) | Identical to `SamplingRobust` except **`CruiseStepPx=7.8`** (`1,300 px/s` nominal) | Tests whether `1,300 px/s` cruise stays clean |
| **`1.0.24` A/B Profile D** | **`SamplingFastSafeTrans`** (`FastTransFix`) | Exact `1.0.23 Mode 10` (`9.5 px / 6 ms`, `7/2.8 px` landing, seam opt) + **restored `52/22/15/24/12/36/14 ms` transitions** | Tests whether `17 ms` transition settling caused `1.0.23` connectors |
| **Experimental `1.0.22` / `1.0.21`** | **`SamplingStrokeRel`**, **`Fidelity1021`** | `Mode 9` (`49.5 ms` `LEFTDOWN` period), `Mode 7` (`MinPrecisionSegPx=20`) | Retained controls |
| **Advanced / Diagnostics** | **`SamplingFast`** *(Known `1.0.23` regression)* + historical controls | `Mode 10` with `36/9/8/23/12/36/8 ms` transitions; plus `1.0.9`–`1.0.20` A/B controls | Preserved for reproduction & regression comparison |

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Deliverable executable (`MapDrawer.exe`, matching `build\Release\MapDrawer.exe`) | **419,328 bytes (~409.5 KB)**, PE `1.0.24.0`, SHA-256 `D9D2804726A802E328F42484A86E1B985ECD6F3C028C434F1C3F3CEF820C1CDF` |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32.dll`, `gdiplus.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `KERNEL32.dll`) |
| Standalone idle footprint (3s sample) | **0.0156s CPU**, **1.31 MB** private memory (**0.14 MB** working set) |
| Overlay activation & render latency | **1.46 ms** (hint) / **2.81 ms** (input + preview) |
| Full CTest + unit test suite | **6/6 CTest passed** (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`; `mapdrawer_tests.exe`: `ALL UNIT TESTS PASSED`) |

Offline 10-phrase `1.0.24` A/B benchmark (`217x218 px`, 1080p):

| Input | `A: Rob850` | `B: Rob1100` | `C: Rob1300` | `D: FastFix` | `1.0.23 Reg` *(Known Live Issue)* |
|---|---:|---:|---:|---:|---:|
| `IIII` | `1.11s` | `1.05s` | `1.03s` | `0.92s` | `0.83s` |
| `HHHH` | `3.17s` | `3.08s` | `2.98s` | `2.67s` | `2.41s` |
| `KKKK` | `2.62s` | `2.49s` | `2.43s` | `2.12s` | `1.95s` |
| `LLLL` | `1.50s` | `1.42s` | `1.38s` | `1.22s` | `1.13s` |
| `AAAA` | `2.64s` | `2.45s` | `2.39s` | `2.11s` | `1.93s` |
| `BBBB` | `3.93s` | `3.74s` | `3.72s` | `3.28s` | `3.19s` |
| `BUY BKB` | `4.56s` | `4.38s` | `4.37s` | `3.88s` | `3.70s` |
| `UNDERSTAND` | `6.27s` | `5.96s` | `5.86s` | `5.02s` | `4.72s` |
| `STOP FEEDING MID` | `7.53s` | `7.18s` | `7.20s` | `6.31s` | `5.92s` |
| `I HAVE A BIG DICK` | `7.07s` | `6.80s` | `6.68s` | `5.88s` | `5.47s` |

Summary & Synthetic Full-Stream Connector Robustness across all 10 benchmark inputs:

| Profile | `DICK` | Eff. Cruise | Transition | `Global33.3` (`Cr%`/`ExpEnd%`) | `StrRel49.5` (`Cr%`/`ExpEnd%`) | Synthetic Delayed Commit (`Conn / Len / MaxDev / MisSt / MisEnd`) | Synthetic Poll `33.3ms` (`Conn / MaxDev`) |
|---|---:|---:|---:|---|---|---|---:|
| **`A: Rob850`** | `7.07s` | `856 px/s` | `2.08s` | `95.3%` / `100.0%` | `86.8%` / `100.0%` | `0` / `0.0 px` / `0.7 px` / `0` / `0` | `0` / `1.7 px` |
| **`B: Rob1100`** | `6.80s` | `1,102 px/s` | `2.08s` | `95.0%` / `100.0%` | `85.7%` / `100.0%` | `0` / `0.0 px` / `0.7 px` / `0` / `0` | `0` / `1.7 px` |
| **`C: Rob1300`** | `6.68s` | `1,292 px/s` | `2.08s` | `95.3%` / `100.0%` | `85.2%` / `100.0%` | `0` / `0.0 px` / `0.7 px` / `0` / `0` | `0` / `1.7 px` |
| **`D: FastFix`** | `5.88s` | `1,567 px/s` | `2.08s` | `99.7%` / `100.0%` | `91.0%` / `100.0%` | `0` / `0.0 px` / `0.7 px` / `0` / `0` | `0` / `1.5 px` |
| **`1.0.23 Reg`** *(Known Issue)* | `5.47s` | `1,567 px/s` | `1.67s` | `99.7%` / `100.0%` | `86.2%` / `100.0%` | `72` / `4,002.7 px` / `17.9 px` / `0` / `0` | `32` / `15.0 px` |

> **Verification scope note**: Offline Release compilation (`/W4 /WX`, static `/MT`), `6/6` CTest suites (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`), PE/SHA-256 verification of `build\Release\MapDrawer.exe` and `MapDrawer.exe`, `dumpbin /dependents`, and a 3-second standalone idle process footprint check (`0.0156s` CPU, `1.31 MB` private memory) were directly observed in this session. The full-stream scenarios (`MoveLag=24 ms / CtrlDownLag=12 ms / LmbUpLag=8 ms` and `33.3 ms` polled async) are **synthetic robustness tests, not verified internal Dota 2 client behavior**. **Live Dota 2 rendering of Profiles B, C, and D remains unverified until in-game A/B testing** — **`Balanced` (`Fidelity1020`)** remains the default profile.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
