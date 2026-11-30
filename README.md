# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Four timing profiles**: **Stable** is the validated Closure Precision profile. Three independent Mode 10 experiments test minimap **Resolution Adaptive** scaling, **Cost-Aware Layout**, and a conservative `21 ms` post-press settle (**Fast Stroke Start 21**).
- **Safe input execution**: The preview shares the drawing plan (including cost-aware layout selection) and time estimate; tagged `SendInput` supports Parsec/DeskIn, restores the cursor, and aborts on focus loss. See the [changelog](CHANGELOG.md) for timing and verification.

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

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) supporting `GlyphSet::Reference1014`, `GlyphSet::Targeted1019` (2-stroke `'A'`, strengthened `'P'`/`'R'`/`'?'`, footless single-stroke `'1'`), and `GlyphSet::GlyphPrecision` (`Targeted1019` plus lower extended `'Q'` diagonal tail), `13`-point rounded-bevel `'B'`, rectangular `'O'`/`'0'`, and uppercase text normalization.
- `src/layout.*`: Smart readability-aware word wrapping (`UNDER / STAND`, `UNBELI / EVABLE`, short/medium words intact), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), readable time-budget height ceilings (`{68, 60, 54} px` on 1080p), active `GlyphSet` propagation through measurement/wrapping/balancing/placement, unclipped descender/tail bounds checking (refined `'Q'` tail `y=1.08`), bounded `estimateExecution()`-driven Cost-Aware Layout candidate evaluation, near-collinear cleanup, and sequential reading order.
- `src/config.*`: INI persistence (`Version=37`). Obsolete selections (including retired 1.0.36 experiments) migrate to **Stable** (`SamplingClosurePrecision`) without changing calibration or unrelated settings.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: Shared Mode 10 planner and tagged `SendInput` scheduler.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ overlays reuse the cached drawing plan and timing estimate; preview and execution select the same geometry.
- `src/app.*`: Tray profile menu, window-event listeners, hotkeys, and input interception.

### Engineering Findings (`1.0.9` / `1.0.20` – `1.0.26` & Sampling Lab `v0.3.1`)

1. **`1.0.9` real wall-clock speed (`~320 px/s`)**: `GetTickCount()` quantized consecutive waits onto `15.625 ms` OS ticks (`6.48s` wall time on `I HAVE A BIG DICK` vs nominal `3.19s`).
2. **`1.0.20` live Dota 2 confirmation**: **Combined** landing+retrace produced complete stems and best glyph quality, while **Dwell Only** truncated endpoints.
3. **`1.0.21` localized defect root causes**: Fixed the `13.50 px` `'B'`/`'D'`/`'G'` bevel cruise cliff (`MinPrecisionSegPx=20.0`), `'S'` stretched mid-bends (`CornerCosThreshold=0.48`), and compact `>= 14 px` `E`/`F` crossbars.
4. **`1.0.22` Sampling Lab `v0.3.1` insights (`40/40` usable zigzag trials)**:
   - Zigzag completeness rose steeply between `<= 45 ms` and `>= 50–60 ms` while minimap ink survived past `6500 ms` and faded by `8000 ms`.
5. **`1.0.23` -> `1.0.25` Live A/B Diagnosis & Consolidation**:
   - Live Dota 2 testing confirmed restored `1.0.22` transitions (`52/22/15/24/12/36/14 ms`) eliminated the `1.0.23` diagonal connectors. **Fast 1800** (`SamplingFast1800`) met the user's speed and quality expectations and became the 1.0.26 production default.
6. **`1.0.26` Geometry-Aware live regression**: Mode 11 improved some offline sampling scores, but live `STOP FEEDING MID` had missing or distorted geometry. It is retained only as a diagnostic control. No simulator has been validated as Dota 2's internal drawing model.

### Timing Profiles & Tray Organization (`config.ini`)

| Tray profile | INI key | Behavior |
|---|---|---|
| **Stable** (default) | `SamplingClosurePrecision` | Validated Closure Precision baseline: Mode 10 `12 px / 6 ms` cruise, Glyph Precision, Active Vertex micro-retrace with up to `4 ms` surplus dwell trim, `B` spine-join/terminal closure protection, and `48 / 37 / 24 ms` stroke intervals |
| **Experimental A — Resolution Adaptive** | `SamplingResolutionAdaptive` | Derives from Stable; scales spatial classification relative to `217 × 218 px` (`±3%` snap to `1.0`), distinguishes minimap area scale from glyph scale, scales cruise down only on compact minimaps (`<= 2,000 px/s`), and keeps pixel settling tight and time budgets unchanged |
| **Experimental B — Cost-Aware Layout** | `SamplingCostAwareLayout` | Derives from Stable; evaluates up to `5` bounded layout candidates in `planDrawing()` using `estimateExecution()`, accepting a layout only for meaningful savings (`>= 90 ms`, or `>= 45 ms` when avoiding a word split) while guarding readability and dense compact glyphs |
| **Experimental C — Fast Stroke Start 21** | `SamplingFastStrokeStart21` | Derives from Stable; reduces `PostPressSettleMs` from `24` to `21 ms`, saving `3 ms` of scheduled time per stroke |

The intervals are release-to-move, subsequent move-to-press, and post-press. Ctrl is released between strokes in all four profiles. The experiments derive independently from Stable and do not stack.

## Verification Scope

The [changelog](CHANGELOG.md#1037--resolution-adaptation--layout-efficiency) records the user's live 1.0.36 follow-up results (**Stable** preserved; Bevel Precision V2, Stroke Direction, and `18 ms` Fast Stroke Start retired from the UI). The 1.0.37 experiments (`A`, `B`, `C`) have not yet been live-validated in Dota 2; offline sampling results do not establish in-game behavior.

## Private-Lobby A/B Testing

1. Fix resolution, calibration, and recording settings. Alternate each experiment separately against **Stable** via **Timing Profile** in the tray; wait for ink to clear between runs.
2. Across compact, medium, and large minimap sizes, compare `FEEDER`, `STOP FEEDING MID`, `BDBDBDB`, and `BUY BKB` for **A** (cross-resolution shape & endpoint consistency), `BUY BKB`, `UNDERSTAND`, and `I HAVE A BIG DICK` for **B** (word integrity & drawing speed without cramped text), and multi-stroke phrases (`IIIIIIII`, `HHHH`, `STOP FEEDING MID`, `FEEDER`) for **C** (`21 ms` start fidelity & zero connectors).
3. Compare the last visible full drawing and total time. Keep **Stable** for normal use until an experiment passes live validation.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
