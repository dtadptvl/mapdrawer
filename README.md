# Dota 2 Minimap Drawer (`MapDrawer`)

An ultra-lightweight native C++17 / Win32 utility that converts typed text into simulated `Ctrl + Left-Drag` drawing strokes on the Dota 2 minimap — delivered as a single portable Windows executable with zero external runtime dependencies.

## Features

- **Silent System Tray Utility**: Runs in the background (`~0%` idle CPU, `< 2.5 MB` private RAM) using event-driven `SetWinEventHook` foreground tracking and dynamic `RegisterHotKey` registration (no polling loops).
- **Focus-Safe Non-Activating Overlays**: Every overlay uses `WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED` so Dota 2 never loses focus, minimizes, or triggers Alt-Tab.
- **On-Screen Drag Calibration**: Supports both left-sided and right-sided minimaps, persists calibration to `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`, and adapts automatically when resolution or window dimensions change.
- **Real-Time Input Preview**: Intercepts typing cleanly via a temporary `WH_KEYBOARD_LL` hook while open (preventing unintended in-game actions), automatically uppercases Latin letters/digits, and renders the exact stroke geometry used for execution.
- **Geometry-Aware Stroke Planner & Adaptive Engine (`Timing v14`)**:
  - Refined geometric glyph set (`A-Z`, `0-9`, common punctuation) eliminating error-prone `180°` retraced foldbacks on `E, F, H, K, R, T, Y, 3`, using crisp rectangular `O`/`0` forms, and relocating closed-path seams (`O, D, Q, 0, 8, B`) onto straight edges with collinear overlaps to close endpoint seam gaps.
  - Word-preserving multi-line wrapping with one-word-per-line preference when practical, piecewise binary-search sizing across the small-glyph spacing threshold (`26.0 px`), bounded vertical expansion (`<= 1.45x`) to enlarge long single words (`UNDERSTAND`, `FEEDER`), and deterministic top-to-bottom, left-to-right reading order per word and glyph.
  - Selectable timing profiles via the system tray menu or `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini`: **`Reference`** (verified `3.0 px / 10 ms` safe default, `HoldCtrlThroughout=0`), **`AdaptiveVelocity`** (isolates straight-run acceleration while keeping reference pauses), **`AdaptiveFast`** (experimental V14 candidate with `7.5 px` straight cruise and precision `2.0–2.5 px` zones around starts, corners, reversals, and endpoints), and **`AdaptiveHoldCtrl`** (isolates continuous `Ctrl` holding).
  - Cached `DrawingPlan` + `ExecutionEstimate` across caret blinks with persistent GDI+ `UpdateLayeredWindow` surfaces, estimated duration display (`~X.XXs`) matching the exact shared schedule, `dwExtraInfo`-tagged `SendInput` allowing external Parsec/DeskIn input through input hooks without feedback loops, original cursor restoration, and instant focus-loss abort.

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

