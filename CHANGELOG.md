# Changelog

All notable releases and engineering iterations for **MapDrawer** use semantic versioning (`1.0.x`).

## 1.0.17 — Regression Recovery, Restored 1.0.9 Control & Controlled Diagnostics
- **Root Causes Found in `1.0.16` Regression**:
  - Historical `1.0.9` used `GetTickCount()` (`15.625 ms` OS tick clock), causing consecutive waits (`>= 5 ms`) to phase-lock onto `15.625 ms` boundaries. Empirical Windows measurement proves `1.0.9` actually executed `~320 px/s` (`5 px / 15.63 ms`), `~31.2 ms` pre-move, `~31.3 ms` pre-down, `~15.5 ms` post-down (`~78 ms` stroke isolation), and `~15.6 ms` corner/bevel dwells (`6.48s` real wall time on `I HAVE A BIG DICK`) rather than nominal `833 px/s`.
  - `1.0.16` copied `1.0.9`'s nominal constants into a `1 ms` QPC engine (`26 ms` pre-move `< 33.3 ms` Dota tick, `22 ms` pre-down, `8 ms` Ctrl settle, `12 ms` post-down) and added `6.5 px / 6 ms` (`1083 px/s`) adaptive cruising with micro-segment wait skipping — causing diagonal stroke bridging, dropped short strokes, inconsistent glyph phase, and severe distortion, worsened by silent auto-promotion to default.
- **Restored Acceptable-Quality Default (`Reference1014`)**: Restored the empirically verified `1.0.14` reference configuration (`3.0 px / 10 ms`, `HoldCtrlThroughout=0`, `70/35/35/40/.../45/30 ms`) as default (`Version=17`) and automatically rescues broken `Version=16` `Balanced1016`/`HoldCtrl1016` configs back to `Reference1014` without silently promoting experimental presets.
- **Restored Exact Historical `1.0.9` Control (`Legacy109Exact`)**: Dedicated `ExecutionMode::Legacy109Gtc` execution path reproducing exact `1.0.9` `GetTickCount()` waits and step/dwell rules alongside `dwExtraInfo` self-input tagging and `SendInput` safety checks, with virtual `15.625 ms` tick-clock modeling in duration estimates.
- **Controlled Single-Variable Experimental Profiles & Rich Diagnostics**: Added `ExpLean300` (`3 px / 10 ms`, `48/38/22 ms` transitions, `12/18 ms` dwells), `ExpStep333` (`5 px / 15 ms` deterministic QPC matching `1.0.9` real velocity), and `ExpFast400` (`4 px / 10 ms`), alongside `Quality1014` (`1.0.14` `AdaptiveFast`). Exposed per-phase movement, dwell, transition, and input event breakdowns in `ExecutionEstimate` and `DrawStats`.

## 1.0.16 — Performance Recovery Attempt *(retracted due to in-game regression)*
- **Recovered Speed + Fidelity Default (`Balanced1016`)**: Replaced the slow `3.0 px / 10 ms` default that held back `1.0.14` and `1.0.15` with a `1.0.9`-matched `6 ms` QPC cadence combined with `1.0.14` geometry-aware corner/endpoint precision zones (`6.5 px` straight cruise, `2.5 px` corner/end approach, `14 ms` corner/end dwells, and `48 ms` guaranteed QPC pen-up isolation, `HoldCtrlThroughout=0`).
- **Resolved `1.0.15` Visual Regressions**: Restored `1.0.14` 13-point rounded-bevel `'B'` geometry and full `0.16` straight-edge seam overlaps on `O`, `D`, `Q`, `0`, `8`, `B`, `P`, and `R`.
- **Smart Layout Preserved**: Kept dynamic readability word splitting (`UNDERSTAND` -> `UNDER / STAND`, keeping `FEEDER` intact) and time-aware readable height caps (`58/52/48 px` on 1080p).
- **Selectable Fallbacks & Migration**: Auto-migrates pre-`1.0.16` `[Timing]` sections to `Balanced1016` (`Version=16`) while preserving `[Calibration]` and keeping `1.0.14 Adaptive Fast`, `1.0.14 Reference Fallback (3px/10ms)`, `1.0.9 Classic Speed`, and `1.0.16 + Hold Ctrl` one click away in the system tray menu and `config.ini`.
- **Consistent Versioning**: Unified EXE metadata (`resources/app.rc`, `resources/app.manifest`), CMake project version, documentation, and release tag at `1.0.16`.

## 1.0.15 — Smart Word Wrapping & Experimental Speed Profile *(superseded by 1.0.16)*
- Introduced dynamic compound/syllable word splitting (`UNDER / STAND`), time-aware readable height ceilings, and experimental `Speed` preset (`10.5 px / 8 ms`), but kept `Reference` (`3 px / 10 ms`) as active default and altered `'B'` geometry cleanly reversed in `1.0.16`.

## 1.0.14 — Adaptive Velocity & Closed-Path Seam Fixes *(Quality Reference)*
- Introduced geometry-aware adaptive velocity (`InterpolationMode=3`), closed-path seam relocation with collinear overlaps (`O`, `0`, `D`, `Q`, `8`, `B`), and selectable timing presets while keeping `Reference` (`3.0 px / 10 ms`, `70/35/35/40/.../45/30 ms`) active by default.

## 1.0.13 — Remote Desktop Input Compatibility
- Replaced blanket `LLKHF_INJECTED` / `LLMHF_INJECTED` hook rejection with unique `dwExtraInfo` self-input tagging across drawing, cleanup, and cursor restoration, enabling Parsec and DeskIn input (`ModifierTracker`, `VK_PACKET` translation, `RegisterHotKey` fallback) without feedback loops.

## 1.0.12 — Geometry-Aware Engine, Reading Order & Preview Caching
- Separated `180°` foldbacks on `E`, `F`, `H`, `K`, `R`, `T`, `Y`, `3` into clean multi-stroke paths, switched from `2-opt` tours to sequential top-to-bottom left-to-right reading order, added bounded vertical scaling, cached `DrawingPlan` + reusable `LayeredSurface` GDI+ buffers across caret blinks, and added estimated duration display in the input overlay.

## 1.0.10 – 1.0.11 — QPC Timing Fix & Glyph Restoration
- Replaced `GetTickCount` waits with high-resolution `QueryPerformanceCounter` waits (`timeBeginPeriod(1)` scoped to drawing) and restored single-stroke polygonal glyphs at `5 px / 10 ms`.

## 1.0.9 — Speed Baseline *(Speed Reference)*
- Tuned `5 px / 6 ms` (`~833 px/s`) stepping with polygonal glyphs and rectangular `O`/`0`.
