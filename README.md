# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Two timing profiles**: **Balanced** (`SamplingGlyphPrecision`) preserves 1.0.31 Balanced (1.0.30 Glyph Precision Mode 10, `12 px / 6 ms`, `10.8 px` reference, `52/22/15/24/12/36/14 ms` transitions, refined `'Q'` and footless `'1'`). **Experimental — Precision Efficiency** (`SamplingPrecisionEfficiency`) builds on the 1.0.31 Scale-Aware Precision foundation with true normalized font-space length, cleaned retrace thresholds, and targeted movement-envelope efficiency optimizations (`HoldCtrlThroughout=false`).
- **Safe input execution**: The preview shares the drawing plan and time estimate; tagged `SendInput` supports Parsec/DeskIn, restores the cursor, and aborts on focus loss. See the [changelog](CHANGELOG.md) for timing and verification.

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
- `src/layout.*`: Smart readability-aware word wrapping (`UNDER / STAND`, `UNBELI / EVABLE`, short/medium words intact), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), readable time-budget height ceilings (`{68, 60, 54} px` on 1080p), active `GlyphSet` propagation through measurement/wrapping/balancing/placement, unclipped descender/tail bounds checking (refined `'Q'` tail `y=1.08`), near-collinear cleanup, and sequential reading order.
- `src/config.*`: INI persistence (`Version=32`). Obsolete and pre-1.0.32 profile selections (`Version <= 31`, including `SamplingScaleAwarePrecision`) migrate cleanly to **Balanced** (`SamplingGlyphPrecision`) without changing calibration or unrelated settings.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance, hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: Tagged `SendInput` scheduler; both selectable profiles use Mode 10 with the same transitions.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, `GlyphSet`-aware cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray profile menu, window-event listeners, hotkeys, and input interception.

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

| Tray profile | INI key | Behavior |
|---|---|---|
| **Balanced** (default) | `SamplingGlyphPrecision` | Unchanged 1.0.31 Balanced / 1.0.30 Glyph Precision (Mode 10, `12 px / 6 ms` cruise, `10.8 px` reference, `52/22/15/24/12/36/14 ms` transitions, post-turn terminal & crossbar precision, refined `'Q'` & footless `'1'`) |
| **Experimental — Precision Efficiency** | `SamplingPrecisionEfficiency` | Derives from Scale-Aware Precision with true normalized font-space length (`hypot(dx/W, dy/H)`), retrace cleanup, and unnecessary-split / duplicate elimination while preserving precision anchors and transitions (`HoldCtrlThroughout=false`) |

Both share the corrected `GlyphSet`-aware layout, `52/22/15/24/12/36/14 ms` transition timings (`48 ms` release-to-move, `37 ms` move-to-press), and `GlyphSet::GlyphPrecision`. `SamplingScaleAwarePrecision` and historical profiles remain internal regression controls.

## Measured Performance & Verification Scope

MapDrawer 1.0.32 is a portable Windows x64 executable with static CRT (`/MT`). For a local build, run `build.bat` (or `cmake --build build --config Release`) and see `Release\MapDrawer.exe` under the CMake build directory. See the [changelog](CHANGELOG.md) for three-way benchmark comparisons (`Balanced` vs `Original Scale-Aware` vs `Precision Efficiency`) and verification; `build\Release\mapdrawer_tests.exe` prints the full `1.0.32` corpus and multi-sample coverage tables.

## Private-Lobby A/B Testing

1. Keep the same resolution, minimap calibration, camera, and recording settings. From the tray's **Timing Profile** menu, compare **Balanced** and **Experimental — Precision Efficiency**. Use `Ctrl+Shift+Enter` to enter each phrase.
2. Start with `LS59LS59 UFEAGQ`, `SSSSSSSSS 999999999`, `LLLLLLLL UUUUUUUU`, `STOP FEEDING MID`, `I HAVE A BIG DICK`, `UNDERSTAND`, and `BUY BKB`. Repeat each input multiple times per profile, alternating order and waiting for ink to clear between runs.
3. Capture the last visible full drawing. Compare small-glyph segment completeness, sharp corners, `'Q'`/`'K'`/`'A'`/`'R'`/`'X'`/`'Y'` diagonals, and total draw time. Keep **Balanced** as default unless **Experimental — Precision Efficiency** demonstrates consistently superior live results.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
