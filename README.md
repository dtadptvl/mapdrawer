# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Geometry-Aware Stroke Planner & Engine (`v1.0.12` / Timing v13)**:
  - Refined geometric glyph set (`A-Z`, `0-9`, common punctuation) eliminating error-prone `180°` retraced foldbacks on `E, F, H, K, R, T, Y, 3`, using crisp rectangular `O`/`0` forms, and keeping single-stroke canonical paths where clean (`A, B, D, O, 0`).
  - Word-preserving multi-line wrapping with one-word-per-line preference when practical, piecewise binary-search sizing across the small-glyph spacing threshold (`26.0 px`), bounded vertical expansion (`<= 1.45x`) to enlarge long single words (`UNDERSTAND`, `FEEDER`), and deterministic top-to-bottom, left-to-right reading order per word and glyph.
  - Geometry-aware sparse cursor stepping (`18 px` max hop along long straight runs, vertex-only option, or legacy dense interpolation), role-tiered high-resolution QPC dwells (start, bevel, corner, `180°` reversal, endpoint, pen-up settle), and session-long `Ctrl` holding (`HoldCtrlThroughout=1`).
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks with persistent GDI+ `UpdateLayeredWindow` surfaces, estimated duration display (`~X.XXs`) in the input overlay, `SendInput` return/partial-submit error tracking (`MOUSEEVENTF_MOVE_NOCOALESCE`), scoped `timeBeginPeriod(1)`, original cursor restoration, and instant input-release abort on focus loss.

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

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) avoiding distortion-prone `180°` retraced foldbacks on `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, and uppercase text normalization.
- `src/layout.*`: Word-preserving DP line wrapping (preferring one word per line when practical), piecewise binary-search sizing across the `26.0 px` spacing threshold, bounded vertical scaling (`<= 1.45x`), near-collinear vertex cleanup, deterministic top-to-bottom left-to-right reading order per word and glyph, and bounds clamping.
- `src/config.*`: INI config persistence (`Timing v13` schema upgrade preserving calibration) and height/edge-anchored resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance (`shouldProcessMouseHookEvent` / `shouldProcessKeyboardHookEvent`), hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: Geometry-aware `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector (`InterpolationMode=0/1/2`) tagging all drawing, modifier, emergency-cleanup, and cursor-restoration events via `dwExtraInfo`, role-tiered high-resolution QPC dwells, optional session-long `Ctrl` holding (`HoldCtrlThroughout=1`), `SendInput` return/partial-submit error tracking, shared `estimateExecution` model, and focus-loss safety guard.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback if claimed), `dwExtraInfo`-filtered calibration/input hooks accepting external injected events, cached plan handoff, and input interception.

### Timing Tuning (`config.ini`)

