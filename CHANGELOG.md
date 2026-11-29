# Changelog

All notable releases and engineering iterations for **MapDrawer** use semantic versioning (`1.0.x`).

## 1.0.21 — Fidelity Consolidation & Final Optimization (`Balanced` = `Fidelity1020`, `Mode 7` Experimental Polish)
- **Empirical `1.0.20` Findings Consolidated**:
  - Live Dota 2 testing confirmed **`Fidelity1020` (Combined)** achieved the best overall glyph quality, complete vertical stems, and highest consistency across repeated strokes (`Retrace > Dwell > Landing ≈ Combined` in speed, with only minor perceived difference), while **Dwell Only** failed (`persistent endpoint truncation`).
  - Fresh installs and configurations without `[Timing]` now start cleanly on **`Balanced` (`Fidelity1020`)** — preserving unchanged `1.0.20` Combined behavior without overwriting existing user selections (`Reference1014`, `ExpVel830`, `Fidelity1019`, `Custom`, etc.).
- **Tray Menu Profile Consolidation**:
  - **Primary Menu**: Simplified to **Balanced (`Fidelity1020`)**, **High Quality (`Reference1014`)**, **Fast (`Fidelity1020Retrace`)**, and **`Experimental 1.0.21` (`Fidelity1021`)**.
  - **Advanced / Diagnostics Submenu**: Preserves all historical and isolated A/B controls (`Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `Quality1014`, `Legacy109Exact`, `ExpFast400`) without cluttering regular use.
- **`Experimental 1.0.21` (`InterpolationMode=7`) Localized Quality & Overhead Refinements**:
  - **Root Cause of `'B'` Bowl Inconsistency**: In `1.0.20` (`BBBB` `56.5x68`, `BUY BKB` `60x60`), `bevel-to-bevel` segments had `totalBoundary + 6.0 = 13.50 px` — so upper bevels (`12.2–13.3 px`) ran in precision while `13.58–14.96 px` bevels (`lower bowl` / `upper chamfer`) crossed the cliff into `850 px/s` cruise. Setting `MinPrecisionSegPx=20.0` + `ShortApproachStepPx=3.2` + `BevelPauseMs=17` keeps ALL `'B'` bevels, `'D'` chamfers, and `'G'` inward spurs consistently out of high-speed cruise.
  - **Root Cause of `'S'` Stretched Corner Clipping**: On aspect-stretched phrases (`UNDERSTAND` `44.5x60`, `STOP FEEDING MID` `34.5x50`), `'S'`'s `~66°` mid-bends yielded `cosA = 0.378–0.402 >= 0.35`, dropping out of sharp-corner deceleration. Raising `CornerCosThreshold` to `0.48` (with `CornerPauseMs=26`) protects `'S'`, `'D'`, `'R'`, and `'G'` corners without slowing gentle `~45°` (`cosA >= 0.55`) octagon bevels.
  - **Short Independent Crossbars & Endpoint Dwell Trimming**: Lowered `EndRetraceMinSegPx` (`18.0 -> 14.0 px`) so compact `E`/`F` crossbars (`17.25 px` in `STOP FEEDING MID`) retain selective retrace, and trimmed redundant stationary holds already covered by `14 px` landing + retrace movement (`EndDwellMs` `36 -> 30 ms`, `EndRetracePreDwellMs` `20 -> 14 ms`, `EndRetracePostDwellMs` `12 -> 8 ms`) — making `IIII`/`HHHH`/`KKKK`/`TTTT`/`AAAA`/`I HAVE A BIG DICK` equal or `-0.6%..-3.9%` faster than `Balanced` while investing cleanly into `'B'`/`'D'`/`'G'`/`'S'` (`835–862 px/s` straight speed preserved).

## 1.0.20 — Stroke Endpoint Fidelity (`InterpolationMode=6` + Controlled Experimental Matrix)
- **Root Causes Diagnosed in `1.0.19` Endpoint Truncation (`I`, `H` stems, `K` stem, `T` vs `C`, `D`, `G`)**:
  - **Exit-Shoulder Overshoot (`clampStep < 1.5`)**: On `50 px`, `54 px`, and `60 px` vertical stems (`STOP FEEDING MID`, `I HAVE A BIG DICK`, `BUY BKB`, `UNDERSTAND`), `emitVelocityEnvelopeSegment` rejected clamping `shoulderEntryStart - d` whenever `0 < clampStep < 1.5` (`0.2–1.3 px`), executing an `850 px/s` (`5.1 px / 6 ms`) cruise hop deep past the `8 px` exit shoulder down to `~3–4 px` before the terminal endpoint.
  - **Insufficient Endpoint Approach Time & Dwell Before `LEFTUP`**: Continuous glyphs (`C`, `D`, `G`) dwell `24 ms` at their lower vertical corner and keep `LEFTDOWN` held for `100+ ms` along their horizontal leg so every intermediate corner vertex commits. Independent straight stems (`I`, `H`, `K`, `T`) covered their final `16 px` in only `~54–56 ms` (`4` moves including `25 ms` `endDwellMs`) before releasing `LEFTUP`, leaving too little time and too few slow post-arrival samples before release.
- **Endpoint Fidelity Engine (`InterpolationMode=6`, `~830 px/s` Cruise Preserved)**:
  - **Terminal Overshoot Fix**: When approaching `shoulderEntryStart` (`clampStep < 2.0`), transitions cleanly into deceleration instead of blasting a `5.1 px / 6 ms` cruise hop past the boundary.
  - **Adaptive Terminal Endpoint Landing Zone**: Extends deceleration strictly at actual terminal endpoints (`EndLandingZonePx`, `EndCoreZonePx`, `EndApproachStepPx/Ms`, `EndpointStepPx/Ms`) scaled cleanly to segment length without shrinking internal corners/bevels or forcing short strokes (`12 px`) into cruise.
  - **Extended Terminal Dwell & Stroke-Aligned Endpoint Retrace (`emitEndpointRetrace`)**: Supports independent stationary dwell (`EndDwellMs`) and optional convex-bounded backtracking strictly along the existing final stroke segment (`maxSafeRetrace = min(EndRetracePx, segLen * 0.35)` with `<= 1 px` rounding tolerance, zero overshoot, zero off-stroke geometry, and optional restriction to 2-vertex independent strokes via `EndRetraceIndependentOnly`).
- **Four Experimental `1.0.20` Profiles (`Reference1014` Default Retained, `1.0.19` Unchanged)**:
  - **`Fidelity1020Land`**: `15 px` adaptive landing zone (`7.5 px` core @ `2.1 px / 11 ms`, `3.2 px / 10 ms` shoulder, `25 ms` dwell).
  - **`Fidelity1020Dwell`**: `42 ms` terminal endpoint dwell (`8 px` landing zone + overshoot fix).
  - **`Fidelity1020Retrace`**: `4.0 px` stroke-aligned backtrack (`18 ms` hold -> `2 x 2.0 px` @ `10 ms` -> `12 ms` post-hold, on terminal segments `>= 18 px`).
  - **`Fidelity1020`** *(Combined)*: `14 px` landing zone + `36 ms` continuous-stroke dwell + conditional `3.5 px` retrace (`20 ms` hold -> `1.8 px / 10 ms` hops -> `12 ms` post-hold) restricted strictly to independent 2-vertex straight strokes (`I`, `H`, `K` stem, `T`, crossbars), preserving `843–862 px/s` cruise and adding `+4.8% to +10.1%` across standard messages vs `Fidelity1019` (`BUY BKB` `+8.6%`, `I HAVE A BIG DICK` `+10.0%`, `STOP FEEDING MID` `+9.5%`).

## 1.0.19 — High-Speed Drawing Fidelity (`~830 px/s` Envelope + Targeted Glyph Fixes)
- **Root Causes Diagnosed in `1.0.18` `ExpVel830`**:
  - **Forced 65% Cruise Bug on Short Segments**: `emitVelocityEnvelopeSegment` scaled deceleration zones whenever `entryShoulderPx + exitShoulderPx > segLen * 0.65`, forcing the middle `35%` of short segments (`~6.5–17 px`: `'B'`'s 8 bevels, `'D'` chamfers, `'G'` spur, `'?'` hook & dot, `'P'`/`'R'` seam overlaps) into `850 px/s` (`5.1 px / 6 ms`) cruise hops and abrupt vertex arrivals.
  - **Vertex Dwell Starvation**: `bevelPauseMs = 8 ms` (`< 10 ms`) and `cornerPauseMs = 18 ms` / `endDwellMs = 20 ms`, combined with skipping the arrival step wait, aliased fast corners/bevels/endpoints (`'B'`, `'D'`, `'G'`, `'C'`, `'K'`, `'R'`, `'S'`, `'?'`) against Dota 2 polling.
  - **Glyph Path Weaknesses**: 1-stroke `'A'` retraced `180°` up its right leg before turning into the crossbar (frequently dropping crossbars at speed); `'P'`/`'R'` used shorter `0.12` seam overlaps; `'?'` dot spanned only `0.12` height.
- **High-Speed Fidelity Solutions (Retaining `~830 px/s` Straight Speed)**:
  - **`InterpolationMode=5` Short-Segment Full Precision Envelope**: Never forces `850 px/s` cruise when `segLen <= entryShoulderPx + exitShoulderPx + max(cruiseStepPx, 6.0)`. Short bevels/hooks/spurs/overlaps run cleanly in bounded precision (`<= 422 px/s` approach, `3.0 px / 9 ms = 333 px/s` bevels, `2.5 px / 10 ms = 250 px/s` corners/endpoints) while long straight runs preserve `~835–864 px/s` cruise (`5.1 px / 6 ms`).
  - **Surgical Dwell & Transition Allocation**: Raises bevel dwell (`8 -> 15 ms`), corners (`18 -> 24 ms`), reversals (`24 -> 28 ms`), endpoints (`20 -> 25 ms`), and keeps tight `49 ms` pre-move / `37 ms` pre-down (`15 ms` Ctrl) / `22 ms` post-down pen-up stroke isolation (`HoldCtrlThroughout=0`). Execution stays within `+5.8% to +13.5%` of `ExpVel830` across phrases (`I HAVE A BIG DICK`: `5.39s -> 5.94s`, `+10.3%`, still `40%` faster than `Reference1014`).
  - **`GlyphSet::Targeted1019`**: Switches `'A'` to a natural 2-stroke left-to-right path (`/\` + independent `{{0.13, 0.62}, {0.59, 0.62}}` crossbar, eliminating `180°` retrace with only `+0.03–0.05s` total phrase impact), strengthens `'P'`/`'R'` (`0.16` seam overlap and `{0.33, 0.48}` leg anchor), and lengthens `'?'` dot (`0.16` height), wired through `planDrawing`, `InputOverlay` preview caching, and `config.ini`.
- **Clean A/B Isolation & Safe Upgrades**: Keeps **`Reference1014`** *(Default)*, **`Legacy109Exact`**, **`Quality1014`**, **`ExpVel830`**, **`ExpVel830Step8`**, **`ExpVel830Safe`**, and **`ExpFast400`** completely intact; exposes **`Fidelity1019`** (`InterpolationMode=5` + `Targeted1019`) and **`Fidelity1019Env`** (`InterpolationMode=5` + `1.0.14` glyphs) in the Tray menu and `config.ini` (`Version=19`) without overwriting existing `Version=18` settings.

## 1.0.18 — High-Speed Velocity Envelope (~830 px/s) & 1.0.14 Proportion Restoration
- **Why `1.0.17` Looked Slightly Worse Than `1.0.14` + Timer Overshoot Findings**:
  - `1.0.15`–`1.0.17` enforced aggressive height ceilings (`{58, 52, 48} px` on 1080p) vs `1.0.14`'s larger natural proportions (`84 px` / `54.5 px`), crowding small glyphs while still crawling at `300 px/s`. Restored `{68.0, 60.0, 54.0} px` readable ceilings so 3-line phrases (`DO U GET IT?`, `I HAVE A BIG DICK`, `STOP FEEDING MID`) render at exact `1.0.14` legibility without `84 px` single-word ink bloat.
  - Windows `QPC` `Sleep(1..4)` alone overshoots by `+0.8–1.2 ms` per wait (`10 ms -> 11.21 ms` avg, `6 ms -> 6.62 ms` avg). Added a `< 1.35 ms` `YieldProcessor()` active-draw tail inside `sleepInterruptible` (`0.00%` idle CPU) so `5.1 px / 6 ms` and `10 ms` waits match real-clock budgets within `~0.5%` (`5.22s -> 5.25s` measured).
- **`InterpolationMode=4` Asymmetric Continuous Velocity Envelope**:
  - Long interior straight segments cruise at **`~830 px/s`** (`5.1 px / 6 ms` = `850 px/s` nominal -> `835–864 px/s` expected straight speed; or `6.7 px / 8 ms` = `125 Hz` step cadence).
  - Brief `~2.5–3.5 px` vertex takeoffs after `20 ms` `postPressSettleMs` / vertex dwell, smooth `~8 px` corner-approach shoulders (`3.8 px / 9 ms = 422 px/s`) with proportional boundary step scaling (never jumping deep into corners), `~250 px/s` sharp corner/endpoint landings (`18–20 ms` dwell), `~200 px/s` direction reversals (`24 ms` dwell), `~438 px/s` polygon bevels (`8 ms` dwell), zero wait-skipping on micro-segments, and safe `46 ms` pre-move + `34 ms` pre-down (`14 ms` Ctrl) + `20 ms` post-down pen-up stroke isolation (`HoldCtrlThroughout=0`).
- **Distinguished Velocity Diagnostics & Selectable Profiles**:
  - `ExecutionEstimate` and `DrawStats` report `nominalCruisePxPerSec`, `expectedStraightPxPerSec` / `actualStraightPxPerSec`, `averageDrawPxPerSec`, `move`/`dwell`/`transition` durations, and event breakdowns.
  - Retained **`Reference1014`** as safe default (`Version=18`, no silent promotion of unverified settings); exposed **`ExpVel830`**, **`ExpVel830Step8`**, **`ExpVel830Safe`**, and **`ExpFast400`** alongside **`Legacy109Exact`** and **`Quality1014`** in the system tray menu and `config.ini`.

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