- `src/font.*`: Geometric glyph vector table (`A-Z`, `0-9`, punctuation) avoiding distortion-prone `180°` retraced foldbacks on `E, F, H, K, R, T, Y, 3`, rectangular `O`/`0`, straight-edge seam overlaps on closed paths (`O, D, Q, 0, 8, B, P, R`), and uppercase text normalization.
- `src/layout.*`: Word-preserving DP line wrapping (preferring one word per line when practical), piecewise binary-search sizing across the `26.0 px` spacing threshold, bounded vertical scaling (`<= 1.45x`), near-collinear vertex cleanup, deterministic top-to-bottom left-to-right reading order per word and glyph, and bounds clamping.
- `src/config.*`: INI config persistence (`Timing v14` presets preserving existing manual V13/Reference configs and calibration) and height/edge-anchored resolution adaptation.
- `src/dota_window.*`: Foreground `dota2.exe` identification and client-area tracking.
- `src/hook_input.*`: `dwExtraInfo` self-input tagging (`selfInputExtraInfo`), external/remote-injected hook acceptance (`shouldProcessMouseHookEvent` / `shouldProcessKeyboardHookEvent`), hook-level `ModifierTracker`, and `VK_PACKET`/zero-scancode translation.
- `src/input_engine.*`: `SendInput` (`MOUSEEVENTF_MOVE_NOCOALESCE`) stroke injector (`InterpolationMode=0/1/2/3`, where `3` is geometry-aware adaptive velocity accelerating long straight runs while slowing in `<= 4.5 px` corner/reversal/endpoint precision zones), tagging all drawing, modifier, emergency-cleanup, and cursor-restoration events via `dwExtraInfo`, role-tiered QPC dwells, shared `estimateExecution` model, and focus-loss safety guard.
- `src/overlay_windows.*`: Per-pixel alpha GDI+ `UpdateLayeredWindow` overlays with reusable `LayeredSurface` buffers released on hide/destroy, cached preview plans across caret blinks, and estimated duration display.
- `src/app.*`: Tray icon (`TaskbarCreated`-aware) with live **Timing Profile** switcher (`Reference`, `AdaptiveVelocity`, `AdaptiveFast`, `AdaptiveHoldCtrl`), `SetWinEventHook` listeners, dynamic `RegisterHotKey` (with `WH_KEYBOARD_LL` hotkey fallback), `dwExtraInfo`-filtered calibration/input hooks, cached plan handoff, and input interception.

### Timing Tuning & Selectable Profiles (`config.ini`)

Timing settings live under `[Timing]` in `%LOCALAPPDATA%\Dota2MinimapDrawer\config.ini` and can be switched live via the system tray menu or edited directly without rebuilding:

| Profile | Mode & Ctrl Behavior | Intent |
|---|---|---|
| **`Reference`** *(Default)* | `InterpolationMode=2` (`3.0 px / 10 ms`), `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms` | Empirically verified readable baseline preserved as safe default |
| **`AdaptiveVelocity`** *(Experimental)* | `InterpolationMode=3` (`CruiseStepPx=6.5`), same Reference pauses/transitions (`HoldCtrlThroughout=0`) | Isolates straight-run acceleration + vertex precision zones only |
| **`AdaptiveFast`** *(Experimental)* | `InterpolationMode=3` (`CruiseStepPx=7.5`, `4.5 px` precision zones at `2.0–2.5 px`), tightened dwells (`14–22 ms`), `HoldCtrlThroughout=0` | V14 fast candidate balancing completion speed under fade threshold |
| **`AdaptiveHoldCtrl`** *(Experimental)* | Same as `AdaptiveFast` with `HoldCtrlThroughout=1` | Isolates session-long `Ctrl` holding cleanly |

Existing manual `Version=13` `[Timing]` settings are preserved untouched on load. Changing `Profile=` in `config.ini` switches presets cleanly while leaving custom edits under `Profile=<name>` or `Profile=Custom` intact.

## Measured Performance & Verification Scope

Verified offline on Windows x64 Release (`/O1 /Os /GL /MT`, static CRT):

| Metric | Measured Result |
|---|---|
| Portable executable size (`MapDrawer.exe`) | **377,856 bytes (0.36 MB)** |
| Idle memory (`WorkingSet64` / `PrivateMemorySize64`) | **0.14 MB / 1.31 MB** |
| Idle CPU usage (3s window) | **0.00%** |
| Overlay activation & render latency | **1.24 ms** (hint) / **2.14 ms** (input + preview) |
| Unit, layout, glyph, seam, UI-cache, hook & adaptive tests (`mapdrawer_tests.exe`) | **ALL UNIT TESTS PASSED** *(see scope note below)* |

Schedule estimate comparison on the calibrated `217x218 px` minimap across all 11 regression inputs (`Reference` safe default vs. V14 isolated experimental profiles):

