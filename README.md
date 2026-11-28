# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Optimized Stroke Planner & Engine**:
  - Clean geometric single-stroke font (`A-Z`, `0-9`, common punctuation).
  - Word-preserving, balanced multi-line wrapping maximizing readable glyph height within the calibrated area, centered horizontally and vertically.
  - Douglas-Peucker simplification, per-glyph shared-endpoint stroke merging, and nearest-neighbor + 2-opt stroke ordering to minimize pen-up travel and press/release transitions.
  - Non-coalesced virtual-desktop `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) with `timeBeginPeriod(1)` scoped strictly to active drawing, original cursor restoration, and instant input-release abort if Dota 2 loses focus.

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

- `src/font.*`: Single-stroke geometric vector glyph table and uppercase text normalization.
- `src/layout.*`: Word-preserving DP-balanced line wrapping, maximum-size search, DP simplification, endpoint merging, 2-opt route ordering, and bounds clamping.
- `src/config.*`: INI config persistence and height/edge-anchored resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/input_engine.*`: `SendInput` absolute `MOVE_NOCOALESCE` stroke injector, scoped `timeBeginPeriod(1)`, cursor restoration, and focus-loss safety guard.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware), `SetWinEventHook` listeners, dynamic `RegisterHotKey`, and temporary calibration/input hooks.

### Timing Tuning (`config.ini`)

Stroke pacing defaults (`Version=12`, `InitialSettleMs=55`, `CtrlSettleMs=6`, `PrePressSettleMs=18`, `PostPressSettleMs=18`, `MoveStepMs=10`, `MoveStepPx=5` = `500 px/s`, `CornerPauseMs=17`, `ReleaseGapMs=5`, `PostReleaseSettleMs=38`, `FinalSettleMs=10`) are stored under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, driven by high-resolution `QueryPerformanceCounter` waits (`timeBeginPeriod(1)` scoped strictly to drawing) to eliminate 15.6 ms Windows tick quantization. Between strokes, `LEFTUP` (`5 ms`) and `VK_CONTROL` (`38 ms`) remain released for `43 ms` (> 2.5 frames at 60 Hz) before moving the cursor, then settle `24 ms` (`PrePressSettleMs=18` + `CtrlSettleMs=6`) at the next start point before pressing `LEFTDOWN` to prevent unintended bridging lines.

## Measured Performance & Verification Scope

Verified on Windows 10/11 (MSVC 19.44 x64 Release `/O1 /Os /GL /MT`):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **366,080 bytes (0.35 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.14 MB / 1.31 MB** |
| Idle CPU usage (3s window) | **0%** |
| Overlay creation & render latency | **1.08 ms** (hint) / **3.10 ms** (input + preview) |
| Unit & layout test suite (`mapdrawer_tests.exe`) | **All assertions passed** |

Sample optimized layout outputs for a `260x256 px` (1080p) calibrated minimap:

- `FEEDER`: 1 line, `45.0 px` tall, `6` strokes, `871 px` ink, `158 px` pen-up travel
- `GO ROSHAN`: 2 lines, `43.5 px` tall, `8` strokes, `1137 px` ink, `224 px` pen-up travel
- `STOP FEEDING MID`: 3 lines, `40.5 px` tall, `14` strokes, `1537 px` ink, `312 px` pen-up travel
- `PUSH TOP TOWER NOW OR LOSE`: 5 lines, `37.0 px` tall, `21` strokes, `2352 px` ink, `537 px` pen-up travel

> **Verification Note**: Build, binary dependencies, icon embedding (`16/32/48/256 px`), idle CPU/memory, overlay render speed, focus-loss abort, resolution adaptation, and geometry layout parity were directly tested and verified. Live in-game Dota 2 rendering and timing verification across display modes could not be executed from the automated headless sandbox desktop and should be validated directly on an interactive Windows desktop running Dota 2.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
