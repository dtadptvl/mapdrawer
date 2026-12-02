# Dota 2 Minimap Drawer (`MapDrawer`)

An offline native C++17/Win32 utility that converts text or one selected emoji into `Ctrl + Left-Drag` strokes on the Dota 2 minimap. It ships as one portable Windows executable with no separately installed runtime.

## Sampling research (private lobby only)

Use **`MapDrawerSamplingLab.exe`**, not the production tray utility, to run a sampling study. The lab collects trial images and timing traces automatically and packages the report with its evidence. Follow the [operator workflow](research/sampling_lab/README.md); see [research notes](docs/sampling-research.md) for what the measurements can and cannot establish. No manual screenshots, replay, or Python commands are required for the normal run.

## Features

- **Silent System Tray Utility**: Runs in the background using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Three timing profiles**: All profiles share the consolidated Mode 10 engine (`O`/`D`/`Q`/`0` loop closure, `B` closure, Active Vertex micro-retrace, and departure accounting): **Quality — Best Precision**, **Balanced — Best Overall** (default), and **Fast — Maximum Speed**.
- **Safe input execution**: The preview shares the exact drawing plan and time estimate. The tagged Win32 input path aborts on focus loss or an unsafe stroke start, releases simulated inputs, and restores the cursor after a completed draw. See the [changelog](CHANGELOG.md) for verification.

## Hotkeys & Controls

### Draw an emoji

Open the overlay with **Ctrl + Shift + Enter**. It starts in the text field. Press **Right** for pin 1, **Down** for pin 4, or **Left** for More. The arrows move the visible focus without moving the cursor. Selection only changes the preview; **Enter** draws the focused emoji or opens the library if More is focused. A separate Enter press confirms an emoji after the library opens.

| Default pin or action | Keys after opening |
|---|---|
| 👍 Like | Right, Enter |
| 👎 Dislike | Right, Right, Enter |
| ❤️ Love | Down, Left, Enter |
| 😂 Haha | Down, Enter |
| 😢 Sad | Down, Right, Enter |
| 😡 Angry | Left, Left, Enter |
| Browse all 30 | Left, Enter |

The pinned row wraps, including More. The library grid stops at its left, right, and bottom edges. **Up** from the first grid row closes the library and focuses More; **Up** again returns to text. Typing or clicking the text field also returns to text with your previous input intact. **Esc** cancels from any position. The mouse workflow remains **click an emoji → click Draw**.

To change a pin, open **More → Edit Pins**, choose a slot, and choose an emoji from the grid. Choosing an emoji already pinned swaps the two slots. **Reset** restores Like, Dislike, Love, Haha, Sad, and Angry. Pins are saved locally under `[Emoji] Pins` as stable identifiers. The original text-only workflow remains **Ctrl + Shift + Enter → type → Enter**.

[See the complete emoji catalog and the live timing results](docs/emoji-drawing.md).

### Keyboard controls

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
| `Enter` | Draw text or the focused emoji, or open More |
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

`MapDrawer.exe` statically links the MSVC CRT (`/MT`) and embeds `assets/app_icon.ico` + Per-Monitor DPI Awareness V2 manifest, importing only standard Windows system DLLs (`KERNEL32`, `USER32`, `GDI32`, `SHELL32`, `WINMM`, `gdiplus`, `d2d1`, `dwrite`, `windowscodecs`, and `ole32`).

## Architecture & Configuration

- `src/emoji.*`: Handcrafted normalized vector catalog, neutral emoji drawing plans and stable pin IDs. Color glyphs are a separate presentation rendered with Windows DirectWrite and Direct2D. No web service, downloads, or font installation is required on supported Windows versions.
- The picker is non-activating. Its temporary mouse hook consumes paired clicks over the picker but leaves input elsewhere alone; mouse Draw starts after the matching release. The keyboard picker does not depend on the mouse hook.

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) supporting `GlyphSet::Reference1014`, `GlyphSet::Targeted1019` (2-stroke `'A'`, strengthened `'P'`/`'R'`/`'?'`, footless single-stroke `'1'`), and `GlyphSet::GlyphPrecision` (`Targeted1019` plus lower extended `'Q'` diagonal tail), `13`-point rounded-bevel `'B'`, rectangular `'O'`/`'0'`, and uppercase text normalization.
- `src/layout.*`: Smart readability-aware word wrapping (`UNDER / STAND`, `UNBELI / EVABLE`, short/medium words intact), piecewise binary-search sizing across the `26.0 px` threshold, bounded vertical scaling (`<= 1.45x`), readable time-budget height ceilings (`{68, 60, 54} px` on 1080p), active `GlyphSet` propagation through measurement/wrapping/balancing/placement, unclipped descender/tail bounds checking (refined `'Q'` tail `y=1.08`), bounded `estimateExecution()`-driven Cost-Aware Layout candidate evaluation, near-collinear cleanup, and sequential reading order.
- `src/config.*`: INI persistence (`Version=45`). Upgrades retain the existing production profile and calibration. Legacy or obsolete selections migrate to **Balanced — Best Overall** (`SamplingBalanced`).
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
| **Quality — Best Precision** | `SamplingQuality` | Returns to exposed tips, revisits vulnerable starts, and spends more time at selected corners; unchanged `9.8 px / 6 ms` cruise (`48 / 37 / 24 ms` intervals) |
| **Balanced — Best Overall** *(default)* | `SamplingBalanced` | Adds a short return at eligible crossbar starts; retains `12 px / 6 ms` cruise, Active Vertex and closure protection (`48 / 37 / 24 ms` intervals) |
| **Fast — Maximum Speed** | `SamplingFastMode` | Uses fewer paced moves on straight interiors and less protection on low-risk geometry; preserves critical short turns and loop closures and revisits the exposed U tip and revisits the exposed U tip (`48 / 37 / 21 ms` intervals) |

The intervals are release-to-move, subsequent move-to-press, and post-press. Ctrl is released between strokes in all profiles.

## Verification Scope

The [1.0.45 changelog](CHANGELOG.md#1045-fast-u-leg-reliability) records the controlled live trials. The only engine change is a stroke-local Fast U endpoint return. A successful `SendInput` call does not establish when Dota processed the event.

To diagnose a private-lobby draw, launch MapDrawer with `MAPDRAWER_DRAW_TRACE` set to an absolute path to a local TSV file. The app buffers the estimate, requested/actual waits by phase, Win32 submission timings and results, and stroke-start cursor observations during each requested draw and appends them afterward. Unset the variable and restart to disable tracing. The trace does not capture the game, log idle input, or measure Dota's internal timing.

Run `py -3 tools/profile_draw_trace.py PATH_TO_TRACE.tsv` to get wait totals and per-event median, p95, and maximum submission latency for each draw. The tool reads existing files only.

## Private-Lobby A/B Testing

1. Fix resolution, calibration, and recording settings. Compare **Quality — Best Precision**, **Balanced — Best Overall** (default), and **Fast — Maximum Speed** via **Timing Profile** in the tray; wait for ink to clear between runs.
2. Start with `I HAVE A BIG DICK` for transitions, `VVVVWWWW CCCCCCCC` for sharp turns and terminal bars, and `BBBBBB DDDDDD` for bevels and closures. Repeat under the same settings without adding profile labels to the drawn text.
3. Keep **Balanced — Best Overall** for general use, **Quality — Best Precision** for tricky curved/compact phrases, or **Fast — Maximum Speed** when speed matters most.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
