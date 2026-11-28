# Changelog

All notable releases and engineering iterations for **MapDrawer** use semantic versioning (`1.0.x`).

## 1.0.16 — Performance Recovery (1.0.9 Speed + 1.0.14 Quality)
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
