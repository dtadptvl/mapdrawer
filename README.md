# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Velocity-Aware & Sampling-Aware Engine (`1.0.27`)**:
  - **Glyph Sets**: Clean `1.0.14` geometric glyph set (`13`-point rounded-bevel `'B'`, separated multi-stroke `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, `0.16` seam overlaps on `O, D, Q, 0, 8, B`), plus **`Targeted1019`** (`GlyphSet=1`) adding 2-stroke `'A'`, `0.16` `'P'`/`'R'` seams + `{0.33, 0.48}` `'R'` leg anchor, and a `0.16`-height `'?'` dot while keeping identical proportions and smart word wrapping (`UNDERSTAND` -> `UNDER / STAND`, `FEEDER` intact).
  - **Primary Profiles (`1.0.27`)**:
    - **Balanced (`SamplingFast1800`, default for new configs)**: Unchanged user-validated `1.0.25 Fast 1800` (`Mode 10`, `10.8 px / 6 ms` cruise = `1,800 px/s` nominal, `MinPrecisionSegPx=18`, `EndLandingZonePx=7 / 2.8 px`, `PreSplit=10 ms` @ `1.6 px`, `CornerBudget=51`, `BevelBudget=38`, `EndBudget=56`, selective seam opt, `2.0 px` retrace `>= 4.5 px`) paired with full validated `1.0.22` transitions (`52/22/15/24/12/36/14 ms`).
    - **High Quality (`Reference1014`)**: Conservative `3.0 px / 10 ms` baseline (`1.0.14` glyphs) for maximum reliability.
    - **Experimental `1.0.27`: Movement Precision (`SamplingMovementPrecision`)**: Derived directly from `Balanced`, preserving `Mode 10` and every timing value; enables an isolated movement-only precision experiment for selected interior bends.
    - **Experimental `1.0.27`: Endpoint & Closure Precision (`SamplingEndpointClosurePrecision`)**: Derived directly from `Balanced`, preserving `Mode 10` and every timing value; enables an isolated endpoint/closure-only precision experiment.
  - **Advanced / Diagnostics**: Retains Geometry-Aware (`SamplingGeometry`, Mode 11) as a known live fidelity regression control, and preserves `1.0.25 Balanced` fallback (`SamplingFastSafeTrans`), `1.0.25 Fast 2000` (`SamplingFast2000`), `1.0.20 Balanced` (`Fidelity1020`), `Fidelity1020Retrace`, `1.0.24` A/B controls (`SamplingRobust`, `SamplingRobust1100`, `SamplingRobust1300`), `SamplingStrokeRel`, **`SamplingFast` (`1.0.23`, known live rendering regression)**, `Fidelity1021`, and `1.0.9–1.0.20` historical profiles cleanly for backward compatibility.
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks (`GlyphSet`-aware), estimated duration (`~X.XXs`) & phase/velocity diagnostics, `dwExtraInfo`-tagged `SendInput` compatible with Parsec/DeskIn, original cursor restoration, and instant focus-loss abort.
  - See [CHANGELOG.md](CHANGELOG.md) for full version history (`1.0.9`–`1.0.27`).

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
- `src/config.*`: INI config persistence (`Version=27`; aliases `Balanced`/`SamplingFast1800`/`Fast1800`, `SamplingGeometry`/`GeometryAware`/`Geom1026`, `Balanced1025`, `Fast2000`, `Balanced1020`, `HighQuality`; stable keys for both new precision profiles), initializing fresh installs (`Version=0` / missing `[Timing]`) to validated **`Balanced` (`SamplingFast1800`)**, while preserving existing `Version=13..26` user selections (including `SamplingFastSafeTrans`, `Fidelity1020`, and version-specific `Profile=Balanced`) untouched and rescuing broken `1.0.16` defaults.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector supporting `Balanced` (`SamplingFast1800`, `Mode 10`), **Experimental 1.0.27 Movement Precision and Endpoint & Closure Precision** (isolated Mode 10 engine options), **`Experimental 1.0.26: Geometry-Aware`** (`SamplingGeometry`, Mode 11; known live fidelity regression, under Advanced / Diagnostics), `1.0.25 Balanced` (`SamplingFastSafeTrans`), `Fast 2000`, `Mode 6–9` controls, `1.0.23 SamplingFast`, historical modes `0–5`, and `1.0.9` `GetTickCount()` (`ExecutionMode::Legacy109Gtc`).
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with focused primary **Timing Profile** menu (**Balanced**, **High Quality**, **Experimental 1.0.27: Movement Precision**, **Experimental 1.0.27: Endpoint & Closure Precision**) plus **Advanced / Diagnostics** (including `1.0.26 Geometry-Aware` marked as a known live fidelity regression, `1.0.25` controls, `1.0.20` fallbacks, `1.0.24 A/B`, `Stroke-Relative`, `1.0.21`, `1.0.23 Control` marked as known regression, and `1.0.9–1.0.20` controls), `SetWinEventHook` listeners, `RegisterHotKey` + `WH_KEYBOARD_LL` hotkey fallback, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` – `1.0.26` & Sampling Lab `v0.3.1`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: **Combined** landing+retrace produced complete stems and best glyph quality, while **Dwell Only** truncated endpoints.
3. **`1.0.21` localized defect root causes**: Fixed the `13.50 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), `'S'` stretched mid-bends (`CornerCosThreshold=0.48`), and compact `>= 14 px` `E`/`F` crossbars.
4. **`1.0.22` Sampling Lab `v0.3.1` insights (`40/40` usable zigzag trials)**:
   - Zigzag completeness rose steeply between `<= 45 ms` and `>= 50–60 ms` while minimap ink survived past `6500 ms` and faded by `8000 ms`.
5. **`1.0.23` -> `1.0.25` Live A/B Diagnosis & Consolidation**:
   - Live Dota 2 testing confirmed restored `1.0.22` transitions (`52/22/15/24/12/36/14 ms`) eliminated the `1.0.23` diagonal connectors, and **`Fast 1800` (`SamplingFast1800`)** satisfied user live speed/quality expectations to become **`1.0.26 Balanced`**.
6. **`1.0.26` Geometry-Aware live regression**: Mode 11 improved some offline sampling scores, but live `STOP FEEDING MID` had missing or distorted geometry. It is retained only as a diagnostic control. No simulator has been validated as Dota 2's internal drawing model.

### Timing Profiles & Tray Organization (`config.ini`)

| Tray Menu Group | Profile Key | Engine & Parameters | Role |
|---|---|---|---|
| **Primary** *(Default for fresh installs)* | **`Balanced`** (`SamplingFast1800`) | `Mode 10`, `10.8 px / 6 ms` (`1,800 px/s` nom.), `MinPrecisionSegPx=18`, `EndLanding=7 / 2.8 px`, seam opt, `52/22/15/24/12/36/14 ms` trans | User-validated baseline; unchanged in 1.0.27 |
| **Primary** | **`HighQuality`** (`Reference1014`) | `Mode 2` (`3.0 px / 10 ms`), `GlyphSet=0`, `HoldCtrlThroughout=0`, conservative dwells | Conservative `1.0.14` reference fallback |
| **Primary** | **`SamplingMovementPrecision`** | Derived directly from Balanced; `Mode 10`, all timing values unchanged; isolated movement option | Experimental `1.0.27` interior bend precision |
| **Primary** | **`SamplingEndpointClosurePrecision`** | Derived directly from Balanced; `Mode 10`, all timing values unchanged; isolated endpoint/closure option | Experimental `1.0.27` endpoint and closure precision |
| **Advanced / Diagnostics** | `SamplingGeometry` *(Mode 11; known live fidelity regression)*, `SamplingFastSafeTrans` *(1.0.25 Bal)*, `SamplingFast2000`, `Fidelity1020`, `Fidelity1020Retrace`, `SamplingRobust*`, `SamplingStrokeRel`, `SamplingFast` *(Known `1.0.23` regression)*, `Fidelity1021`, `Fidelity1019*`, `ExpVel830*`, `Quality1014`, `Legacy109Exact`, `ExpFast400` | Preserved with original profile identifiers/keys | Backward compatibility & historical A/B controls |

## Measured Performance & Verification Scope

MapDrawer 1.0.27 is built for Windows x64 with a static CRT. The release `MapDrawer.exe` is 429,056 bytes, PE version `1.0.27.0`, SHA-256 `E14197B09860CA93FFCB457EBE6263156A2DA3A0A6FCF4D45075CA26E6087203`. `dumpbin /dependents` lists only standard Windows DLLs. Historical benchmarks, including Mode 11's offline results, are in [CHANGELOG.md](CHANGELOG.md).

All 6 CTest suites passed. The 17 Balanced scheduled streams match 1.0.26; both experiments produced zero connectors in nominal, delayed, and polled full-stream simulations, with 0.68 px worst delayed off-path deviation. `build\Release\mapdrawer_tests.exe` prints the duration and per-glyph diagnostics for the 217×218 px minimap corpus. The sampling models are reported separately; they are not verified representations of Dota 2. Neither experiment is promoted before private-lobby validation.

## Private-Lobby A/B Testing

1. Keep the same resolution, minimap calibration, camera, and recording settings. From the tray's **Timing Profile** menu, run **Balanced**, **Movement Precision**, and **Endpoint & Closure Precision** separately. Use `Ctrl+Shift+Enter` to enter each phrase.
2. Start with `STOP FEEDING MID`, `SSSS`, `EEEE`, `GGGG`, `PPPP`, and `BBBB`. Repeat each input at least three times per profile, alternating profile order and waiting for ink to clear between runs.
3. Capture the last visible full drawing. Check for connectors first, then missing bars/corners, exposed tips, P/R/O/D closures, repeated-letter consistency, and first-to-last drawing time. Revert to **Balanced** unless a profile shows a clear visual gain with no connectors.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