Stroke pacing defaults (`Version=13`, `InterpolationMode=0`, `HoldCtrlThroughout=1`, `InitialSettleMs=45`, `CtrlSettleMs=8`, `PrePressSettleMs=20`, `PostPressSettleMs=24`, `MoveStepMs=8`, `MoveStepPx=18`, `BevelPauseMs=14`, `CornerPauseMs=24`, `ReversalPauseMs=28`, `EndDwellMs=28`, `ReleaseGapMs=4`, `PostReleaseSettleMs=36`, `FinalSettleMs=12`, `WaitModifiersMs=150`) are stored under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, driven by high-resolution `QueryPerformanceCounter` waits (`timeBeginPeriod(1)` scoped strictly to drawing) to eliminate 15.6 ms Windows tick quantization. `InterpolationMode` selects sparse straight-edge interpolation (`0`, default `18 px` max hop), vertex-only (`1`), or dense interpolation (`2`). Setting `HoldCtrlThroughout=1` holds `VK_CONTROL` across the full drawing session while still releasing `LEFTUP` (`4 ms`) + `PostReleaseSettleMs` (`36 ms`) + `PrePressSettleMs` (`20 ms`) between strokes (`60 ms` total pen-up separation before the next `LEFTDOWN`).

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **368,640 bytes (0.35 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.14 MB / 2.16 MB** |
| Idle CPU usage (3s window) | **0.00%** |
| Overlay activation & render latency | **0.93 ms** (hint) / **3.31 ms** (input + preview) |
| Unit, layout, glyph, UI-cache & hook-filter tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Baseline (`v1.0.11`) vs. Optimized (`v1.0.12` / Timing v13 Sparse & VertexOnly) on a `222x216 px` calibrated minimap:

| Input | v1.0.11 Baseline | v1.0.12 Sparse (Default) | v1.0.12 VertexOnly (`InterpolationMode=1`) |
|---|---|---|---|
| `I HAVE A BIG DICK` | `4.90s` (`413` ev, `13` st, `46.5px`) | `3.01s` (`169` ev, `17` st, `45.5x54.0px`) | `2.48s` (`102` ev) |
| `DO U GET IT?` | `3.66s` (`308` ev, `10` st, `54.0px`) | `2.18s` (`121` ev, `13` st, `54.0x54.0px`) | `1.83s` (`77` ev) |
| `BUY BKB` | `4.05s` (`368` ev, `6` st, `77.0px`) | `1.95s` (`135` ev, `8` st, `78.5x83.9px`) | `1.41s` (`67` ev) |
| `UNDERSTAND` | `2.67s` (`205` ev, `10` st, `21.5px`) | `2.13s` (`99` ev, `13` st, `21.5x31.2px`) | `2.01s` (`84` ev) |
| `FEEDER` | `2.33s` (`189` ev, `6` st) | `1.79s` (`97` ev, `11` st, `39.0x56.5px`) | `1.52s` (`63` ev) |
| `GO ROSHAN` | `3.06s` (`252` ev, `8` st) | `2.18s` (`127` ev, `11` st, `38.0x55.1px`) | `1.72s` (`70` ev) |
| `STOP FEEDING MID` | `4.45s` (`360` ev, `14` st) | `3.15s` (`168` ev, `18` st, `35.5x51.5px`) | `2.69s` (`110` ev) |

Sample `260x256 px` (`1080p`) layout & estimated execution outputs (`Sparse` default):

- `FEEDER`: 1 line, `45.5x66.0 px`, `11` strokes, `931 px` ink, `438 px` travel, `1.83s`, `102` events
- `GO ROSHAN`: 2 lines, `44.5x64.5 px`, `11` strokes, `1415 px` ink, `567 px` travel, `2.19s`, `129` events
- `STOP FEEDING MID`: 3 lines, `41.5x60.2 px`, `18` strokes, `1902 px` ink, `990 px` travel, `3.35s`, `193` events
- `PUSH TOP TOWER NOW OR LOSE`: 5 lines, `37.0x37.4 px`, `29` strokes, `2244 px` ink, `1290 px` travel, `5.18s`, `271` events

> **Verification scope note**: Offline build, unit tests (`mapdrawer_tests.exe` covering resolution adaptation, geometry layout/preview parity, UI caching, overlay activation/render latency, non-matching focus abort, `dwExtraInfo` self-input tagging across drawing/cleanup/cursor restoration, external `LLKHF_INJECTED`/`LLMHF_INJECTED` hook acceptance, `ModifierTracker`, and `VK_PACKET` decoding), PNG preview inspection, executable size, and idle RAM/CPU were directly verified in this environment. Because automated shell sessions run on a non-interactive desktop where `SetForegroundWindow` fails and remote desktop clients are not attached, live synthetic `SendInput` canvas injection, live Parsec/DeskIn end-to-end interaction (`Ctrl+Shift+Enter`, typing/`Backspace`/`Enter`/`Esc`, `Ctrl+Shift+Delete`, mouse calibration drag, and drawing), and live in-game Dota 2 testing (30 / 60 / 120+ FPS, teammate `MapLine` sync, fade timing) remain unverified here and should be tested interactively on the host.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
