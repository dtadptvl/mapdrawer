# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Geometry-Aware, Velocity-Aware & Sampling-Aware Engine (`1.0.26`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical proportions and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `FEEDER` intact).
  - **Primary Profiles (`1.0.26`)**:
    - **Balanced (`SamplingFast1800`, default for new configs)**: User-validated `1.0.25 Fast 1800` (`Mode 10`, `10.8 px / 6 ms` cruise = `1,800 px/s` nominal, `MinPrecisionSegPx=18`, `EndLandingZonePx=7 / 2.8 px`, `PreSplit=10 ms` @ `1.6 px`, `CornerBudget=51`, `BevelBudget=38`, `EndBudget=56`, selective seam opt, `2.0 px` retrace `>= 4.5 px`) paired with full validated `1.0.22` transitions (`52/22/15/24/12/36/14 ms`).
    - **High Quality (`Reference1014`)**: Conservative `3.0 px / 10 ms` baseline (`1.0.14` glyphs) for maximum reliability.
    - **Experimental `1.0.26`: Geometry-Aware (`SamplingGeometry`)**: `Mode 11` engine that replaces off-vertex `preSplit` stalls with exact-coordinate vertex holds (`34–40+ ms` exact corners, `35–39 ms` exposed crossbars/tips), distinguishes `P`/`R`/`O`/`D` loop closures (`32–35 ms` exact) from `B`'s redundant interior crossbar stub (`14 ms`), decouples pure geometric leg tiers (`<= 19 px` @ `800 px/s`, compact `S`/`P`/`G` multi-bend chains @ `1,300 px/s`, open straight runs @ `2,000 px/s`) from `CruiseStepPx`, and retains validated `52/22/15/24/12/36/14 ms` transitions — matching or beating `Fast 2000` speed while improving `S`, `E`, `G`, `P`, `B`, `D`, `R`, `O` offline corner and closure fidelity.
    - **Advanced / Diagnostics Submenu**: Preserves `1.0.25 Balanced` legacy fallback (`SamplingFastSafeTrans`), `1.0.25 Fast 2000` (`SamplingFast2000`), `1.0.20 Balanced` (`Fidelity1020`), `Fidelity1020Retrace`, `1.0.24` A/B controls (`SamplingRobust`, `SamplingRobust1100`, `SamplingRobust1300`), `SamplingStrokeRel`, **`SamplingFast` (`1.0.23`, clearly marked as having a known live rendering regression)**, `Fidelity1021`, and `1.0.9–1.0.20` historical profiles cleanly for backward compatibility.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for full version history (`1.0.9`–`1.0.26`).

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
- `src/config.*`: INI config persistence (`Version=26`, aliases `Balanced`/`SamplingFast1800`/`Fast1800`, `SamplingGeometry`/`GeometryAware`/`Geom1026`, `Balanced1025`, `Fast2000`, `Balanced1020`, `HighQuality`), initializing fresh installs (`Version=0` / missing `[Timing]`) to validated **`Balanced` (`SamplingFast1800`)**, while preserving existing `Version=13..25` user selections (including `SamplingFastSafeTrans`, `Fidelity1020`, and version-specific `Profile=Balanced`) untouched and rescuing broken `1.0.16` defaults.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting `Balanced` (`SamplingFast1800`, `Mode 10`), **`Experimental 1.0.26: Geometry-Aware`** (`SamplingGeometry`, `Mode 11`), `1.0.25 Balanced` (`SamplingFastSafeTrans`), `Fast 2000`, `Mode 6–9` controls, `1.0.23 SamplingFast`, historical modes `0–5`, and `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with focused primary **Timing Profile** menu (**Balanced**, **High Quality**, **Experimental 1.0.26: Geometry-Aware**) plus **Advanced / Diagnostics** (`1.0.25` controls, `1.0.20` fallbacks, `1.0.24 A/B`, `Stroke-Relative`, `1.0.21`, `1.0.23 Control` marked as known regression, and `1.0.9–1.0.20` controls), `SetWinEventHook` listeners, `RegisterHotKey` + `WH_KEYBOARD_LL` hotkey fallback, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` – `1.0.26` & Sampling Lab `v0.3.1`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: **Combined** landing+retrace produced complete stems and best glyph quality, while **Dwell Only** truncated endpoints.
3. **`1.0.21` localized defect root causes**: Fixed the `13.50 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), `'S'` stretched mid-bends (`CornerCosThreshold=0.48`), and compact `>= 14 px` `E`/`F` crossbars.
4. **`1.0.22` Sampling Lab `v0.3.1` insights (`40/40` usable zigzag trials)**:
   - Zigzag completeness rose steeply between `<= 45 ms` and `>= 50–60 ms` while minimap ink survived past `6500 ms` and faded by `8000 ms`.
5. **`1.0.23` -> `1.0.25` Live A/B Diagnosis & Consolidation**:
   - Live Dota 2 testing confirmed restored `1.0.22` transitions (`52/22/15/24/12/36/14 ms`) eliminated the `1.0.23` diagonal connectors, and **`Fast 1800` (`SamplingFast1800`)** satisfied user live speed/quality expectations to become **`1.0.26 Balanced`**.
6. **`1.0.26` Geometry-Aware Diagnosis (`S`, `E`, `G`, `P` Defects under `Fast 1800`)**:
   - **Off-vertex `preSplit` theft**: Mode `10` stalled `18–20 ms` at `1.6 px` before vertices and credited it to corner/end budgets, leaving only `20–30 ms` on exact corner pixels (`15 ms` on seams, `26 ms` on exposed tips). Shifting wait time directly onto exact coordinates raises exact corner holds to `34–40+ ms` (`G38` worst-case dev on `E`: `1.4 -> 0.0 px`, `S`: `1.7 -> 0.5 px`, `G`: `1.6 -> 0.4 px`).
   - **Bowl closures vs. redundant interior seams**: `P`/`R` `8/7 px` closures (`j=0`) need direct closure protection (`15 -> 35 ms` exact) unlike `B`'s redundant `5.5 px` interior crossbar overrun (`j=1`, kept compact at `14 ms` after holding `B` junctions `>= 34 ms`).
   - **Decoupled geometric classification**: Replacing `totalBoundary + max(cruisePx, 3.0)` with pure geometric leg/turn tiers eliminates `CruiseStepPx` side effects while targeting precision (`<= 19 px` @ `800 px/s`, dense chains @ `1,300 px/s`) strictly where geometry demands it.

### Timing Profiles & Tray Organization (`config.ini`)

| Tray Menu Group | Profile Key | Engine & Parameters | Role |
|---|---|---|---|
| **Primary** *(Default for fresh installs)* | **`Balanced`** (`SamplingFast1800`) | `Mode 10`, `10.8 px / 6 ms` (`1,800 px/s` nom.), `MinPrecisionSegPx=18`, `EndLanding=7 / 2.8 px`, seam opt, `52/22/15/24/12/36/14 ms` trans | User-validated `1.0.25 Fast 1800` baseline |
| **Primary** | **`HighQuality`** (`Reference1014`) | `Mode 2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, conservative dwells | Conservative `1.0.14` reference fallback |
| **Primary** | **`SamplingGeometry`** (`GeometryAware`) | `Mode 11`, `12.0 px / 6 ms` (`2,000 px/s` open straight cruise), decoupled geometric tiers (`800 / 1,300 px/s`), `VertexPreSplitMs=0`, exact vertex & loop-closure holds, `52/22/15/24/12/36/14 ms` trans | Experimental `1.0.26` geometry-aware fidelity & speed |
| **Advanced / Diagnostics** | `SamplingFastSafeTrans` *(1.0.25 Bal)*, `SamplingFast2000`, `Fidelity1020`, `Fidelity1020Retrace`, `SamplingRobust*`, `SamplingStrokeRel`, `SamplingFast` *(Known `1.0.23` regression)*, `Fidelity1021`, `Fidelity1019*`, `ExpVel830*`, `Quality1014`, `Legacy109Exact`, `ExpFast400` | Preserved verbatim with original keys (`Balanced1025`, `Balanced1020` aliases) | Backward compatibility & historical A/B controls |

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Deliverable executable (`MapDrawer.exe`, matching `build\Release\MapDrawer.exe`) | **424,960 bytes (~415.0 KB)**, PE `1.0.26.0`, SHA-256 `106C7EE11129336C5EB1FB76AF36462D4B81E47D7A405C9C9578D8636B9D4375` |
| Static CRT verification (`dumpbin /dependents`) | Standard Windows DLLs only (`SHELL32.dll`, `gdiplus.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `KERNEL32.dll`) |
| Standalone idle footprint (3s sample) | **0.015625s CPU**, **1.32 MB** private memory (**0.15 MB** working set) |
| Overlay activation & render latency | **1.41 ms** (hint) / **1.98 ms** (input + preview) |
| Full CTest + unit test suite | **6/6 CTest passed** (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`; `mapdrawer_tests.exe`: `ALL UNIT TESTS PASSED`) |

