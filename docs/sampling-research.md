# MapDrawer Minimap Sampling Research Notes (`sampling-lab-v0.1.0`)

## 1. Objective & Scope

This document establishes an evidence-based methodology to characterize Dota 2's minimap drawing pipeline without altering the stable production `MapDrawer.exe` (`1.0.21`) drawing engine. Every finding below distinguishes **empirically verified evidence** from **unverified hypotheses** pending live in-game `MapDrawerSamplingLab.exe` lobby runs.

## 2. Replay `CDOTAUserMsg_MapLine` Findings (Verified)

Direct verification against SteamTracking Protobufs (`master`) and real local Source 2 replays (using [`research/sampling_lab/replay_analysis/extract_mapline.py`](../research/sampling_lab/replay_analysis/extract_mapline.py)) established:

1. **Active Protocol Definitions:**
   - `CDOTAMsg_MapLine { optional int32 x = 1; optional int32 y = 2; optional bool initial = 3; }`
   - Client-to-server usercmd/client message: `DOTA_CM_MapLine = 301` (`CDOTAClientMsg_MapLine`)
   - Server-to-client / replay user message: `DOTA_UM_MapLine = 478` (`CDOTAUserMsg_MapLine { player_id = 1; mapline = 2; }`)
2. **Real Replay Recovery (`9108447355.dem`):**
   - Verified `89` `DOTA_UM_MapLine (478)` events across `4` players (`player_id = 0, 4, 5, 9`), including both `initial=True` stroke starts and `initial=False` continuation points.
   - Replay tick rate from `CDemoFileInfo`: `107498 ticks / 3583.27 s = 30.000 Hz` (`33.333 ms/tick`). Outer `DEM_Packet` frames step at `15.000 Hz` (`2 ticks = 66.67 ms` per frame).
   - **Verified Disproof of 1-Point-Per-Tick Ceiling:** Multiple `DOTA_UM_MapLine` events frequently arrive inside the exact same `demo_tick` (`dt_ticks = 0` bursts of 2–3 events at ticks `14870, 14872, 14878, 15540, 15546, 15550, 15558, 15564, 74266`). Therefore SourceTV tick spacing (`33.33 ms` / `66.67 ms`) does **not** directly expose client-side sampling frequency, and client-recorded / visual comparison experiments remain mandatory.
   - **Verified Minimap Screen-Pixel Coordinate Quantization:** Non-zero `|dx|, |dy|` map-unit steps cluster cleanly around distinct per-player quanta matching different minimap HUD pixel sizes:
     - Players `5` and `9`: `~72.86` map units/step
     - Player `0`: `~54.5` map units/step
     - Player `4`: `48.0` map units/step
     This confirms reported `MapLine` coordinates originate from integer minimap screen pixels mapped to Dota 2 world coordinates.

## 3. Preliminary Evidence Classification Table

| Research Parameter | Current Status | Observed Basis / Remaining Gap |
|---|---|---|
| **Coordinate quantization & minimap scaling** | **Verified** | Distinct integer-pixel world quanta (`48`, `~54.5`, `~72.86` units/px) directly observed across players in `9108447355.dem`. |
| **Same-tick MapLine bursting vs server tick rate** | **Verified** | Up to 3 `DOTA_UM_MapLine` messages observed within a single `demo_tick` (`dt_ticks = 0`), ruling out 1 point per 33.3 ms tick limit. |
| **OS input scheduling precision (`SendInput` + QPC)** | **Verified** | `MapDrawerSamplingLab.exe` QPC scheduler validated offline with `timeBeginPeriod(1)` + QPC spin-wait. |
| **Endpoint completion benefit of landing zone + retrace** | **Strongly supported** | Confirmed via prior 1.0.20/1.0.21 live Dota 2 A/B glyph tests; isolated stationary-dwell vs retrace matched-duration Exp D test pending. |
| **60 FPS vs 200 FPS independence** | **Strongly supported** | User live-tested visual equivalence at 60 FPS and 200 FPS; low FPS (`20, 30 FPS`) Exp G test still pending. |
| **Effective client sampling interval (`T_sample`)** | **Unverified** | Pending live Exp A / Exp B / Exp C paired execution in Dota 2 private lobby. |
| **Minimum spatial movement threshold (`D_thresh`) vs time gating** | **Unverified** | Pending Exp B SubMode 1 (fixed vel) & SubMode 2 (fixed disp) execution + `analyze_sampling_lab.py` model fit. |
| **Input-event triggering & duplicate coordinate handling** | **Unverified** | Pending Exp B / Exp D `RepeatedIdenticalCoords` vs genuine 1-px coordinate move test. |
| **Stroke initialization, termination & inter-stroke safe gaps** | **Unverified** | Pending isolated Exp E sweeps (`CtrlDown`, `LMBDown`, `PenUpMove`, `HoldCtrlThroughout`). |
| **Sustained rate limiting vs visual fade** | **Unverified** | Pending bounded Exp F sweep in private lobby. |
| **Local host vs hosted lobby / latency dependency** | **Unverified** | Pending Exp G comparison across local solo lobby vs hosted Singapore lobby + teammate observer check. |

## 4. Recommended Initial Live Experiment Matrix

Run all steps in a **private lobby or Demo Hero**, recording both visual screenshots (within `1–2s` of completion) and SourceTV lobby `.dem` replays where available:

1. **Timer Baseline (Offline, 5s):** Run **Validate QPC Timer** in `MapDrawerSamplingLab.exe` and confirm `P95 |jitter| < 200 µs`.
2. **Quick-Start Matrix (~45s per FPS condition):** Run `Quick-Start (~45s)` at `60 FPS`, `30 FPS`, and `20 FPS` (Exp G) to check whether client rendering frame rate (`cl_showfps` / `fps_max`) bounds zigzag peak retention or accepted point density.
3. **Exp B Decoupling Sweep (`20x` reps):** Compare `Constant Displacement = 3 px` across `[4, 8, 12, 16.67, 25, 33.33, 50 ms]` vs `Constant Velocity = 450 px/s` across the same intervals (`emitDuplicateCoords = ON` and `OFF`). Fit `analyze_sampling_lab.py` to distinguish fixed-time, fixed-distance, combined, coalesced, or event-driven sampling.
4. **Exp C Zigzag Nyquist Sweep (`20x` reps, randomized phase):** Sweep `zigzagVertexIntervalMs` over `[5, 8, 12, 16.67, 25, 33.33, 50, 70 ms]` at fixed spacing/amplitude; measure cutoff where peak retention drops below 80%.
5. **Exp D Endpoint Mechanism (`20x` reps):** Compare `ImmediateRelease`, `StationaryDwell (40 ms)`, `RepeatedIdenticalCoords (40 ms)`, `LandingZone (12 px)`, and `RetraceMatchedDuration (4 px / 40 ms)` in both forward and reverse orientations.
6. **Exp E State Transition Sweep (`10x` reps):** Independently sweep `penUpMoveDelayMs` and `lmbDownSettleMs` over `[0, 6, 12, 20, 35, 50 ms]` with alternating-direction parallel strokes to find exact connecting-line and dropped-head thresholds.

## 5. Production Integration Guardrail

No changes have been applied to `MapDrawer.exe` timing profiles (`1.0.21`, commit `8a4d9ae`). Do not modify production drawing logic until `analyze_sampling_lab.py` produces Verified/Strongly Supported parameter bounds from real in-game sessions.