| Input | Strokes | `Reference` (Default) | `AdaptiveVelocity` (Vel. Isolated) | `AdaptiveFast` (Candidate) | `AdaptiveHoldCtrl` (`HoldCtrl=1` Isolated) |
|---|---:|---:|---:|---:|---:|
| `IIII` | `4` | `1.94s` (`134` ev) | `1.50s` (`90` ev) | `0.95s` (`82` ev) | `0.90s` (`76` ev) |
| `LLLL` | `4` | `2.58s` (`186` ev) | `2.02s` (`130` ev) | `1.28s` (`114` ev) | `1.24s` (`108` ev) |
| `OOOO` | `4` | `4.78s` (`370` ev) | `3.62s` (`254` ev) | `2.41s` (`222` ev) | `2.37s` (`216` ev) |
| `BBBB` | `4` | `6.02s` (`426` ev) | `5.10s` (`334` ev) | `3.35s` (`318` ev) | `3.31s` (`312` ev) |
| `HHHH` | `12` | `5.18s` (`338` ev) | `4.18s` (`238` ev) | `2.56s` (`218` ev) | `2.40s` (`196` ev) |
| `VVVV` | `4` | `3.18s` (`246` ev) | `2.37s` (`162` ev) | `1.66s` (`146` ev) | `1.61s` (`140` ev) |
| `BUY BKB` | `8` | `8.08s` (`589` ev) | `6.49s` (`430` ev) | `4.16s` (`385` ev) | `4.05s` (`371` ev) |
| `UNDERSTAND` | `13` | `6.42s` (`359` ev) | `6.15s` (`326` ev) | `3.75s` (`317` ev) | `3.58s` (`293` ev) |
| `STOP FEEDING MID` | `18` | `10.36s` (`657` ev) | `9.18s` (`535` ev) | `5.72s` (`498` ev) | `5.48s` (`464` ev) |
| `I HAVE A BIG DICK` | `17` | `10.04s` (`656` ev) | `8.57s` (`504` ev) | `5.41s` (`472` ev) | `5.18s` (`440` ev) |
| `DO U GET IT?` | `13` | `7.37s` (`477` ev) | `6.24s` (`364` ev) | `3.85s` (`338` ev) | `3.68s` (`314` ev) |

> **Verification scope note**: Offline build, unit tests (`mapdrawer_tests.exe` covering resolution adaptation, geometry layout/preview parity, closed-path seam overlaps, UI caching, overlay activation/render latency, non-matching focus abort, `dwExtraInfo` self-input tagging, external `LLKHF_INJECTED`/`LLMHF_INJECTED` hook acceptance, `ModifierTracker`, `VK_PACKET` decoding, config preservation/switching, and adaptive step distribution), preview PNG inspection, executable size, and idle RAM/CPU were directly verified in this environment. Because automated shell sessions run on a non-interactive desktop (`SetForegroundWindow`/`SendInput` blocked) without an attached Dota 2 instance or Parsec/DeskIn client, `testSimulatedCanvasExecution` was skipped cleanly, and live in-game Dota 2 testing of `AdaptiveVelocity` / `AdaptiveFast` / `AdaptiveHoldCtrl` (corner clipping, closed-path seam rendering on `O, D, Q, 0, 8, B`, stroke fading on long messages, and live Parsec/DeskIn interaction) remains unverified here. Accordingly, `Reference` stays the default until validated live in-game.

## Display Mode Compatibility & Limitations

Because this utility strictly avoids DLL injection, graphics hooks, memory reading/writing, and anti-cheat tampering:

| Display Mode | Support & Known Behavior |
|---|---|
| **Borderless Windowed** *(Recommended)* | Full compatibility. Overlays composite cleanly over the game via DWM without focus loss, minimization, or Alt-Tab. |
| **Windowed** | Full compatibility. Client-area tracking excludes window borders/titlebar and adapts automatically when moving or resizing the window. |
| **Exclusive Fullscreen** | Hotkeys and `SendInput` drawing work, and `WS_EX_NOACTIVATE` prevents minimizing Dota 2. When Windows Fullscreen Optimizations (FSO) is active (DX11 default on Windows 10/11), DWM composites overlays normally; under **true exclusive fullscreen** (e.g., Vulkan exclusive flip or FSO disabled), Windows DWM blocks external `HWND` overlays from appearing on top of the exclusive swapchain. |

## License

MIT License — see [LICENSE](LICENSE) and [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