Offline `1.0.26` duration benchmark (`217x218 px`, 1080p):

| Phrase | `Balanced` (`Fast 1800`) | `1.0.25 Fast 2000` | `Geometry-Aware` (`Mode 11`: dur, `M+D+T`, Eff. Cruise) |
|---|---|---|---|
| `I HAVE A BIG DICK` | `5.811s` (`1,767 px/s`) | `5.747s` | **`5.617s`** (`1.59 + 1.95 + 2.08s`, `2,006 px/s`) |
| `STOP FEEDING MID` | `6.227s` (`1,766 px/s`) | `6.167s` | **`6.157s`** (`1.84 + 2.35 + 1.97s`, `1,998 px/s`) |
| `UNDERSTAND` | `4.925s` (`1,796 px/s`) | `4.869s` | **`4.833s`** (`1.54 + 1.76 + 1.53s`, `2,012 px/s`) |
| `BUY BKB` | `3.803s` (`1,800 px/s`) | `3.782s` | **`3.776s`** (`1.28 + 1.61 + 0.88s`, `2,001 px/s`) |

Offline per-glyph exact/near vertex residence & `Global38.0` worst-case vertex deviation (`Balanced` -> `Geometry-Aware`):

| Input | `Balanced` (`Cor Ex/Nr`, `End Ex/Nr`, `G38 maxV`) | `Geometry-Aware` (`Cor Ex/Nr`, `End Ex/Nr`, `G38 Cr% / maxV`) |
|---|---|---|
| `SSSS` | `30 / 47 ms`, `26 / 56 ms`, `1.7 px` | **`40 / 46 ms`**, **`35 / 52 ms`**, **`100.0% / 0.5 px`** |
| `EEEE` | `30 / 47 ms`, `26 / 56 ms`, `1.4 px` | **`40 / 46 ms`**, **`35 / 52 ms`**, **`100.0% / 0.0 px`** |
| `GGGG` | `30 / 47 ms`, `26 / 56 ms`, `1.6 px` | **`40 / 46 ms`**, **`39 / 57 ms`**, **`100.0% / 0.4 px`** |
| `PPPP` | `30 / 47 ms`, `15 / 37 ms`, `1.7 px` | **`40 / 46 ms`**, **`35 / 43 ms`**, **`100.0% / 0.5 px`** |
| `BBBB` | `20 / 26 ms`, `15 / 23 ms`, `1.7 px` | **`34 / 40 ms`**, `14 / 14 ms` *(interior stub)*, **`100.0% / 1.1 px`** |
| `DDDD` | `25 / 26 ms`, `26 / 56 ms`, `2.0 px` | **`34 / 40 ms`**, **`32 / 40 ms`**, **`100.0% / 0.9 px`** |
| `RRRR` | `30 / 47 ms`, `15 / 37 ms`, `1.6 px` | **`40 / 46 ms`**, **`35 / 43 ms`**, **`100.0% / 0.4 px`** |
| `OOOO` | `30 / 47 ms`, `26 / 56 ms`, `1.7 px` | **`40 / 46 ms`**, **`32 / 40 ms`**, **`100.0% / 0.5 px`** |
| `STOP FEEDING MID` | `20 / 34 ms`, `15 / 37 ms`, `2.0 px` | **`34 / 40 ms`**, **`32 / 43 ms`**, **`100.0% / 1.3 px`** |

Offline corpus summary across all 15 test phrases (`G33`, `G38`, `S49`, synthetic `SynDelay` / `SynPoll`):
- `Global33.3` corners: `99.5%` (`RMSE 0.29 px`) -> **`100.0%`** (`RMSE 0.30 px`)
- `Global38.0` corners: `97.0%` (`1.0.25 Bal`: `97.1%`, `RMSE 0.33 px`) -> **`100.0%`** (`RMSE 0.35 px`)
- `StrokeRel49.5` corners: `90.7%` (`1.0.25 Bal`: `95.8%`) -> **`96.3%`**, Exposed End **`100.0%`**
- `SynDelay` / `SynPoll` full-stream connectors: **`0` / `0`** (`maxOffPath <= 1.5 px`, `0` missing starts/endpoints)

> **Verification scope note**: Offline Release compilation (`/W4 /WX`, static `/MT`), `6/6` CTest suites (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`), PE/SHA-256 verification of `build\Release\MapDrawer.exe` and `MapDrawer.exe`, `dumpbin /dependents`, exact scheduled event-stream identity between `1.0.26 Balanced` and `1.0.25 Fast 1800`, and a 3-second standalone idle process footprint check (`0.015625s` CPU, `1.32 MB` private memory) were directly observed in this session. `SynDelay` and `SynPoll` are synthetic robustness checks over full `MOVE`/`CTRL`/`LMB` streams (not verified internal Dota 2 client behavior). **`Balanced` (`SamplingFast1800`) was previously validated live in `1.0.25`; live in-game Dota 2 visual quality of `Experimental 1.0.26: Geometry-Aware` awaits in-game testing.**

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
