# Changelog

All notable releases and engineering iterations for **MapDrawer** use semantic versioning (`1.0.x`).

## 1.1.1: Keyboard-first emoji picker

- Added arrow navigation and one-press Enter confirmation for a focused emoji. Enter on More opens the library without drawing. Holding Enter cannot confirm the newly focused cell.
- Replaced Smirk with Bullseye in the same catalog position. A saved Smirk pin becomes Bullseye in the same slot. The 29 other emoji and six defaults are unchanged.
- Preserved mouse selection, Draw, pin editing, text input, calibration, and all three timing profiles. The drawing engine and Sampling Lab are unchanged.

## 1.1.0: Emoji Drawing

- Added 30 original minimap emoji drawings, with individual previews and explicit Draw confirmation. The selection icons are rendered in full color from the Windows emoji font.
- Added six persistent customizable pins, swap-on-duplicate behavior, and Reset. Existing calibration and timing profile selections retain their 1.0.45 interpretation.
- Kept the 1.0.45 text planner and drawing engine unchanged. The picker leaves Dota in the foreground and consumes its button pairs only while the overlay is open.

## 1.0.45: Fast U leg reliability


- **Fast:** Retrace up to 4.5 px along an exposed upward U terminal leg, then return to the exact endpoint while the button is still down. Preserve the existing release, settling, and cleanup paths. This improves some visibly shortened U uprights; it adds time on U-heavy words and is not a general speedup.
- **Quality and Balanced:** No engine changes. Balanced remains the default. Saved calibration and all three profile selections survive the INI version update.
- In the paused private reference environment (217 × 218 minimap), Fast `GROUP UP` went from 3.185 to 3.218 s median, three trials per arm. Two of three pristine draws had about 20.2 px of continuous U-rail geometry outside a 6 px tolerance. None of the three candidate draws did. The repeated-U holdout's 3 px result was mixed; the change did not eliminate every tip error. At the real larger 254 × 254 HUD, the worst repeated-U rail gap at 3 px fell from 15.2 to 3.5 px in two paired trials. The 145 × 145 checks did not find a comparable candidate U-rail regression.
- No experimental speed change advanced. Stroke-local Ctrl and the 48/37 ms interstroke guards remain unchanged.

## 1.0.44: Runtime Profiling and Fast Trials

**Production timing is unchanged from 1.0.43.** The 15–20% live Fast target was not reached. On the 19-stroke reference at 217 × 218, three traced private Dota 2 trials per configuration produced:

| Configuration | Scheduled | Scheduled moves | Live median (range) |
|---|---:|---:|---:|
| Balanced control | 6.031 s | 407 | 6.975 s (6.968–7.034 s) |
| Fast control | 5.495 s | 367 | 6.335 s (6.291–6.385 s) |
| Deadline pacing only | 5.495 s | 367 | 6.372 s (6.293–6.383 s) |
| Sparse Precision only | 5.495 s | 367 | 6.416 s (6.352–6.420 s) |

- Deadline pacing recovered 44–46 ms of wait across 43 eligible cruise events per run, with no rebases in the live trials and at least 5.005 ms from a paced submission returning to the next submission starting. That did not improve the live median. Sparse Precision removed no scheduled moves on the reference phrase; on `STOP FEEDING MID` it removed four but added 40 ms of scheduled time. Neither ships, and no combined experiment was justified.
- The separate ordinary-corner budget candidate removed 60 ms from the reference estimate without removing calls; it was not advanced to live testing. Protected contours, departure accounting, and the 48/37 ms pen-up intervals were not changed.
- Long LEFTDOWN calls occurred both in private Dota 2 (median 13.281 ms; p95 23.262 ms across 57 presses) and on the foreground Win32 test canvas (median 17.072 ms; p95 23.744 ms across 19). Timing was measured around the submission path, separately from post-press settling. The exact source of the latency was not isolated.
- Added an offline trace summarizer and schedule-fingerprint and canvas-profiling test modes. INI `Version=44` retains calibration and saved production profiles.
- All 90 plan and complete scheduled input fingerprints matched 1.0.43 across the three profiles and three calibration sizes. All six Release CTest suites passed. The final executable drew the reference on Fast in 6.374 s and completed private B/D, connector, and loop spot checks; no visible connectors in the reviewed captures. Some early ink faded in the longer loop run and was checked in a mid-draw capture.

## 1.0.43: Maximum Fidelity & Sparse Motion

- **Quality:** Add in-stroke returns at vulnerable starts and exposed tips. Widen precision coverage and allow up to `52 ms` of dwell at selected critical vertices instead of the usual `40 ms`. Keep the original font and `9.8 px / 6 ms` cruise. At 217 × 218, modeled B/D junction coverage in `BBBBBB DDDDDD` rose from `54.90%` to `93.14%`; closure hits rose from `405/408` to `408/408`, and worst path deviation fell from `2.63` to `1.91 px`. Segment coverage stayed at `100%` across the tested corpus. Final-sample position can still regress even when the ink reaches the tip: on `VVVVWWWW CCCCCCCC`, worst-model final-near coverage fell from `90.62%` to `25.00%`, while ink-end coverage stayed at `100%`. Longer phrases are more exposed to ink fading.
- **Balanced (default):** Revisit eligible short crossbar starts that meet ink from a prior stroke; retain the upright return, closure handling, and original movement profile elsewhere. For `IIIIHHHH EEEEFFFF` at 217 × 218, worst-model start coverage rose from `88.44%` to `91.88%` for `312 ms` of added scheduled time. Timing across the ten-phrase corpus rose by about `0.7%` at each size.
- **Fast:** Use wider, proportionally paced steps (up to `18 px`) only inside eligible straight legs, including safe interiors of protected loops. Keep the existing loop corner and closure schedule and the original cost-aware layout. More aggressive landing and dwell cuts caused modeled missing endpoints and were rejected. Across the ten phrases, scheduled input calls were unchanged at 145 × 145, fell from `5,048` to `5,011` at 217 × 218 and from `5,292` to `5,217` at 290 × 290. Scheduled time was essentially unchanged; the `5.0–5.8 s` actual target was not demonstrated.
- **Shared timing:** For audited Mode 10 profiles, start near-vertex residence after a successful move submission, not before it. Preserve duplicate-pixel handling, `48 / 37 ms` transition isolation, stroke-local Ctrl, unbatched motion, and `MOVE_NOCOALESCE`. Submission success does not establish when Dota processes the move.

19-stroke benchmark at 217 × 218 (scheduled, excluding final cursor restore; tracked restore is a separate Win32 call):

| Profile | Scheduled 1.0.42 → 1.0.43 | Total inputs (moves) | 1.0.43 movement / dwell / transition | 1.0.42 live median |
|---|---:|---:|---:|---:|
| Quality | 6.820 → 7.563 s | 577 → 617 (499 → 539) | 3.351 / 2.133 / 2.079 s | 7.850 s |
| Balanced | 5.979 → 6.031 s | 481 → 485 (403 → 407) | 2.348 / 1.604 / 2.079 s | 6.860 s |
| Fast | 5.495 → 5.495 s | 451 → 445 (373 → 367) | 2.037 / 1.436 / 2.022 s | 6.354 s |

Each scheduled row has `39` Ctrl events and `39` mouse button events. In the archived median Fast run, `439` timed submissions plus one separately logged restore consumed `918 ms` in the timed path (median `1.40 ms`, p95 `3.05 ms`). In-ink moves took `538 ms`; LEFTDOWN alone took `288 ms` without coordinate conversion. The move timer combines conversion with Win32 submission and excludes trace buffering and disk output. No matched traced/untraced live samples were collected, and the archived actual durations are not 1.0.43 results.

**Verification:** The offline benchmark (`mapdrawer_tests.exe --production-benchmark`) covers ten phrases, three sizes, and all three profiles. It reports start/junction, ink reach versus final samples, essential segment coverage, closure hits, worst-path deformation, repeat spread, and a local-return timing proxy. The nominal/delayed/polled full-stream models found no unintended connectors or missing starts/endpoints; this does not validate rendering in Dota. The foreground Win32 fixture checks input cleanup, cancellation, focus loss, and restoration. A private-lobby state could not be verified, so no 1.0.43 game inputs or live timings were collected.

## 1.0.42: Live-Driven Engine Optimization

- **Transitions:** Retain `48 / 37 ms` release-to-move and move-to-press with Ctrl released between strokes. The current timings, `52 / 37 ms`, and `48 / 42 ms` were compared in the private Dota 2 session on the two reported connector phrases. The reported connector was not reproduced; neither longer wait demonstrated a reliability benefit.
- **Quality:** Finalize targeted zones before cruise eligibility and only shrink their combined span for real overlap. Protect sharp reversals, compact bends, terminal bars, loop and bowl closures, and perpendicular stroke-start junctions without a new font or cruise speed.
- **Balanced:** Add narrow takeoff protection and a short in-stroke return for upright strokes that start on an already drawn crossbar. A private follow-up capture showed better T-junction contact without a pen lift. Preserve the original layout, 2,000 px/s cruise, exact departure accounting, and existing closure budgets.
- **Fast:** Replace the blanket B/D bevel settings with angle, segment length, size, and closure/junction tiers where safe. Open and ordinary legs omit unnecessary waits or hops. Retain the 1.0.41 schedule for protected closed O/D/Q/0 contours after the more aggressive candidate regressed modeled closure. The original font and active-profile cost-aware layout remain in use.
- **Diagnostics:** Separate precision, cruise, stationary dwell, retrace, and transition waits. Report estimate, runtime wait requests, and timing around Win32 submissions without logging outside explicitly traced draws. The offline glyph audit reports ink reach, final-sample position, segment coverage, and deformation separately.

**Private Dota 2:** 18 completed transition trials, with no visible connector in the 17 reviewable final captures. On the fixed 217 × 218 minimap, three 19-stroke repeats per profile gave medians of 7.850 s (Quality), 6.860 s (Balanced), and 6.354 s (Fast), a 7.4% Fast saving. The final T-junction-only adjustment was tested separately; its Fast 19-stroke spot check took 6.381 s with the same 5.495 s estimate. The 12–15% target was not reached. In Fast's median run the measured waits accounted for 5.423 s, including 30 ms of overshoot; the Win32 submission path accounted for 0.918 s. This is not a measurement of Dota's input consumption.

**Regression tests:** Six Release CTest suites passed, including foreground Win32 cleanup, restoration, and the three-size glyph audit. Short isolated runs do not rule out intermittent connectors.

## 1.0.41: Production Reliability and Fidelity

- **Shared input safety:** Check that Win32 reports the mouse button up before moving between strokes and that the cursor has arrived within one pixel of the requested start (per axis) before pressing. Abort and clean up on mismatch. Allow a short, bounded check for the cursor to return after the final stroke; do not force it back if the user has already moved it elsewhere. Keep the `48 / 37 ms` pen-up intervals and release Ctrl between strokes. Opt-in `MAPDRAWER_DRAW_TRACE` records submission timing and cursor observations, not client consumption.
- **Quality:** Protect diagonal reversals, including the takeoff into a sharp first turn, and scale protection for exposed terminal bars to glyph width. Return the retrace to exposed diagonal tips after sharp reversals. Preserve the original font, closure protections, and `1,633 px/s` cruise.
- **Balanced:** Transfer exactly the dwell removed above the corner floor. Ineligible terminal seams or rounded duplicate points do not donate dwell. Preserve Mode 10, `12 px / 6 ms` cruise, and the current default.
- **Fast:** Restore the original `B` and `D` outlines and strengthen dense bevels and closure movement. Score bounded layout candidates using Fast's active schedule, the same one used by the preview and executor.
- **Upgrade:** INI `Version=41` preserves calibration and all three 1.0.40 profile selections.

Scheduled time across the same 11-phrase corpus as 1.0.40 (total seconds; not in-game wall time):

| Size | Quality | Balanced | Fast | Fast vs Balanced |
|---|---:|---:|---:|---:|
| 145 × 145 | 74.431 | 66.026 | 59.689 | 9.6% faster |
| 217 × 218 | 76.393 | 66.951 | 61.353 | 8.4% faster |
| 290 × 290 | 77.051 | 67.985 | 62.040 | 8.7% faster |

At 217 × 218, the separate glyph audit found Quality's modeled paths within 2.5 px of 100% of sampled `V` and `W` starts and 98.69% of `C` starts, retaining every tested `V`, `W`, and `C` endpoint. The corpus-wide final-sample endpoint metric remains lower for Quality than Balanced (90.16% vs 92.77%). In the fixed compact `B`/`D` layout, adaptive LOD saved only 34 ms while removing 20.94 px of intended ink, so Fast now retains the original vertices.

The independent `52 / 37 ms` and `48 / 42 ms` transition candidates added 72 ms and 90 ms respectively to the 19-stroke regression phrase. Neither improved on the existing timing in the full-stream lag models. The reported 1.0.40 connector was not reproduced in the private comparison, so its cause is still unknown.

**Verification:** All six Release CTest suites passed, including the foreground Win32 canvas, displaced-start abort, and Ctrl/LMB cleanup and cursor restoration. In a single-player paused Dota 2 session at 1920 × 1080 with the same 217 × 218 calibration, three repeats per profile of the 19-stroke phrase showed no visible interstroke connector. Median wall times were 7.564 s (Quality), 6.800 s (Balanced), and 6.416 s (Fast). All 12 traced release draws, including the targeted stress cases, matched the requested Win32 stroke-start and restored cursor positions. Early ink faded before some longer stress draws finished, so their post-draw captures do not independently establish that every segment was rendered.

## 1.0.40 — Production Profile Consolidation

Live A/B testing of `1.0.39` confirmed that **Loop Closure Precision** delivered the strongest overall quality — particularly across `O`, `D`, `Q`, and `0` — and is promoted as **MapDrawer 1.0.40**'s unified production foundation. Release `1.0.40` consolidates the tray menu into three Mode 10 production profiles (**Quality — Best Precision**, **Balanced — Best Overall**, **Fast — Maximum Speed**), preserves validated transitions (`52 / 22 / 15 ms`, `ReleaseGapMs=12`, `PostReleaseSettleMs=36`, `FinalSettleMs=14`, `HoldCtrlThroughout=false`), retires experimental profiles from the menu (retaining historical presets internally for regression verification), and migrates INI config cleanly (`Version=40`).

- **Balanced — Best Overall** (`SamplingBalanced`, default, `PostPressSettleMs=24`):
  - Promotes `1.0.39` Loop Closure Precision (`Mode 10`, `12 px / 6 ms` cruise, Glyph & Movement Precision, Active Vertex micro-retrace with up to `4 ms` surplus trim, `B` closure protection, Loop Closure Precision, original geometry/direction/layout).
  - **Targeted departure accounting audit**: Prevents `finishSamplingAwareBoundary()` from deducting `8 ms` (`departureMs`) when the next segment is a terminal `RedundantInteriorSeam` (`P`, `R`, `8`, `B`), a terminal `LoopClosure` middle bar (`6`), or a terminal non-corner bend (`?` post-turn) where `emitVelocityEnvelopeSegment()` skips entry departure protection (`applyEntryProtection=false`). Eliminates unmatched `-8 ms` reductions and preserves Active Vertex micro-retrace at those junctions, while keeping unaffected strokes (`O`, `D`, `Q`, `0`, `9`, `A`, `L`, `U`, `S`, `5`, etc.) bit-for-bit identical to `1.0.39` `SamplingLoopClosurePrecision`.
- **Quality — Best Precision** (`SamplingQuality`, `PostPressSettleMs=24`):
  - Built directly on `SamplingBalanced`, disables surplus Active Vertex dwell trim (`reduceActiveVertexDwell=false`), reduces cruise speed (`9.8 px / 6 ms`, `1,633 px/s`) and expands precision short-segment threshold (`minPrecisionSegPx=22.0`) plus approach/corner/endpoint budgets (`54 / 42 / 60 ms`), and applies targeted `selectiveQualityPrecision` around `B`, `D`, `S`, `5`, `9`, `O`, `Q`, `0`, `L`, `U` (including compact multi-bend spans, interior `B`/`D` bevel shoulders, extended post-turn protection, and `Q` tail `gpTarget`).
  - Lifts overall modeled corner fidelity from `91.29–91.56%` (**Balanced**) to **`96.76–97.01%`** (`100.00%` segment coverage across all three tested minimap sizes) at `+10.7%` to `+12.1%` scheduled time.
- **Fast — Maximum Speed** (`SamplingFastMode`, `PostPressSettleMs=21`):
  - Derived cleanly from **Balanced** on the shared Mode 10 scheduler (`HoldCtrlThroughout=false`), combining `21 ms` post-press settle (`-3 ms/stroke` across shared `48 / 37 ms` release/move safety intervals), `costAwareLayout=true` (`planDrawing` preview-to-execution parity), compact `GlyphLod::Adaptive` (`B`/`D` merged bevel walls), trimmed non-critical approach/dwell budgets, and selective Active Vertex pruning on low-risk open turns while keeping full `10 ms / 2.0 px` takeoff shoulders, Active Vertex protection on `B`/`D`/hairpins/dense bevels/short spans/loop-closure junctions, and closure reliability.
  - Achieves **`-9.8%` to `-11.3%`** total scheduled execution savings (`-15.4%` on `BUY BKB` at `217 × 218 px`) with `99.60–100.00%` modeled loop closure, `99.78–99.96%` coverage, and `0` unintended connectors (`Nominal`, `Delayed24`, `Polled`).
- **Verification hardening**: Fixed out-of-bounds `tr.moves[k + 4]` loop guard and `< 0.4 px` rounded-duplicate short-circuit (`dupPlan` now tests `{20.4, 60.4} -> {19.8, 59.8}`, `0.85 px` rounding to `(20, 60)`) in `testLoopClosureAndAdaptiveVertex1039()`, updated loop closure checks to compare actual sampled opening vs. closing trace geometry, and added `testProductionProfiles1040()`.

Offline `11`-phrase (`DO U GET IT?`, `OOOOOO DDDDDD`, `QQQQQQ 000000`, `BDBDBDB`, `LLLLSSSS 55559999`, `LS59BDB UFEAGQ`, `STOP FEEDING MID`, `I HAVE A BIG DICK`, `UNDERSTAND`, `BUY BKB`, `PPPP RRRR 6666 8888`) × `3`-size × `7`-model (`Global33`/`Global38`/`Global40` 10-phase, `Stroke495`, `Elapsed46`, `Coalesce50`, `Displacement3`) metrics:

| Size | Profile | Total ms (`Δ vs Bal`, M / D / T) | Corners / End | O/D/Q/0 Clos (maxGap) | Cov / NormErr / Spread |
|---|---|---|---:|---:|---|
| `145 × 145` | `1.0.39A` | `66026` (-0.1%, 29134/19146/17746) | 91.32% / 89.87% | 100.00% (1.00 px) | 100.00% / 0.01340 / 0.61 |
| `145 × 145` | **Quality** | `73170` (+10.7%, 35123/20301/17746) | **97.01%** / 89.45% | **100.00%** (1.00 px) | **100.00%** / **0.01172** / 0.61 |
| `145 × 145` | **Balanced** | `66083` (+0.0%, 29198/19139/17746) | 91.42% / 89.80% | **100.00%** (1.00 px) | **100.00%** / 0.01338 / 0.61 |
| `145 × 145` | **Fast** | **`58609`** (**-11.3%**, 23258/18091/17260) | 87.24% / 88.45% | 99.60% (1.00 px) | 99.96% / 0.01633 / 1.24 |
| `217 × 218` | `1.0.39A` | `66870` (-0.1%, 29848/19276/17746) | 91.29% / 92.67% | 99.13% (0.17 px) | 99.99% / 0.00866 / 0.76 |
| `217 × 218` | **Quality** | `75058` (+12.1%, 37114/20198/17746) | **96.76%** / 90.52% | 99.21% (0.40 px) | **100.00%** / **0.00760** / **0.59** |
| `217 × 218` | **Balanced** | `66960` (+0.0%, 29918/19296/17746) | 91.38% / **92.77%** | 99.13% (0.17 px) | 99.99% / 0.00867 / **0.59** |
| `217 × 218` | **Fast** | **`60422`** (**-9.8%**, 23923/19239/17260) | 85.78% / 90.31% | **100.00%** (0.45 px) | 99.85% / 0.01147 / 1.01 |
| `290 × 290` | `1.0.39A` | `67842` (-0.2%, 30564/19532/17746) | 91.33% / 92.32% | 100.00% (0.17 px) | 99.97% / 0.00726 / 0.86 |
| `290 × 290` | **Quality** | `75726` (+11.4%, 37641/20339/17746) | **96.88%** / **92.68%** | **100.00%** (0.33 px) | **100.00%** / **0.00618** / **0.53** |
| `290 × 290` | **Balanced** | `68000` (+0.0%, 30656/19598/17746) | 91.56% / 92.05% | **100.00%** (0.17 px) | 99.97% / 0.00723 / 0.63 |
| `290 × 290` | **Fast** | **`61157`** (**-10.1%**, 24183/19714/17260) | 87.06% / 90.05% | **100.00%** (0.41 px) | 99.78% / 0.01071 / 0.87 |

- **Key trade-offs & notes**:
  - `217 × 218 px` focus glyph corners (**Quality / Balanced / Fast**): `O` `100.00% / 98.71% / 96.23%`, `D` `91.73% / 79.35% / 68.32%`, `B` `93.24% / 83.26% / 72.75%`, `P` `99.56% / 95.44% / 92.65%`, `L` `100.00% / 100.00% / 94.71%`, `U` `99.26% / 98.90% / 93.01%`, `S` `99.47% / 99.16% / 97.16%`, `5` `99.71% / 99.56% / 97.06%`, `9` `100.00% / 98.97% / 95.74%`.
  - **Quality** adds `+10.7%` to `+12.1%` scheduled time for highest geometric fidelity (`+5.3` to `+5.6 pp` overall corner hits; `+12.38 pp` on `D`, `+9.98 pp` on `B`); **Fast** trades `-4.18` to `-5.60 pp` corner hits (and compact `B`/`D` bevel wall simplification) for `-9.8%` to `-11.3%` faster draws while preserving closures and connector safety.
  - Synthetic sampling metrics measure offline trajectory behavior under modeled assumptions only and do not substitute for live Dota 2 testing.
- **Verification**: Release `ctest` (`6/6` passed: `unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`) with `/W4 /WX`; `mapdrawer_tests.exe` printed `ALL UNIT TESTS PASSED.` (`SKIP: no accessible foreground input desktop; live Win32 cleanup unverified.`); `Balanced` matched `1.0.39A` bit-for-bit on unaffected glyphs; `MapDrawer.exe` PE `FileVersion=1.0.40.0`, SHA-256 `C621D841128C140C2E281677D95F76EEDE5FFEB29E17A87AF14F1C335E704130`.

## 1.0.39 — Loop Closure & Vertex Reliability

Live A/B testing of `1.0.38` showed similar overall quality between **Stable** and **Adaptive Fast**, with intermittent missing lower-left corners and distorted `O`/`D` strokes despite identical intended geometry. Release `1.0.39` preserves **Stable** unchanged, retires **Adaptive Fast** from the selectable menu (retaining it internally for regression checks), and introduces two isolated rendering-consistency experiments.

- **Stable** (`SamplingClosurePrecision`, default) preserves exact `1.0.38` Closure Precision behavior (`Mode 10`, `12 px / 6 ms` cruise, Glyph & Movement Precision, Active Vertex micro-retrace with up to `4 ms` surplus dwell trim, `B` closure protection, original geometry/direction/layout, `52 / 22 / 15 / 24 / 12 / 36 / 14 ms` transitions, `HoldCtrlThroughout=false`). INI `Version=39` migrates obsolete selections (including `1.0.38` `SamplingAdaptiveFast`) cleanly to **Stable**.
- **Experimental A — Loop Closure Precision** (`SamplingLoopClosurePrecision`) restricts changes strictly to vulnerable closed-loop geometry (`O`, `D`, `Q` loop, `0`):
  - **Root cause found**: `1.0.38` `profileVertexBudgets1038` only counted `21` non-sharp bevel vertices in `SkipDep`, overlooking `O`/`D`/`Q`/`0` pre-closure sharp corners (`cos < 0.48`). Across `39` test runs (`3` minimap sizes × `13` phrases), all `231` `O`/`D`/`Q`/`0` lower-left corners had `departureMs = 8 ms` deducted from corner dwell (`29 → 21 ms`), while `emitVelocityEnvelopeSegment()` set `applyEntryProtection = false` (because `isTerminalPostTurn` excluded `isLoopClosure`) and `departureMs = 0`, leaving `1,848 ms` of unmatched deductions. Additionally, on `24` compact instances (`<= 16.0 px` closing leg at `H = 21.2 px`), `isSeamOverlapEndpoint` misclassified the closing endpoint as a `15 ms` redundant seam instead of a `LoopClosure`.
  - **Targeted fix**: Audits eligibility on `O`/`D`/`Q`/`0` pre-closure corners (`nextLen >= 0.4 px`, non-duplicate rounded destination pixel), preserves minimum `16 ms` stationary dwell and `>= 4 ms` `1 px` micro-retrace room when prior dwell permits, transfers exact deducted dwell (`0–8 ms`) ONCE onto closure entry (`transferDeparture` + `runSchedule` `< 0.4 px` / duplicate-coordinate flush safety), restores `4.0 px` closure-entry shoulder protection, treats `O`/`D`/`Q`/`0` `LoopClosure` endpoints consistently as non-seams, and preserves `B` closure protection unchanged (`0` unmatched deductions across all `231` vertices).
- **Experimental B — Adaptive Vertex Motion** (`SamplingAdaptiveVertexMotion`) derives independently from **Stable**, keeps identical total effective per-vertex dwell, move duration, retrace distance/velocity, exact return coordinates, approach/departure protection, and endpoint retrace, and shifts up to `3 ms` from `postDwellMs` to `preDwellMs` on sharp Active Vertex corners (`exitCos < cornerCosThreshold` and `postDwellMs > 5 ms`) — e.g. `8/4/8 ms → 11/4/5 ms` — returning to exact vertex coordinates later while preserving a `>= 5 ms` post-return residence interval (`11/4/5 ms` selected over `minPost=6/cap=2` (`C50 79.84%`), `minPost=4/cap=4` (`4 ms` margin), and earlier-return sanity control (`worstCr 13.28 px`)).

Offline scheduled totals and multi-model (`Global33`/`Global38`/`Global40` 10-phase, `Stroke495`, `Elapsed46`, `Coalesce50`, `Displacement3`) metrics across `13` phrases (`DO U GET IT?`, `OOOOOO DDDDDD`, `OOOOOOOO`, `DDDDDDDD`, `QQQQQQ 000000`, `BDBDBDB`, `LLLLSSSS 55559999`, `LS59BDB UFEAGQ`, `STOP FEEDING MID`, `I HAVE A BIG DICK`, `UNDERSTAND`, `BUY BKB`, `QQQQQQQQ 00000000 DDDDDDDD`):

| Size | Profile | Total ms (M / D / T) | O/D/Q/0 LL<=2.5 (max) | O/D/Q/0 Clos (maxGap) | Corners / C50 | Cov / NormErr / Spread |
|---|---|---|---:|---:|---:|---|
| `145 × 145` | `Stable` | `77370` (+0, 33910/22646/20814) | 99.05% (4.28 px) | 94.12% (5.02 px) | 89.84% / 72.96% | 100.00% / 0.0138 / 0.65 |
| `145 × 145` | `Exp A` | `79050` (+1680, 34966/23270/20814) | **100.00% (2.49 px)** | **100.00% (0.50 px)** | 89.88% / 74.40% | 100.00% / **0.0133** / **0.61** |
| `145 × 145` | `Exp B` | `77370` (+0, 33910/22646/20814) | 98.59% (5.28 px) | 94.35% (5.02 px) | **89.92% / 77.12%** | 99.99% / 0.0140 / 0.65 |
| `217 × 218` | `Stable` | `79998` (+0, 35104/24080/20814) | 99.50% (5.11 px) | 99.62% (0.50 px) | 90.86% / 82.08% | 99.99% / 0.0090 / 0.70 |
| `217 × 218` | `Exp A` | `81090` (+1092, 36196/24080/20814) | **99.89% (3.47 px)** | 99.58% (0.50 px) | 90.84% / 82.40% | **100.00%** / **0.0087** / 0.76 |
| `217 × 218` | `Exp B` | `79998` (+0, 35104/24080/20814) | 99.54% (5.11 px) | 99.62% (0.50 px) | **90.87% / 84.64%** | 99.99% / **0.0089** / 0.70 |
| `290 × 290` | `Stable` | `81077` (+0, 36217/24046/20814) | 99.31% (5.26 px) | 100.00% (0.50 px) | 89.71% / 86.24% | 99.97% / 0.0080 / 0.79 |
| `290 × 290` | `Exp A` | `82076` (+999, 37280/23982/20814) | **99.73% (3.44 px)** | **100.00% (0.50 px)** | 89.73% / 86.72% | **99.98%** / **0.0076** / 0.86 |
| `290 × 290` | `Exp B` | `81077` (+0, 36217/24046/20814) | 99.43% (5.26 px) | 100.00% (0.50 px) | **89.88% / 90.72%** | **99.98%** / 0.0080 / 0.79 |

- **Worst-case & regression notes**:
  - `Exp A` adds `+7` to `+48 ms` on mixed phrases (`217 × 218 px`), `+14 ms` per `O`/`D`/`Q`/`0` glyph at medium/large scale, and `+816 ms` on the `24`-glyph compact `QQQQQQQQ 00000000 DDDDDDDD` (`H = 21.2 px`) run where `15 ms` seam stubs are replaced by full `LoopClosure` protection; `0.50 px` closure gap reaches `100%` on `145 × 145` & `290 × 290` (`99.58%` within `2.5 px` end radius vs `99.62%` on `217 × 218`, `maxGap=0.50 px`), and non-`O`/`D`/`Q`/`0` phrases + `'B'` strokes are bit-for-bit identical to `Stable`.
  - `Exp B` preserves exact `0 ms` duration difference (`+0`) and lifts `Coalesce50` corner hits by `+2.56` to `+4.48 pp` across all three sizes (`DDDDDDDD` `+50 pp` at `145 × 145`, `STOP FEEDING MID` `+18.5 pp` at `217 × 218`, `QQQQQQQQ 00000000 DDDDDDDD` `+28.6 pp` at `290 × 290`), while one single-phase non-periodic `Elapsed46` case (`145 × 145 OOOOOOOO`) showed `5.28 px` vs `4.28 px` `worstLL`.
  - Synthetic sampling metrics indicate geometric trends only and are not proof of Dota 2 live rendering behavior.
- **Verification**: Compiled comparison against `5e3aab9` (`v1.0.38`) matched **52/52** Stable drawing plans, estimates, and scheduled Win32 `INPUT` streams bit-for-bit (`FC: no differences encountered`); `mapdrawer_tests.exe` printed `ALL UNIT TESTS PASSED.` (`SKIP: no accessible foreground input desktop; live Win32 cleanup unverified.`); Release `ctest` (`6/6`) passed with zero warnings under `/W4 /WX`.

## 1.0.38 — Unified Vertex Budget & Engine Consolidation

Live A/B testing of `1.0.37` confirmed that **Stable** remains the most reliable baseline, **Resolution Adaptive** delivered comparable quality at the tested minimap size (retained for cross-resolution validation), **Cost-Aware Layout** offered limited live speed gain (deferred), and **Fast Stroke Start 21** passed initial live checks on `I`, `H`, `E`, and `F`. Release `1.0.38` consolidates **Resolution Adaptive** and **Fast Stroke Start 21** into **Adaptive Fast** and reports empirical per-vertex budget profiling on **Stable**.

- **Stable** (`SamplingClosurePrecision`, default) preserves exact `1.0.37` Closure Precision behavior (`Mode 10`, `12 px / 6 ms` cruise, Glyph & Movement Precision, Active Vertex micro-retrace with up to `4 ms` surplus dwell trim, `B` closure protection, original geometry and layout, `52 / 22 / 15 / 24 / 12 / 36 / 14 ms` transitions, `HoldCtrlThroughout=false`). INI `Version=38` migrates obsolete `1.0.37` selections (`SamplingResolutionAdaptive`, `SamplingCostAwareLayout`, `SamplingFastStrokeStart21`) cleanly to **Stable** while retaining them internally for regression tests.
- **Experimental A — Adaptive Fast** (`SamplingAdaptiveFast`) combines **Resolution Adaptive** (`resolutionAdaptive=true`) with **Fast Stroke Start 21** (`postPressSettleMs=21`, leaving every other algorithm and transition parameter unchanged). At the `217 × 218 px` reference minimap size, it matches Stable identically in move (`19689 ms`) and dwell (`13168 ms`) while saving exact `3 ms` per stroke in transitions (`-399 ms` across `9` phrases); at `145 × 145 px` and `290 × 290 px`, it preserves Resolution Adaptive's spatial scaling and `100.0%` coverage alongside `-3 ms/stroke` transition savings.
- **Unified Vertex Budget Investigation (Skipped by Stop Condition)**: Direct profiling of `Stable`'s scheduled event stream across `27` runs (`141,985 ms`: `558` corners, `348` bevels, `399` endpoints) measured `23,034 ms` (`16.2%`) near-vertex approach/pre-split, `24,972 ms` (`17.6%`) stationary vertex dwell, `6,615 ms` (`4.7%`) micro-retrace/return moves, `6,684 ms` (`4.7%`) departure extension, and `43,707 ms` (`30.8%`) stroke transitions. Confirmed accounting leaks were negligible: `50` vertices clipped by `minDw` added `+190 ms` uncompensated departure hold (`7.0 ms/phrase`, `0.13%`), partially offset by `21` terminal non-post-turn vertices where `-113 ms` dwell trim had no departure match (`+77 ms` / `2.9 ms/phrase` net across `27` runs), and `0` duplicate rounded-coordinate pre-split waits. Endpoint overruns above `endBudgetMs=56` (`+1,646 ms` across `174` endpoints) come from intentional `gpTarget`/`B`-closure retrace steps and post-return holds protecting short strokes. Per the brief's stop condition, no new vertex scheduler was added.

Offline scheduled milliseconds: **Stable / AdFast (delta vs Stable)**.

| Input | 145 × 145 px | 217 × 218 px | 290 × 290 px |
|---|---:|---:|---:|
| `LS59BDB UFEAGQ` | 7006 / 6838 (−168) | 7128 / 7077 (−51) | 7251 / 7552 (+301) |
| `BDBDBDB` | 4730 / 5079 (+349) | 4843 / 4822 (−21) | 5078 / 5502 (+424) |
| `IIIIHHHH` | 3280 / 3153 (−127) | 3348 / 3300 (−48) | 3476 / 3412 (−64) |
| `EEEEFFFF` | 4244 / 4040 (−204) | 4192 / 4144 (−48) | 4284 / 4340 (+56) |
| `BUY BKB` | 3638 / 3870 (+232) | 3965 / 3941 (−24) | 3971 / 4050 (+79) |
| `STOP FEEDING MID` | 6228 / 5973 (−255) | 6396 / 6342 (−54) | 6447 / 6707 (+260) |
| `I HAVE A BIG DICK` | 5707 / 5621 (−86) | 5968 / 5911 (−57) | 5880 / 6101 (+221) |
| `UNDERSTAND` | 4786 / 4810 (+24) | 4997 / 4955 (−42) | 4932 / 5225 (+293) |
| `LS59LS59 UFEAGQ` | 6863 / 6522 (−341) | 6589 / 6535 (−54) | 6758 / 6991 (+233) |
| **Total (9 phrases)** | **46482 / 45906 (−576)** | **47426 / 47027 (−399)** | **48077 / 49880 (+1803)** |

- **Adaptive Fast quality & stress checks**: `0` synthetic unintended connectors (`conn=0/0/0`) across `Nominal`, `Delayed24`, and `Polled`; `100.0%` modeled coverage on `145 × 145 px` and `290 × 290 px`; `B` spine/bowl closure `<= 2.30 px` at `<= 218 px` (`<= 2.52 px` at `290 × 290 px`); synthetic `LeftDown22` start offset bounded at `2.02–2.59 px` (matching `21 ms` fast-start behavior).
- **Verification**: Direct comparison against compiled `6ecf603` (`v1.0.37`) matched **44/44** Stable plans, estimates, and scheduled event streams bit-for-bit; `mapdrawer_tests.exe` passed (`ALL UNIT TESTS PASSED.`, with live Win32 foreground canvas test skipped in headless desktop context); Release `ctest` (`6/6` suites) and `MapDrawer.exe` PE/SHA-256 checks passed.

## 1.0.37 — Resolution Adaptation & Layout Efficiency

Live A/B follow-up testing in Dota 2 confirmed that **Stable** (`SamplingClosurePrecision`) remains the highest-quality baseline. The three 1.0.36 experiments (**Bevel Precision V2**, `'9'` **Stroke Direction**, and `18 ms` **Fast Stroke Start**) are retired from the selectable UI while preserved internally for regression testing. Release `1.0.37` shifts focus to minimap resolution independence, cost-aware layout selection, and a conservative intermediate stroke-start experiment.

- **Stable** (`SamplingClosurePrecision`, default) preserves exact 1.0.36 Closure Precision behavior (`Mode 10`, `12 px / 6 ms` cruise, Glyph & Movement Precision, Active Vertex micro-retrace with up to `4 ms` surplus dwell trim, `B` closure protection, original glyph geometry and stroke order, `52 / 22 / 15 / 24 / 12 / 36 / 14 ms` transitions, `HoldCtrlThroughout=false`). INI `Version=37` migrates obsolete selections (including 1.0.36 `SamplingBevelPrecisionV2`, `SamplingStrokeDirection`, and `SamplingFastStrokeStart`) cleanly to **Stable**.
- **Experimental A — Resolution Adaptive** (`SamplingResolutionAdaptive`) derives from Stable and normalizes spatial scheduling relative to the `217 × 218 px` calibrated reference (`±3%` snap to `1.0`, clamped `[0.55, 1.85]`). It blends minimap area scale with glyph scale on larger minimaps so long segments in large glyphs receive proper precision protection while keeping pixel-level vertex settling (`anchorOffsetPx`, `nearVertexPx`, core zones) tight and scaling cruise step downward only on smaller minimaps (never exceeding `2,000 px/s`, `>= 1.8 px` quantization floors, unchanged millisecond protection budgets). Preserves exact `217 × 218 px` schedules and lifts `290 × 290 px` / `280 × 220 px` coverage to `100.0%` while cutting `145 × 145 px` normalized geometric error across phrases.
- **Experimental B — Cost-Aware Layout** (`SamplingCostAwareLayout`) evaluates up to `5` bounded layout candidates inside `planDrawing()` (base, packed multi-line without forced 1-word stacking, unsplit whole-word layout, and conservative height trims `50` / `46 px` only for oversized `>= 52 px` glyphs while guarding `B/D/S/5/9` density and `145 × 145 px` compact glyphs) using `estimateExecution(..., Stable)`. A candidate replaces the baseline only when savings meet `>= 90 ms` (or `>= 45 ms` when eliminating a word split). Both the live input preview and execution invoke the exact same layout path (`0.073 ms/phrase` average planning overhead across `44` calls).
- **Experimental C — Fast Stroke Start 21** (`SamplingFastStrokeStart21`) derives directly from Stable, changing only `PostPressSettleMs: 24 → 21 ms` to save `3 ms` per stroke (`-21` to `-57 ms` per message across the corpus, `-429 ms` across `11` phrases) while keeping `-3 ms` intermediate timing for private-lobby validation.

Offline scheduled milliseconds across `11` phrases: **Stable (A_Res / B_Cost / C_F21 delta)**.

| Input | 217 × 218 px | 145 × 145 px | 290 × 290 px |
|---|---:|---:|---:|
| `BUY BKB` | 3965 (0 / −201 / −24) | 3638 (+256 / 0 / −24) | 3971 (+103 / −208 / −24) |
| `FEEDER` | 3444 (0 / 0 / −33) | 3393 (−82 / 0 / −33) | 3459 (+246 / 0 / −33) |
| `UNDERSTAND` | 4997 (0 / −104 / −42) | 4786 (+66 / 0 / −42) | 4932 (+335 / −106 / −42) |
| `STOP FEEDING MID` | 6396 (0 / 0 / −54) | 6228 (−201 / 0 / −54) | 6447 (+314 / 0 / −54) |
| `I HAVE A BIG DICK` | 5968 (0 / 0 / −57) | 5707 (−29 / 0 / −57) | 5880 (+278 / 0 / −57) |
| `LS59LS59 UFEAGQ` | 6589 (0 / 0 / −54) | 6863 (−287 / 0 / −54) | 6758 (+287 / −96 / −54) |
| `BDBDBDB` | 4843 (0 / 0 / −21) | 4730 (+370 / 0 / −21) | 5078 (+445 / −215 / −21) |
| `99999999` | 3888 (0 / 0 / −24) | 3968 (+160 / 0 / −24) | 4064 (+208 / 0 / −24) |
| `IIIIHHHH` | 3348 (0 / 0 / −48) | 3280 (−79 / 0 / −48) | 3476 (−16 / −108 / −48) |
| `UUUULLLL` | 2568 (0 / 0 / −24) | 2576 (+52 / 0 / −24) | 2660 (+84 / 0 / −24) |
| `EEEEFFFF` | 4192 (0 / 0 / −48) | 4244 (−156 / 0 / −48) | 4284 (+104 / 0 / −48) |
| **Total (11 phrases)** | **50198** (**0** / **−305** / **−429**) | **49413** (**+70** / **0** / **−429**) | **51009** (**+2388** / **−733** / **−429**) |

- **Resolution Adaptive highlights**: Exact bit-for-bit `217 × 218 px` match with Stable; `145 × 145 px` normalized geometric error improved across compact phrases (e.g., `BDBDBDB 0.0209 → 0.0132`, `BUY BKB 0.0141 → 0.0105`, `FEEDER 0.0144 → 0.0103`); `290 × 290 px` coverage rose to `100.0%` across all `11` phrases (lifting `FEEDER` `97.6%`, `STOP FEEDING MID` `98.8%`, `I HAVE A BIG DICK` `99.3%`, `BDBDBDB` `96.6%`) and reduced `BUY BKB` tip miss from `3.26` to `2.24 px`, with zero synthetic connectors under `Nominal`, `Delayed24`, and `Polled`.
- **Cost-Aware Layout highlights**: Saves `-305 ms` on `217 × 218 px`, `-733 ms` on `290 × 290 px`, and `-600 ms` on `280 × 220 px` without regressions on any tested phrase; avoids naive shrink slowdowns on `217 × 218 px IIIIHHHH` and `145 × 145 px` compact glyphs, and keeps `290 × 290 px UNDERSTAND` intact on `1` line (`29.0 × 42.0 px`, `-106 ms`) instead of splitting `UNDER / STAND`.
- **Fast Stroke Start 21 (`LeftDown22`)**: Preserves `48 ms` stroke gaps (`0` synthetic unintended connectors); worst synthetic `LeftDown22` start offset stayed bounded at `1.62–2.52 px` across the four minimap sizes.
- **Verification**: Direct comparison against compiled `fecb7c5` (`v1.0.36`) matched **44/44** Stable plans, estimates, and full scheduled event streams bit-for-bit; `mapdrawer_tests.exe` printed `ALL UNIT TESTS PASSED.` (the live Win32 foreground canvas check skipped acquiring an accessible foreground input desktop in this headless session; `1.0.35` previously verified Win32 cleanup/restoration); and all `6/6` Release CTest suites (`unit_tests`, `sampling_lab_tests`, `lab_visual_fixture`, `lab_sampling_fixture`, `replay_zip_fixture`, `sampling_session_archive`) passed with zero build warnings.

## 1.0.36 — Closure Stabilization & Stroke Direction Optimization

In the user's live 1.0.35 testing, **A — Closure Precision** delivered the best overall glyph quality and was approved for promotion. **B — Bevel Precision** produced inconsistent `D` bevel results, while **C — Fast Stroke Start** showed promising speed savings pending further live validation. HoldCtrl (`22`/`30 ms`) and Forced LOD remain retired.

- **Stable** (`SamplingClosurePrecision`, default) promotes 1.0.35 Experiment A unchanged: Mode 10 (`12 px / 6 ms` cruise, `10.8 px` classification reference), Movement & Glyph Precision (`Q`/`1`), Active Vertex micro-retrace with up to `4 ms` surplus dwell trim, `B` spine-join and terminal closure protection, original glyph geometry, `HoldCtrlThroughout=false`, and `52 / 22 / 15 / 24 / 12 / 36 / 14 ms` transitions (`48 ms` release-to-move, `37 ms` move-to-press). INI `Version=36` migrates obsolete selections (including 1.0.35 `SamplingActiveVertexFast`, `SamplingBevelPrecision`, and old `SamplingFastStrokeStart`) to **Stable** without altering calibration.
- **Experimental A — Bevel Precision V2** (`SamplingBevelPrecisionV2`) derives from the new Stable and fixes the 1.0.35 envelope ordering weakness on targeted `B`/`D` bevel segments only: finalizes entry/exit protection zones before cruise classification, resolves genuine overlaps without shrinking protection to `55%`, keeps closely spaced bevel/corner turns (`remainingCruisePx < baselineCruisePx` or `< 14 px` between significant turns) out of high-speed cruise, and suppresses extra `-4 ms` bevel dwell cuts while preserving Closure Precision and unrelated glyphs identically.
- **Experimental B — Stroke Direction** (`SamplingStrokeDirection`) derives from Stable, propagates stroke-direction selection consistently across preview and execution (`planDrawing`), and restricts traversal evaluation to `{L, U, S, 5, 9, C, G}` (`B`, `D`, and closed seam glyphs excluded). Offline multi-model evaluation (`Coalesce50`, `Elapsed46`, `Displacement3`) selected **only `'9'`** for reversal: ending `'9'` perpendicularly onto its right vertical stem (`LoopClosure` at `(0.64, 0.48)`, guarded so it does not misclassify as a redundant seam) cuts `99999999` duration by `240–256 ms`, lowers normalized error, and reduces worst open-tip distance from `2.39` to `0.37–0.47 px`. Original forward traversal is retained for `U`, `S`, `C` (`+0 ms` symmetric), `5` (`+0 ms`, higher compact error), `G` (`+72 ms` compact, exposes inner crossbar at stroke start), and `L` (`Elapsed46` corner retention drops to `0%` / `4.68 px` at `24–28 px` foot lengths and `+64 ms` slower on compact `LLLLLLLL UUUUUUUU`).
- **Experimental C — Fast Stroke Start** (`SamplingFastStrokeStart`) rebases onto the new Stable (`closurePrecision=true`), changing only `PostPressSettleMs: 24 → 18 ms` and saving `6 ms` per stroke cleanly in transitions.

Offline scheduled milliseconds across the 1.0.36 benchmark matrix: **Stable (A_Bev2 / B_Dir / C_Fast delta)**.

| Input | 217 × 218 px | 145 × 145 px |
|---|---:|---:|
| `BDBDBDB` | 4843 (+40 / 0 / −42) | 4730 (+293 / 0 / −42) |
| `BBBBBB DDDD` | 7076 (+376 / 0 / −60) | 6578 (0 / 0 / −60) |
| `BBBBBBBB DDDDDDDD` | 10404 (+892 / 0 / −96) | 9956 (+28 / 0 / −96) |
| `LLLLLLLL UUUUUUUU` | 5120 (0 / 0 / −96) | 5112 (0 / 0 / −96) |
| `SSSSSSSS 55559999` | 7960 (0 / −120 / −96) | 8088 (0 / −68 / −96) |
| `IIIIIIII HHHHHHHH` | 6776 (0 / 0 / −192) | 6648 (0 / 0 / −192) |
| `LS59LS59 UFEAGQ` | 6589 (0 / −60 / −108) | 6863 (0 / −50 / −108) |
| `STOP FEEDING MID` | 6396 (−4 / 0 / −108) | 6228 (0 / 0 / −108) |
| `I HAVE A BIG DICK` | 5968 (+116 / 0 / −114) | 5707 (+12 / 0 / −114) |
| `UNDERSTAND` | 4997 (+104 / 0 / −84) | 4786 (+38 / 0 / −84) |
| `BUY BKB` | 3965 (+43 / 0 / −48) | 3638 (+207 / 0 / −48) |

- **B closure & D bevel fidelity**: Lightweight junction checks confirm both `B` spine-join (`<= 2.49 px`) and bottom-bowl return closure (`<= 2.50 px` at vertex `11`, `0.08–0.46 px` crossbar gap, `<= 2.55 px` endpoint) across Stable and A_Bev2. On `217 × 218 px`, `A_Bev2` cuts worst `D` bevel miss across `BDBDBDB` (`3.15 → 2.41 px`), `BBBBBBBB DDDDDDDD` (`3.36 → 2.45 px`), `I HAVE A BIG DICK` (`3.89 → 2.75 px`), and `UNDERSTAND` (`4.14 → 2.66 px`); at `145 × 145 px`, `UNDERSTAND` retains a `3.44 px` `Elapsed46` sample miss shared with Stable and 1.0.35 V1.
- **Fast Stroke Start risk (`LeftDown22`)**: Zero synthetic unintended connectors under nominal, `Delayed24`, and `Polled` models (`>= 48 ms` release-to-move gap), but delaying `LEFTDOWN` by `22 ms` raises worst start truncation on `IIIIIIII HHHHHHHH` from `0.44` to `2.14 px` (`217×218`) and `0.66` to `2.52 px` (`145×145`), and up to `2.54 px` across the matrix. Validate short strokes (`I`, `H`, `U`, `L`) carefully in a private lobby.
- **Verification**: Stable matched all 1.0.35 Experiment A `217 × 218 px` baseline durations identically (`7076`, `10404`, `6396`, `5968`, `4997`, `3965 ms`); unrelated glyphs remained schedule-identical under A_Bev2 and B_Dir; `mapdrawer_tests.exe` passed (`ALL UNIT TESTS PASSED.`), and `ctest` passed `6/6` Release suites (the Win32 foreground canvas check skipped acquiring foreground desktop in this headless run; 1.0.35 previously verified Win32 cleanup/restoration).

## 1.0.35 — Closure, Bevel & Stroke Start Optimization

In the user's live 1.0.34 tests, Stable drew well and Active Vertex Fast retained good visual quality. Transition 30 caused unintended diagonal connectors; Forced LOD made `B` and `D` too angular. Neither remains selectable. Occasional `B` bowl gaps and distorted `D` bevels remain.

- **Stable** (`SamplingActiveVertexFast`, default) is exactly 1.0.34 Experiment B: Mode 10, `12 px / 6 ms` cruise, original glyph geometry, interior micro-retrace with up to `4 ms` less surplus dwell at eligible vertices, and `48 / 37 / 24 ms` release-to-move, subsequent move-to-press, and post-press intervals. Ctrl is released between strokes. INI `Version=35` retains Active Vertex Fast and migrates obsolete selections, including the old Stable preset, without changing calibration or unrelated settings.
- **A — Closure Precision** (`SamplingClosurePrecision`) targets the `B` bowl join and terminal overlap, leaving interior bevel timing unchanged. Existing seam classification is a possible contributor to bowl gaps, not a confirmed cause.
- **B — Bevel Precision** (`SamplingBevelPrecision`) targets dense consecutive bevels in `B` and `D`, preserving geometry, seams, and endpoint handling.
- **C — Fast Stroke Start** (`SamplingFastStrokeStart`) reduces only `PostPressSettleMs` from `24` to `18 ms`. This saves `6 ms` of scheduled time per stroke, but acceptance depends on live start-segment fidelity and connector checks.

Offline scheduled milliseconds: **Stable (A / B / C delta)**. Positive deltas take longer; negative deltas save time.

| Input | 217 × 218 px | 145 × 145 px |
|---|---:|---:|
| `BBBBBB DDDD` | 6824 (+252 / +112 / −60) | 6374 (+204 / 0 / −60) |
| `BBBBBBBB DDDDDDDD` | 10076 (+328 / +228 / −96) | 9692 (+264 / −4 / −96) |
| `IIIIIIII` | 1776 (0 / 0 / −48) | 1688 (0 / 0 / −48) |
| `HHHHHHHH` | 5112 (0 / 0 / −144) | 4864 (0 / 0 / −144) |
| `UUUUUUUU` | 3056 (0 / 0 / −48) | 2848 (0 / 0 / −48) |
| `EEEEEEEE FFFFFFFF` | 8400 (0 / 0 / −192) | 8552 (0 / 0 / −192) |
| `LS59LS59 UFEAGQ` | 6589 (0 / 0 / −108) | 6863 (0 / 0 / −108) |
| `STOP FEEDING MID` | 6396 (0 / −4 / −108) | 6228 (0 / 0 / −108) |
| `I HAVE A BIG DICK` | 5934 (+34 / +14 / −114) | 5673 (+34 / −1 / −114) |
| `UNDERSTAND` | 4997 (0 / +28 / −84) | 4786 (0 / +14 / −84) |
| `BUY BKB` | 3866 (+99 / +43 / −48) | 3515 (+123 / +42 / −48) |

- **A:** Added 36 terminal retrace-and-return pairs across both sizes (one per targeted `B`). The worst modeled `B` final-closure miss fell from `9.91` to `2.55 px` across three sampling models; 13 of 24 comparisons improved, one worsened, and the initial join metric was unchanged. Dense medium B/D added `112 ms` movement and `216 ms` dwell, with no transition change.
- **B:** Kept original `B`/`D` vertices and seam timing; widened approach/departure precision zones for selected bevels and reused stationary time for movement. Dense medium B/D added `606 ms` movement and saved `378 ms` dwell; compact added `350 ms` movement and saved `354 ms` dwell. Worst nominal `D` bevel miss fell from `4.14` to `3.44 px`, but 4 of 30 comparisons worsened. Nominal segment coverage was `95.56–100%` for Stable/C, `99.22–100%` for A, and `100%` for B.
- **C:** Saved `48–192 ms` per message, entirely in transitions. Nominal start error matched Stable (`0.32–0.69 px` worst per case). Delaying `LEFTDOWN` alone by `22 ms` raised it to `1.73–2.54 px`, including `2.06–2.22 px` for the short `I` strokes. The full-stream models counted no unintended connectors in any profile; that same kind of synthetic pass did not predict Transition 30's live failure.
- **Verification:** All 22 Stable plan and complete schedule fingerprints matched 1.0.34 Active Vertex Fast (`27da75e`); geometry and stroke counts matched across all profiles. All six Release CTest suites passed, including the foreground Win32 canvas. Normal completion and cancellation with restoration enabled returned within `±1 px` immediately. Focus loss released Ctrl/LMB without moving the cursor back, matching production's abort policy. The earlier out-of-tolerance restoration failure did not recur; its cause remains unconfirmed.

All three experiments derive independently from Stable and have not been live-validated. Use a [controlled private lobby](README.md#private-lobby-ab-testing) for A/B comparisons; offline sampling results do not establish how Dota 2 renders strokes.

## 1.0.34 — Active Vertex & Speed Optimization

In the user's live 1.0.33 tests, the production control drew well and HoldCtrl Safe rendered well at `37 ms` move-to-press but was no faster. HoldCtrl Fast at `22 ms` caused severe unintended connectors and was rejected. Active Vertex improved rendering across repeated tests, especially `L`, `S`, `5`, and `9`. Adaptive Glyph was inconclusive because the tested sizes likely did not trigger simplification.

- **Stable** (`SamplingActiveVertex`, default) promotes 1.0.33 Active Vertex unchanged: Mode 10, `12 px / 6 ms` cruise (`2,000 px/s`), existing corner and endpoint protection, original glyph geometry, interior micro-retrace, and `48 / 37 / 24 ms` inter-stroke intervals. INI `Version=34` migrates obsolete selections to Stable without changing calibration or unrelated settings.
- **A — Transition 30** (`SamplingTransition30`) holds Ctrl across strokes and uses `48 / 30 / 24 ms` release-to-move, subsequent move-to-press, and post-press intervals. This saves `7 ms` per inter-stroke gap without changing first-stroke or final cleanup timing.
- **B — Active Vertex Fast** (`SamplingActiveVertexFast`) trims up to `4 ms` per eligible vertex, only from surplus stationary dwell after a complete interior micro-retrace and return. It preserves minimum dwell, movement timing, endpoint protection, and inter-stroke timing; vertices without retrace are unchanged.
- **C — Forced LOD** (`SamplingForcedLod`) uses the simplified `B` and `D` paths at all sizes (`13 → 11` and `8 → 7` vertices). Other glyphs, layout, stroke counts, closures, seam overlap, and timing rules are unchanged.

Scheduled time in milliseconds: **Stable / A / B / C**. These are offline estimates, not in-game measurements.

| Input | 217 × 218 px | 145 × 145 px |
|---|---:|---:|
| `LLLLLLLL SSSSSSSS` | 6312 / 6207 / 6272 / 6312 | 6320 / 6215 / 6284 / 6320 |
| `55555555 99999999` | 7760 / 7655 / 7696 / 7760 | 8304 / 8199 / 8240 / 8304 |
| `BBBBBB DDDD` | 6850 / 6787 / 6824 / 6812 | 6424 / 6361 / 6374 / 6574 |
| `BBBBBBBB DDDDDDDD` | 10120 / 10015 / 10076 / 9712 | 9784 / 9679 / 9692 / 9624 |
| `LS59LS59 UFEAGQ` | 6629 / 6510 / 6589 / 6629 | 6902 / 6783 / 6863 / 6902 |
| `STOP FEEDING MID` | 6432 / 6313 / 6396 / 6374 | 6263 / 6144 / 6228 / 6275 |
| `I HAVE A BIG DICK` | 5958 / 5832 / 5934 / 5881 | 5699 / 5573 / 5673 / 5638 |
| `UNDERSTAND` | 5027 / 4936 / 4997 / 4929 | 4807 / 4716 / 4786 / 4771 |
| `BUY BKB` | 3880 / 3831 / 3866 / 3688 | 3524 / 3475 / 3515 / 3488 |

- **A:** Saved `49–126 ms`, all transition time, with identical stroke fidelity metrics. All profiles had zero unintended connectors across the nominal, 24 ms cursor-delay, and polled models. The delayed-model maximum off-path distance was `0.69 px` across profiles.
- **B:** Saved `9–92 ms`, all stationary dwell, with the same `568` retraces as Stable across 18 cases. Coverage was unchanged in all three stroke models. Normalized error worsened in 5/18 Coalesce50 cases and 4/18 Elapsed46 cases; Displacement3 was unchanged.
- **C:** The medium dense B/D case saved `408 ms` (`304 ms` movement, `104 ms` dwell, unchanged transitions), with `168 → 144` vertices and `36 → 54` retraces. Compact `BBBBBB DDDD` and `STOP FEEDING MID` took `150 ms` and `12 ms` longer. Execution coverage against the selected paths was `94.87–100%`; the largest measured original-to-simplified shape deviation was `5.23 px` (bidirectional vertex-to-path distance). Shape changes are not counted as execution misses.
- **Verification:** All 18 Stable plans and complete event streams matched 1.0.33 Active Vertex (`ccfdc63`). Windows x64 Release and all six CTest suites passed. The initial foreground Win32 run completed Transition 30 and released Ctrl/LMB after both completion and cancellation, but an immediate cursor-position check failed. The final pass did not acquire foreground, so live cursor restoration was not reverified. `mapdrawer_tests.exe` reports per-case movement, dwell, transition time, retraces, vertices, normalized error, coverage, and connectors.

The experiments do not stack. Live testing was pending at release; subsequent results are recorded under 1.0.35.

## 1.0.33 — Engine Optimization

- The production default (`SamplingGlyphPrecision`) retains the 1.0.32 drawing plans and Mode 10 schedules. Obsolete selections return to that default without changing calibration; Precision Efficiency math and diagnostics remain available internally.
- **A — HoldCtrl Safe** keeps Ctrl pressed across strokes with identical mouse-event timing. **B — HoldCtrl Fast** saves `15 ms` per inter-stroke transition, reducing move-to-press from `37` to `22 ms` while retaining `48 ms` release-to-move isolation.
- **C — Active Vertex** trades spare dwell at significant corners for a `1–2 px` on-path retrace and return at the existing corner pace. Minimum dwell and total protection time are unchanged. **D — Adaptive Glyph** simplifies only `B` and `D` at rendered sizes up to `21 × 34 px`, preserving stroke count, layout, closures, and the `D` seam overlap. Each experiment is independently selectable.

Scheduled totals in seconds, shown as **Production control → HoldCtrl Fast**. A and C match the control totals in all 16 cases. D matches except on the two compact cases below.

| Input | 217 × 218 px | 145 × 145 px |
|---|---:|---:|
| `LS59LS59 UFEAGQ` | 6.629 → 6.374 | 6.902 → 6.647 |
| `LLLLLLLL UUUUUUUU` | 5.144 → 4.919 | 5.136 → 4.911 |
| `SSSSSSSSS 999999999` | 9.179 → 8.924 | 9.170 → 8.915 |
| `BBBBBBBB DDDDDDDD` | 10.120 → 9.895 | 9.784 → 9.559 |
| `STOP FEEDING MID` | 6.432 → 6.177 | 6.263 → 6.008 |
| `I HAVE A BIG DICK` | 5.958 → 5.688 | 5.699 → 5.429 |
| `UNDERSTAND` | 5.027 → 4.832 | 4.807 → 4.612 |
| `BUY BKB` | 3.880 → 3.775 | 3.524 → 3.419 |

- **A — Safe:** Same mouse schedule as the production control; zero synthetic connectors in all three full-stream scenarios.
- **B — Fast:** Saved `105–270 ms`, all transition time. No nominal or polled connectors, but the `24 ms` cursor-delay stress model counted `167` off-path segments across 16 cases (worst `17.26 px`); the production control and the other experiments counted zero.
- **C — Active Vertex:** Shifted `36–268 ms` from dwell to movement, without changing total time or geometry. Elapsed46 normalized error improved in 12/16 cases and tied in four, but segment coverage fell in one case. Coalesce50 error was mixed; Displacement3 tied.
- **D — Adaptive Glyph:** At `145 × 145 px`, `BBBBBBBB DDDDDDDD` saved `160 ms` (`72 ms` movement + `88 ms` dwell), with `168 → 144` vertices and 16 strokes. Coverage against the original geometry fell to `97.15–99.56%` in the three models. Compact `STOP FEEDING MID` took `12 ms` longer despite removing two vertices.
- **Verification at release:** Windows x64 Release and all six CTest suites passed. All 16 production schedule fingerprints matched `d0588a3`. Win32 canvas completion and mid-stroke cancellation released Ctrl/LMB. `mapdrawer_tests.exe` printed the full duration, geometry and sampling breakdown. Live Dota 2 and remote-desktop validation were outstanding at release; subsequent live Dota 2 results are recorded under 1.0.34.

## 1.0.32 — Precision Efficiency

- **Preserved 1.0.31 Production Profile & Config Migration (`Version=32`)**: The production default (`SamplingGlyphPrecision`) remains bit-for-bit identical to `1.0.31` on drawing plans and scheduled events (`STOP FEEDING MID` `6,432 ms`, `I HAVE A BIG DICK` `5,958 ms`, `UNDERSTAND` `5,027 ms`, `BUY BKB` `3,880 ms`, `LS59LS59 UFEAGQ` `6,629 ms`). The tray exposes the default and **Experimental — Precision Efficiency** (`SamplingPrecisionEfficiency`); prior stored profiles (`Version <= 31`, including `SamplingScaleAwarePrecision`) migrate to the default, while `SamplingScaleAwarePrecision` remains an internal regression control.
- **Scale & Retrace Correctness + Coverage Diagnostics (`3A` / `3B` / `3C`)**:
  - *Normalized font-space length (`3A`)*: Fixed `classifySegmentScaleContext()` for `PrecisionEfficiency` to compute `ctx.relLen = std::hypot(dx / glyphWidthScalePx, dy / glyphHeightPx)` while retaining invalid-scale guards (`glyphWidthScalePx > 1.0 && glyphHeightPx > 1.0`). Verified zero regression on diagonal glyphs `A, K, Q, R, X, Y` at both Medium and Compact scales (`0` unintended connectors, `100.0%` Medium coverage).
  - *Retrace minimum cleanup (`3B`)*: Removed the ineffective `std::min(timing.endRetraceMinSegPx, 8.0)` override in `finishSamplingAwareBoundary()` for `PrecisionEfficiency` (`endRetraceMinSegPx = 4.5`).
  - *Multi-sample segment coverage (`3C`)*: Extended `evaluateHypothesis()` / `HypothesisMetrics` in `tests/unit_tests.cpp` with `25%, 50%, 75%` interior segment coverage (`segmentCoveragePct`), segment-length-weighted `missingLengthPct`, and `normGeoError` while preserving existing `segmentMisses` and historical sampling models.
- **Targeted Movement Efficiency (`PrecisionEfficiency` only, `src/input_engine.cpp`)**:
  - Audited `emitVelocityEnvelopeSegment()`: measured `0` collinear (`cos >= 0.90`) junctions across the 7 core live phrases (`37` shallow `0.65..0.90`, `232` `< 0.65`), so 1-segment boundary lookahead was skipped as unjustified complexity.
  - Prevented `rem <= stepPx * 1.35` from overriding shoulder-clamped `clampStep` transitions; replaced core-velocity (`stepPx <= max(4.2, exitCorePx)`) double-splits near anchored corners/endpoints with direct landing onto the `1.6 px` pre-arrival anchor; guarded `rem <= stepPx * 1.35` splits that would strand `halfRem > 2.3 px` into a third anchor hop; applied proportional cruise wait on non-anchored half-steps; and skipped rounded-duplicate interior samples (`preX == lastSentX && preY == lastSentY`) without altering pre-arrival split accounting, corner/departure protection, `3 px` endpoint retrace, precision velocities, `2,000 px/s` max cruise, or `52/22/15/24/12/36/14 ms` transitions.
  - **Isolated effect vs Section 4**: Section `3A+3B` math/retrace fixes alone kept exact timing equivalence to `1.0.31 Scale-Aware` on the `217×218` core phrases (`43,637 ms`) and `A, K, Q, R, X, Y` sets (`26,640 ms` Medium, `25,992 ms` Compact `145×145`, `77,898 ms` Compact `24c`); Section 4 movement optimizations drove all duration and small-hop reductions (`<1.5 px` core hops `312 -> 248`) while preserving `end25Pct = 100.0%` on core phrases.

| Scheduled input (`217×218 px`) | 1.0.31 production control (`cov`, `missL`, `err`) | 1.0.31 Scale-Aware (`cov`, `missL`, `err`) | 1.0.32 Precision Efficiency (`cov`, `missL`, `err`) |
|---|---|---|---|
| `LS59LS59 UFEAGQ` | `6,629 ms` (`99.8%`, `0.23%`, `0.0124`) | `7,156 ms` (`100.0%`, `0.00%`, `0.0117`) | `7,082 ms` (`100.0%`, `0.00%`, `0.0120`) |
| `SSSSSSSSS 999999999` | `9,179 ms` (`100.0%`, `0.00%`, `0.0141`) | `9,296 ms` (`100.0%`, `0.00%`, `0.0137`) | `9,296 ms` (`100.0%`, `0.00%`, `0.0143`) |
| `LLLLLLLL UUUUUUUU` | `5,144 ms` (`100.0%`, `0.00%`, `0.0153`) | `5,456 ms` (`100.0%`, `0.00%`, `0.0139`) | `5,392 ms` (`100.0%`, `0.00%`, `0.0138`) |
| `STOP FEEDING MID` | `6,432 ms` (`100.0%`, `0.00%`, `0.0075`) | `6,610 ms` (`100.0%`, `0.00%`, `0.0069`) | `6,582 ms` (`100.0%`, `0.00%`, `0.0072`) |
| `I HAVE A BIG DICK` | `5,958 ms` (`99.8%`, `0.14%`, `0.0071`) | `6,063 ms` (`100.0%`, `0.00%`, `0.0069`) | `6,014 ms` (`100.0%`, `0.00%`, `0.0070`) |
| `UNDERSTAND` | `5,027 ms` (`99.7%`, `0.14%`, `0.0081`) | `5,161 ms` (`100.0%`, `0.00%`, `0.0077`) | `5,139 ms` (`100.0%`, `0.00%`, `0.0077`) |
| `BUY BKB` | `3,880 ms` (`99.3%`, `0.89%`, `0.0089`) | `3,895 ms` (`98.8%`, `1.27%`, `0.0088`) | `3,895 ms` (`99.3%`, `0.89%`, `0.0085`) |

| Three-Way Corpus (`217×218 px`) | Production control (`ms`, `cov`, `missL`, `err`) | Original Scale-Aware (`ms`, `cov`, `missL`, `err`) | Precision Efficiency (`ms`, vs SA, `cov`, `missL`, `err`) |
|---|---|---|---|
| Core Live Phrases (`7` inputs) | `42,249 ms`, `99.80%`, `0.20%`, `0.0105` | `43,637 ms`, `99.82%`, `0.18%`, `0.0099` | `43,400 ms` (`-0.5%`), `99.89%`, `0.13%`, `0.0101` |
| Medium `A–Z 0–9` (`6×`) | `101,268 ms`, `100.00%`, `0.00%`, `0.0084` | `103,056 ms`, `100.00%`, `0.00%`, `0.0083` | `102,852 ms` (`-0.2%`), `100.00%`, `0.00%`, `0.0083` |
| Compact `A–Z 0–9` (`24c`) | `399,618 ms`, `100.00%`, `0.00%`, `0.0145` | `405,690 ms`, `100.00%`, `0.00%`, `0.0146` | `403,386 ms` (`-0.6%`), `100.00%`, `0.00%`, `0.0146` |
| Diagonals `AKQRXY` (`217×218`) | `26,552 ms`, `100.00%`, `0.00%`, `0.0064` | `26,640 ms`, `100.00%`, `0.00%`, `0.0064` | `26,520 ms` (`-0.5%`), `100.00%`, `0.00%`, `0.0065` |
| Diagonals `AKQRXY` Compact (`145×145`) | `25,704 ms`, `99.91%`, `0.08%`, `0.0104` | `25,992 ms`, `99.91%`, `0.08%`, `0.0103` | `25,936 ms` (`-0.2%`), `99.91%`, `0.08%`, `0.0102` |

**Verification:** Windows x64 Release build (`build\Release\MapDrawer.exe` and root `MapDrawer.exe`, PE `1.0.32.0`, `433,152` bytes, SHA-256 `D8CC6D31CA966DB3542B5DCD5EBA8B302F2D3E10C9C89026E9C3FBA751C09DBD`, static `/MT` CRT) compiled with zero `/W4 /WX` warnings. `CTest` passed `6/6` suites (`13.29 sec`, including preserved Sampling Lab suites). Offline models show zero unintended connectors (`0/0/0` nominal/delayed/polled), `>= 48.0 ms` release-to-move isolation, exact benchmark parity with the 1.0.31 production control, and improved `3C` multi-sample segment coverage (`99.89%` on Core Live Phrases). Live Dota 2 A/B validation remains the final acceptance criterion.

## 1.0.31 — Scale-Aware Fidelity

- **Promoted `SamplingGlyphPrecision` to Production (`Version=31`)**: The new default preserves the exact `1.0.30` Glyph Precision Mode 10 engine (`12.0 px / 6 ms` cruise, `10.8 px` reference, `52/22/15/24/12/36/14 ms` transitions, `HoldCtrlThroughout=false`, terminal corner/crossbar precision, `3 px` retrace & return, refined `'Q'` and footless `'1'`). Previous `SamplingMovementFast` stays intact internally for regression testing; prior stored INI profiles (`Version <= 30`, `SamplingMovementFast`, `SamplingSpeedOptimized`) migrate to the new default while persisting calibration.
- **Confirmed Layout Bug Fix (`src/layout.cpp`)**: Propagated active `glyphSet` consistently through `measureUnits()`, `greedyWrap()`, `balanceLines()`, `searchIntervalHalfPx()`, `splitWordSmart()`, `expandWordsForReadability()`, and horizontal centering placement for both profiles, and added bounds guards ensuring refined `'Q'` (`width=0.75`, tail `y=1.08`) stays centered and unclipped (`0` schedule changes on non-`'Q'` strings).
- **Experimental — Scale-Aware Precision (`SamplingScaleAwarePrecision`)**: Derived from the newly promoted production profile with scoped changes in `src/input_engine.cpp`:
  - *Scale-aware segment classification*: Combines `DrawingPlan::glyphHeightPx`, `glyphWidthScalePx`, segment orientation (`ux`/`uy`), relative length (`relLen`), and turn geometry (`isScaleAwareShortIndependent`, `isScaleAwareDepartureEligible`) so compact crossbars (`relLen <= 0.64`), floating diagonal `'Q'` tails (`relLen <= 0.45`), and compact bevel/multi-bend chains stay protected while compact full-height `2-point` vertical stems (`I, H, K, T`) avoid unnecessary crossbar slowdown.
  - *Ordered envelope construction*: Finalizes all entry and exit protection zones before overlap resolution (`totalBoundary > segLen` only, eliminating the `0.55 * segLen` premature shrink that clipped protection zones on `18–20 px` legs), computes `remainingCruisePx`, and gates cruise appropriately at up to `2,000 px/s`. Lowered selective `3 px` retrace minimum length to `8.0 px` on exposed compact targets.
  - *Departure budget consistency*: Applies shared `isScaleAwareDepartureEligible` gating across `finishSamplingAwareBoundary()` and `emitVelocityEnvelopeSegment()`, transfers only `dwell - remainingDwellMs` above `minDw`, handles rounded duplicate coordinates without double-consuming or losing waits, and safely guards `< 0.4 px` skipped segments.

| Scheduled input (`217×218 px`) | Production control (`1.0.30 GP`) | Scale-Aware (`1.0.31 Exp`) | Delta | Eff. Cruise (px/s) |
|---|---:|---:|---:|---:|
| `STOP FEEDING MID` (`34.5×50.0`) | 6.432 s | 6.610 s | +178 ms (+2.8%) | 1,917 |
| `I HAVE A BIG DICK` (`44.5×54.0`) | 5.958 s | 6.063 s | +105 ms (+1.8%) | 1,947 |
| `UNDERSTAND` (`44.5×60.0`) | 5.027 s | 5.161 s | +134 ms (+2.7%) | 1,939 |
| `BUY BKB` (`60.0×60.0`) | 3.880 s | 3.895 s | +15 ms (+0.4%) | 1,943 |
| `LS59L S59 UFEAGQ` (`37.0×53.6`) | 6.721 s | 6.803 s | +82 ms (+1.2%) | — |

| Scale-Aware Corpus Summary (production control vs Scale-Aware) | Production control (`ms`, `avgRMSE/H`, `maxW/H`, `C/E%`) | Scale-Aware (`ms`, delta, `avgRMSE/H`, `maxW/H`, `C/E%`) |
|---|---|---|
| Priority 1080p (`217×218`, 10 inputs) | `45,194 ms`, `0.0098`, `0.091`, `73.8 / 99.4%` | `47,052 ms` (`+4.1%`), `0.0095`, `0.065`, `74.1 / 99.4%` |
| Priority Compact 720p (`145×145`, 7 inputs) | `30,413 ms`, `0.0131`, `0.109`, `75.4 / 99.2%` | `30,903 ms` (`+1.6%`), `0.0130`, `0.096`, `73.6 / 99.2%` |
| Medium `A–Z 0–9` (`6×`, `217×218`) | `101,268 ms`, `0.0084`, `0.074`, `67.8 / 99.1%` | `103,056 ms` (`+1.8%`), `0.0083`, `0.074`, `67.1 / 99.1%` |
| Compact `A–Z 0–9` (`24c`, `217×218`, `26–40 px`) | `399,618 ms`, `0.0145`, `0.125`, `85.8 / 95.8%` | `405,690 ms` (`+1.5%`), `0.0146`, `0.125`, `85.4 / 96.1%` |
| Compact `A–Z 0–9` (`12c`, `145×145`, `32.5–36 px`) | `199,716 ms`, `0.0131`, `0.104`, `84.0 / 94.9%` | `207,264 ms` (`+3.8%`), `0.0127`, `0.104`, `84.6 / 94.9%` |

**Verification:** Windows x64 Release build (`build\Release\MapDrawer.exe`, PE `1.0.31.0`, `431,104` bytes, SHA-256 `73D52F96D3F0C5BDF5FAEA2D2578232B0B306CD5FD4E3F3FCAE9358B54937959`, `/MT` static CRT importing only `SHELL32.dll`, `gdiplus.dll`, `USER32.dll`, `GDI32.dll`, `WINMM.dll`, `KERNEL32.dll`) compiled with zero `/W4 /WX` warnings. `CTest` passed `6/6` suites (`10.18 sec`, including preserved Sampling Lab suites). All `17` historical `SamplingFast1800`, `17` `SamplingMovementPrecision`, and `17` `SamplingMovementFast` fingerprints pass unchanged; the new production profile matches `1.0.30` Glyph Precision identically on non-`'Q'` schedules (`6432 / 5958 / 5027 / 3880 ms`, `IIII/HHHH/TTTT` `892 / 2600 / 1716 ms`). Zero unintended connectors (`0/0/0` nominal/delayed/polled, max delayed off-path dev `0.68 px`, `0/0` missing starts/ends) and `0` segment midpoint misses across all corpus summaries; `Elapsed46` corner retention rose `64.1% -> 68.5%` (`worst 4.9 -> 3.9 px`) and `Coalesce50` dropped `4 -> 0` midpoint misses (`worst 7.1 -> 4.5 px`) on the `24`-input matrix. Note: on the build host, root `MapDrawer.exe` remained locked by a running `1.0.30.0` user instance (PID `7276`), so live Dota 2 A/B validation remains the final acceptance criterion.

## 1.0.30 — Targeted Glyph Fidelity

- **Two Selectable Tray Profiles (`Version=30`)**: The production default (`SamplingMovementFast`) retains the exact live-validated `1.0.28`/`1.0.29` Movement Fast Mode 10 schedule (`12.0 px / 6 ms` cruise, `10.8 px` short-segment ceiling, `52/22/15/24/12/36/14 ms` transitions, `HoldCtrlThroughout=false`). **Experimental — Glyph Precision** (`SamplingGlyphPrecision`) builds directly on that default inside Mode 10. The discarded `1.0.29` `Speed Optimized` (`SamplingSpeedOptimized` / `GlyphSet::SpeedOptimized`) profile is removed from the tray menu and migrates to the production default.
- **Font Refinements (`src/font.cpp`)**:
  - Removed the bottom horizontal foot from `'1'` across both active glyph sets (`width = 0.36`, single stroke `{{0.02, 0.22}, {0.24, 0.00}, {0.24, 1.00}}`), preserving the upper diagonal hook for clear visual separation from `'I'`.
  - Refined `'Q'` exclusively inside `GlyphSet::GlyphPrecision` (`width = 0.75`, extended lower diagonal tail `{{0.38, 0.64}, {0.75, 1.08}}`) while keeping `Targeted1019` `'Q'` unchanged.
- **Targeted Precision in Mode 10 (`PrecisionExperiment::GlyphPrecision`)**:
  - *Post-turn terminal corners & endpoints (`L, S, 5, 9, G, U, J, Z, E`)*: Keeps entry shoulder protection active after sharp turns (`entryTurnCos < cornerCosThreshold`) on open non-seam, non-closure terminal segments; tightens compact post-turn legs (`<= 28.0 px`: `9.0 px / 6 ms` cap, expanded `6.0 / 2.6 px` landing zone, `3.0 px` on-path backward retrace + return to exact tip before release) while leaving loop closures (`O, P, D, R, B`) and long stems (`I, H, T`) unpenalized.
  - *Short independent crossbars (`F, E, A`, `segLen <= 24.5 px`)*: Routes 2-point short bars through multi-sample short-segment movement (`4.2 px / 6 ms`, `2.4 px` start shoulder) followed by `3.0 px` on-path backward retrace and return to tip before release, preserving fast `2000 px/s` vertical stems on `I` and `H` (`+0 ms` duration diff).

| Scheduled input (`217×218 px`) | Production control | Glyph Precision | Delta | Eff. Cruise (px/s) |
|---|---:|---:|---:|---:|
| `STOP FEEDING MID` | 6.310 s | 6.432 s | +122 ms | 1,928 |
| `I HAVE A BIG DICK` | 5.863 s | 5.958 s | +95 ms | 1,936 |
| `UNDERSTAND` | 4.972 s | 5.027 s | +55 ms | 1,928 |
| `BUY BKB` | 3.892 s | 3.880 s | -12 ms | 1,943 |

**Verification:** Windows x64 Release build (`MapDrawer.exe`, PE `1.0.30.0`, `423,936` bytes, SHA-256 `9E2435EEC44AF2D8278EB33672FDEF957736C6A5881A5639A57806A8C6D4B177`, static `/MT` CRT importing only standard Windows DLLs) built with zero warnings (`/W4 /WX`). `CTest` passed `6/6` suites (`unit_tests` plus all five Sampling Lab / fixture suites). All `17` production-control (`1.0.28`/`1.0.29` Movement Fast), `17` `SamplingMovementPrecision`, and `17` `SamplingFast1800` corpus fingerprints match identically (`'1'` change isolated explicitly). Programmatic `A–Z` and `0–9` (`6×` repeated-glyph) checks and the `24`-input matrix verify `0` unintended connectors across nominal, delayed, and `33.3 ms` polled simulations (`max delayed off-path dev 0.68 px`), `48.0 ms` release-to-move isolation, `100.0%` start and endpoint coverage under `Elapsed 46 ms` and `Coalescing 50 ms` across all `36` glyphs, `0` `Displace3px` end misses on all priority defect glyphs (`L, U, S, 5, 9, F, E, A, G, Q, 1`), and multi-sample crossbar traversal with backward retrace + return on `F/E/A`. On `4×` `QQQQ` (`68 px` glyph height), `Displace3px` showed `97.1%` aggregate end coverage vs `99.4%` for the production control due to the extended `36.0 px` `'Q'` diagonal tail while all time-based models stayed `100%`. **Live Dota 2 A/B verification of `1.0.30` remains required** (`SingleInstance` mutex was held by a running `1.0.29` user instance on the build host, so a separate idle `1.0.30` process launch was not executed).

## 1.0.29 — Movement Fast Production Consolidation

- The production default is exactly the live-preferred 1.0.28 Movement Fast schedule (`12 px / 6 ms`). Obsolete profile selections migrate to that default without changing calibration. Historical profiles remain internal regression controls.
- **Experimental — Speed Optimized** uses `13.8 px / 6 ms` on interior cruise runs of at least 44 px and `15 px / 6 ms` at 60 px, leaving a 2 px buffer before the landing shoulder. Both profiles keep the 10.8 px precision reference, original departure timing, existing duplicate-pixel suppression, and validated input transitions.
- Experimental `H`, `R`, `T`, and `Y` merge strokes along existing ink. `EEEE` and `FFFF` became 48 ms and 28 ms slower after retrace cost, so those merges were dropped; `A` and `K` keep their validated paths. Letter widths and layout are unchanged, and preview and execution share the plan.

| Scheduled input | Production control | Cruise only | Paths only | Speed Optimized | Strokes |
|---|---:|---:|---:|---:|---:|
| `STOP FEEDING MID` | 6.310 s | 6.307 s | 6.254 s | 6.251 s | 18 → 17 |
| `I HAVE A BIG DICK` | 5.863 s | 5.821 s | 5.749 s | 5.705 s | 19 → 17 |
| `UNDERSTAND` | 4.972 s | 4.934 s | 4.850 s | 4.811 s | 14 → 12 |
| `BUY BKB` | 3.892 s | 3.875 s | 3.836 s | 3.819 s | 8 → 7 |

At 217×218 px, gains were **0.9–3.2%** (59–161 ms), below the 10–15% target. Faster cruise was not uniformly faster: it added 4 ms on `RRRR`. Cruise alone saved 3–42 ms on the four phrases; paths alone saved 56–122 ms. Effective cruise across those phrases rose from 1,922–1,945 to 1,959–2,093 px/s. On `UNDERSTAND`, movement/dwell/transition changed from 1,972/1,466/1,534 ms to 1,991/1,504/1,316 ms. Path-only reductions on `HHHH`, `RRRR`, `TTTT`, and `YYYY` were 420, 428, 252, and 208 ms respectively.

**Verification:** Windows x64 Release build, production unit suite, and all five unchanged Sampling Lab/fixture tests passed. All 17 production streams match 1.0.28 Movement Fast. Both profiles had zero unintended connectors and no missing stroke starts or endpoints under nominal, delayed, and polled full-stream simulation; maximum delayed off-path deviation was 0.68 px. In the Elapsed 46 ms model, Speed Optimized’s corner retention was 63.1% vs. 59.4% and worst path deviation was 5.7 vs. 4.9 px. Coalescing 50 ms showed 93.5% vs. 92.4% corner retention and four segment midpoint misses each. Both models showed 100% endpoint retention on their respective intended traversals. Changed stroke boundaries change which vertices and endpoints are counted; these are not proof of a live improvement.

## 1.0.28 — Movement Precision Stabilization

- Promoted live-validated `SamplingMovementPrecision` to the production default for fresh installs. Its 1.0.27 schedule, endpoint behavior, and transition timings are unchanged. The previous default (`SamplingFast1800`) and Endpoint & Closure Precision remain in Advanced / Diagnostics; saved selections retain their original behavior.
- **Movement Fast** changes only cruise to `12.0 px / 6 ms`; short-segment classification and landing-step timing still use the 10.8 px baseline.
- **Movement Optimized** keeps the 1,800 px/s cruise and transfers only the time actually deducted above the corner dwell floor, once, to the first emitted departure move. Rounded duplicate coordinates do not consume it; short terminal legs stay excluded.

| Scheduled duration | Fast 2000 | Production control | Movement Fast | Movement Optimized |
|---|---:|---:|---:|---:|
| `STOP FEEDING MID` | 6.167 s | 6.329 s | 6.310 s | 6.329 s |
| `I HAVE A BIG DICK` | 5.747 s | 5.932 s | 5.863 s | 5.932 s |
| `UNDERSTAND` | 4.869 s | 5.018 s | 4.972 s | 5.018 s |
| `BUY BKB` | 3.782 s | 3.919 s | 3.892 s | 3.910 s |

**Verification:** 6/6 CTest suites passed. All 17 new production fingerprints match 1.0.27 Movement Precision; all 17 previous production fingerprints also match. No synthetic connectors or missing endpoints in nominal, delayed, or polled full-stream checks. Movement Fast saved 19–69 ms on the four phrases, but Elapsed 46 ms corner retention fell from 66.0% to 57.6% and closures from 22/24 to 14/24; the Coalescing 50 ms model showed a smaller corner change (92.3% to 91.9%). Both retained 100% endpoint coverage within 2.5 px in those two models. Movement Optimized saved at most 9 ms on the four phrases and matched the production control’s aggregate corner and endpoint retention in both models. Both speed profiles still require live A/B validation.

## 1.0.27 — Isolated Mode 10 Precision Experiments
- **Unchanged Production Baseline**: `SamplingFast1800` remains the default and retains its exact Mode 10 timing parameters; the new experiments are separate profile identifiers and do not alter its behavior.
- **Movement Precision** (`SamplingMovementPrecision`): Preserves the 3.8 px / 8 ms short approach and 2.1 px / 8 ms corner steps. Protects bends with turn cosine below 0.48, or bevels below 0.90 with either leg at most 18 px or both at most 24 px. Extends the interior entry shoulder up to 4 px and the exit core/shoulder up to 3.8/5.5 px. Shifts up to 8 ms from exact-corner dwell to the first departure movement. Terminal landing and retrace rules stay unchanged.
- **Endpoint & Closure Precision** (`SamplingEndpointClosurePrecision`): Changes only terminal protection. Targets loop closures, exposed final legs up to 18 px, axial tips up to 26 px, and standalone axial strokes. The selected landing shoulder/core extend up to 7.5/3.2 px. Retrace goes back up to 3.2 px (no more than 35% of the final segment) and returns to the endpoint on the same line. Leaves redundant interior seam overruns compact.
- Both experiments inherit the production Mode 10 schedule and its validated `52/22/15/24/12/36/14 ms` transition timings with `HoldCtrlThroughout=false`.
- **Primary Tray Menu**: The production default and High Quality remain primary, alongside **Experimental 1.0.27: Movement Precision** and **Experimental 1.0.27: Endpoint & Closure Precision**. Geometry-Aware Mode 11 is retained under Advanced / Diagnostics and labeled as a known live fidelity regression; no automatic promotion.
- **Offline Verification**: The 17 production MOVE/CTRL/LMB stream fingerprints match the `ea55643` release. Both experiments preserve 48 ms release-to-move and 37 ms subsequent move-to-press isolation (67 ms on the first stroke). Full-stream nominal, delayed, and polled simulations report zero unintended connectors and 0.68 px maximum delayed deviation.

Scheduled duration at 217×218 px (seconds):

| Input | Production control | Fast 2000 | Movement | Endpoint |
|---|---:|---:|---:|---:|
| `STOP FEEDING MID` | 6.227 | 6.167 | 6.329 | 6.346 |
| `I HAVE A BIG DICK` | 5.811 | 5.747 | 5.932 | 5.819 |
| `UNDERSTAND` | 4.925 | 4.869 | 5.018 | 4.976 |
| `BUY BKB` | 3.803 | 3.782 | 3.919 | 3.802 |

| Sampling model | Production control | Movement | Endpoint |
|---|---|---|---|
| Elapsed 46 ms | 72.1% / 100.0% / 14 of 24 / 2.5 px | 66.0% / 100.0% / 22 of 24 / 5.1 px | 72.1% / 89.9% / 24 of 24 / 3.7 px |
| Coalescing 50 ms | 89.9% / 100.0% / 15 of 24 / 6.6 px | 92.3% / 100.0% / 16 of 24 / 6.6 px | 89.9% / 85.6% / 22 of 24 / 6.6 px |
| Stroke-relative 49.5 ms | 87.9% / 100.0% / 16 of 24 / 2.4 px | 89.6% / 100.0% / 23 of 24 / 2.6 px | 87.9% / 97.1% / 22 of 24 / 3.2 px |
| 3 px displacement filter | 97.6% / 99.3% / 24 of 24 / 3.0 px | 97.6% / 99.3% / 24 of 24 / 3.0 px | 97.6% / 99.3% / 24 of 24 / 3.0 px |

Cells show corner retention / endpoint retention (within 2.5 px), closure hits / trials, and worst sampled path deviation. Under Elapsed 46, Movement improved `SSSS` corner retention (88% → 100%) but reduced `EEEE` (100% → 50%) and `GGGG` (94% → 88%); `SSSS` repeat RMSE spread narrowed from 0.21 to 0.08 px. Under Coalescing 50, Movement improved `BBBB` corners (82% → 100%), but four `DDDD` midpoint misses persisted. Endpoint registered all four `P` and `R` closures under both models (0/4 apiece for the production control); `O` and `D` already closed under both models. Endpoint lost some exposed tips, including `I` and `T` under Coalescing 50. Full results for the 17-input corpus are emitted by `mapdrawer_tests.exe`. These are model-specific tradeoffs, not evidence of a live improvement. At release, `SamplingFast1800` remained the default pending private-lobby A/B.

## 1.0.26 — Geometry-Aware Drawing Engine (`Fast 1800` Promoted to Production + `Mode 11`)

Subsequent live testing showed Mode 11's offline fidelity gains did not carry over to `STOP FEEDING MID`; several glyphs lost geometry. The original 1.0.26 results below are historical, not a live recommendation.

- **Live Dota 2 `1.0.25` Acceptance — `Fast 1800` Promoted to Production + Clean Tray Menu**:
  - Live Dota 2 testing confirmed the 1.0.25 production control (`1,583 px/s`), `Fast 1800`, and `Fast 2000` all avoided the `1.0.23` diagonal connector regression. **`Fast 1800` (`SamplingFast1800`)** met user speed and quality expectations and became the 1.0.26 default (`timingVersion == 0` for fresh installs; legacy INI `Version=26`, `Profile=Balanced`).
  - Simplified the tray **Timing Profile** menu to the Fast 1800 production default with robust transitions, **`High Quality (Safe 1.0.14 Reference, 300 px/s)`**, **`Experimental 1.0.26: Geometry-Aware`**, and **`Advanced / Diagnostics`** (preserving the 1.0.25 production control [`SamplingFastSafeTrans`], `Fast 2000`, the 1.0.20 production control, `1.0.24` A/B controls, `1.0.23 Control`, and `1.0.9–1.0.22` profiles unchanged).
  - Preserved all existing `Mode 0..10` schedules and validated `1.0.22` transition timings (`InitialSettleMs=52`, `PrePressSettleMs=22`, `CtrlSettleMs=15`, `PostPressSettleMs=24`, `ReleaseGapMs=12`, `PostReleaseSettleMs=36`, `FinalSettleMs=14`, `HoldCtrlThroughout=false`) plus `Version=18..25` INI profile compatibility (`SamplingFast1800` scheduled event stream verified bit-for-bit identical to `1.0.25 Fast 1800`).
- **Four Localized Geometric Root Causes Fixed in `Experimental 1.0.26: Geometry-Aware` (`InterpolationMode=11`)**:
  - **Eliminated Off-Vertex `preSplit` Stalls & Separated Exact vs. Near Residence**: Mode `10` (`Fast 1800`) stalled `10–12 ms` (`18–20 ms` total) at `-1.6 px` before corners/endpoints while subtracting that off-vertex time from vertex dwell, leaving only `20–30 ms` on exact corner pixels (`15 ms` on seams, `26 ms` on exposed tips) — causing `E` chamfers, missing `S` lower segments, and short `G` crossbars. Mode `11` sets `VertexPreSplitMs=0`, prevents medium/fast steps from leaping over the final `1.8 px` approach core when `rem > 2.6 px`, tracks true **exact-coordinate residence (`targetX, targetY`)**, and holds directly at critical vertices (`34–40+ ms` exact on corners/bevels, `35–39 ms` on exposed crossbars/tips).
  - **Geometry-Aware Vertex & Segment Importance Classification (`classifyGeoSegmentTier`)**: Combines incoming/outgoing leg lengths and turn cosines to run full `2,000 px/s` (`12.0 px / 6 ms`) cruise with compact boundaries on open straight stems (`I`, `H`, `K`, `A`, `T`, long walls), `7.8 px / 6 ms` (`1,300 px/s`) across compact multi-bend chains (`S` legs, `P`/`R`/`G` bowls, `E` bars), and `4.8 px / 6 ms` (`800 px/s`) on short features `<= 19 px` (`G` `11 px` crossbar, `E` `17.25 px` crossbar, `P`/`R` closures, `B`/`D` lobes).
  - **Bowl/Loop Closure Protection vs. Redundant Interior Seam Overruns (`classifyGeoTerminalRole`)**: Mode `10`'s `isSeamOverlapEndpoint` misclassified **`P` and `R` bowl closures** (`8.0 / 7.0 px` onto `j=0` initial stems) alongside **`B`'s collinear interior overrun stub** (`j=1` middle bar, `5.5 px`), starving `P`/`R` closures down to `15 ms`. Mode `11` distinguishes loop closures (`P`/`R` bowls held `35 ms` exact at closure without wasteful retrace; `O`/`D` `32 ms`) from `B`'s interior overrun along `j >= 1` (`14 ms` compact hold after holding `B` junctions `>= 34 ms` exact).
  - **Decoupled Short-Segment Classifier**: Mode `11` short/dense tier classification depends strictly on pure glyph geometry and `MinPrecisionSegPx` rather than `CruiseStepPx`, verified invariant across `CruiseStepPx = 9.5` vs `14.0`.
- **Offline Multi-Metric & Full-Stream Verification (`unit_tests.cpp`, `217x218 px`, 1080p)**:
  - Executes strictly faster than both the production control (Fast 1800) and `Fast 2000` on every primary benchmark phrase: `I HAVE A BIG DICK` (`5.617s` vs `5.811s` / `5.747s`), `STOP FEEDING MID` (`6.157s` vs `6.227s` / `6.167s`), `UNDERSTAND` (`4.833s` vs `4.925s` / `4.869s`), and `BUY BKB` (`3.776s` vs `3.803s` / `3.782s`).
  - Lifts per-glyph exact vertex holds and tightens `38 ms` worst-case vertex deviation (Fast 1800 production control → Geometry-Aware): `SSSS` (`30 -> 40 ms` Cor, `26 -> 35 ms` End, `G38` maxV `1.7 -> 0.5 px`), `EEEE` (`30 -> 40 ms`, `26 -> 35 ms`, `G38` `1.4 -> 0.0 px`), `GGGG` (`30 -> 40 ms`, `26 -> 39 ms`, `G38` `1.6 -> 0.4 px`), `PPPP` (`30 -> 40 ms`, `15 -> 35 ms` closure, `G38` `1.7 -> 0.5 px`), `BBBB` (`20 -> 34 ms`, `G38` `1.7 -> 1.1 px`), `DDDD` (`25 -> 34 ms`, `G38` `2.0 -> 0.9 px`), `RRRR` (`15 -> 35 ms` closure, `G38` `1.6 -> 0.4 px`), `OOOO` (`G38` `1.7 -> 0.5 px`), and `STOP FEEDING MID` (`20/15 ms -> 34/32 ms`, `G38` `2.0 -> 1.3 px`).
  - Across 15 test phrases (`unit_tests.cpp`): raises `Global33.3` corners (`99.5% -> 100.0%`), `Global38.0` corners (`97.0% -> 100.0%`), and `StrokeRel49.5` corners (`90.7% -> 96.3%`, `End = 100.0%`), while preserving **`0` unintended connectors** under both `SynDelay` and `SynPoll` full-stream robustness tests (`6/6` CTest suites passing; live in-game Dota 2 testing of `Geometry-Aware` awaits user run).

## 1.0.25 — Stabilization & Speed Optimization (`SamplingFastSafeTrans` Promoted to Production)
- **Live Dota 2 `1.0.24` A/B Acceptance — Promoted `Profile D` to Production**:
  - Live Dota 2 testing confirmed all four `1.0.24` profiles (`A`, `B: 1100`, `C: 1300`, `D: Fast + Robust Transitions`) rendered cleanly, and **Profile D** (`SamplingFastSafeTrans`: `Mode 10`, `9.5 px / 6 ms`, `MinPrecisionSegPx=18`, `EndLandingZonePx=7`, `EndCoreZonePx=2.8`, `VertexPreSplitMs=10`, `CornerBudgetMs=51`, `BevelBudgetMs=38`, `EndBudgetMs=56`, selective seam optimization) eliminated the `1.0.23` unintended diagonal connectors while matching `SamplingRobust` quality at `5.88s` on `I HAVE A BIG DICK`.
  - Promoted `SamplingFastSafeTrans` to the production default for fresh installations (`timingVersion == 0`), matching the exact `1.0.24 Profile D` scheduled event stream byte-for-byte.
  - Preserved validated transition timing across the production control, `Fast 1800`, and `Fast 2000` (`InitialSettleMs=52`, `PrePressSettleMs=22`, `CtrlSettleMs=15`, `PostPressSettleMs=24`, `ReleaseGapMs=12`, `PostReleaseSettleMs=36`, `FinalSettleMs=14`, `HoldCtrlThroughout=false`), plus `Version=21..24` INI compatibility (`Profile=Fidelity1020` / legacy `Profile=Balanced` retained as `Fidelity1020` legacy fallback).
- **Two Controlled Cruise-Only Experimental Profiles + Simplified Menu**:
  - **`Experimental 1.0.25: Fast 1800`** (`SamplingFast1800`, `CruiseStepPx=10.8 / 6 ms`) and **`Experimental 1.0.25: Fast 2000`** (`SamplingFast2000`, `CruiseStepPx=12.0 / 6 ms`) derive directly from the production default (`Mode 10`), changing only cruise step size while keeping transitions (`2.08s` on `I HAVE A BIG DICK`), corner/endpoint protection, retrace, and seam optimization identical.
  - The primary tray menu offers the production default, **`High Quality`**, **`Experimental 1.0.25: Fast 1800`**, **`Experimental 1.0.25: Fast 2000`**, and **`Advanced / Diagnostics`** (which preserves the 1.0.20 production fallback, `1.0.24 A/B` controls, `1.0.22 Stroke-Relative`, `1.0.21`, `1.0.23 Control` clearly marked as having a known live regression, and `1.0.9–1.0.20` historical profiles).
- **Audit, Diminishing Returns & Verification (`14` Phrases + Cross-Resolution)**:
  - **Envelope Audit (`768p`, `1080p`, `1440p`)**: Because `shortCeilingPx` in `emitVelocityEnvelopeSegment()` computes `totalBoundary + max(cruisePx, 3.0)`, raising `CruiseStepPx` to `12.0` flips `1` segment in `FEEDER` at `1080p` (`2.2 + 4.5 + 12.0 = 18.7 > 18.0`, short count `5 -> 6`), while all other 13 phrases across `768p`, `1080p`, and `1440p` retain identical short-segment classification.
  - **Diminishing-Returns Limit Documented**: On `I HAVE A BIG DICK` (`5.88s`), validated transitions (`2.08s`) and dwells + boundary deceleration (`~3.07s`) consume `87.5%` of total time, leaving only `~0.73s` (`12.5%`) in straight cruise. Consequently, `Fast 1800` reduces total time only to **`5.81s`** (`-70 ms`, `1,767 px/s` effective cruise) and `Fast 2000` to **`5.75s`** (`-130 ms`, `1,939 px/s`), rather than forcing `~5.0s` by weakening transitions.
  - Full-stream synthetic delayed-state checks confirm **`0` unintended connectors**, `0.7 px` max off-path (`1.5 px` polled), `0` missing starts/endpoints across the production control, `Fast 1800`, and `Fast 2000` (`6/6` CTest suites passing; live Dota 2 validation of `Fast 1800/2000` awaits in-game user testing).

## 1.0.24 — Live Regression Diagnosis & Controlled A/B Recovery Profiles (Production Default Preserved)
- **Live `1.0.23 SamplingFast` Regression Root-Cause Analysis**:
  - Live Dota 2 testing of `1.0.23 SamplingFast` revealed severe unintended diagonal connectors across strokes/lines, distorted `H`, `A`, `B`, `G`, `K` glyphs, and missing corners despite passing offline tests.
  - Code audit identified two interacting gaps: (1) shortening move-to-`LEFTDOWN` settling from `37 ms` (`PrePress=22 + Ctrl=15`) to `17 ms` (`9 + 8`), `InitialSettleMs` from `52 -> 36`, and `FinalSettleMs` from `14 -> 8`, alongside simultaneous velocity (`850 -> 1583 px/s`), landing-zone (`14 -> 7 px`), and seam-skipping changes; and (2) a testing blind spot in `extractStrokeTraces()` / `evaluateHypothesis()`, which segmented strokes directly by `LEFTDOWN`/`LEFTUP` without tracking cursor movement between strokes or delayed Ctrl/cursor state recognition.
- **Four Controlled A/B Test Profiles + Preserved `1.0.23` Control (Production Default Unchanged)**:
  - **Profile A — `SamplingRobust` (`Experimental 1.0.22` Control, `Mode 8`)**: Unchanged live-validated `850 px/s` baseline (`52/22/15/24/12/36/14 ms` transitions, `14 px` landing, `MinPrecisionSegPx=21`).
  - **Profile B — `SamplingRobust1100` (`Mode 8`)**: Derived directly from `SamplingRobust` changing **only** `CruiseStepPx: 5.1 -> 6.6 px` (`1,100 px/s` nominal); `I HAVE A BIG DICK`: `6.80s` (`1,102 px/s` effective cruise), `2.08s` transitions.
  - **Profile C — `SamplingRobust1300` (`Mode 8`)**: Derived directly from `SamplingRobust` changing **only** `CruiseStepPx: 5.1 -> 7.8 px` (`1,300 px` nominal); `I HAVE A BIG DICK`: `6.68s` (`1,292 px` effective cruise), `2.08s` transitions. (Verified short-segment precision classification matches `SamplingRobust`, with a `20 ms` clamp quantization nuance on short-stemmed `STOP FEEDING MID`: `7.18s` vs `7.20s`.)
  - **Profile D — `SamplingFastSafeTrans` (`FastTransFix`, `Mode 10`)**: Exact `1.0.23` `Mode 10` drawing/seam/landing engine (`9.5 px / 6 ms`) with **all 7 transition timings restored to `1.0.22 SamplingRobust`** (`52/22/15/24/12/36/14 ms`); `I HAVE A BIG DICK`: `5.88s` (`1,567 px/s` cruise), `2.08s` transitions.
  - **Preserved `1.0.23` `SamplingFast`**: Moved to `Advanced / Diagnostics` and explicitly labeled as having a known live rendering regression for controlled comparison.
- **Full-Stream Transition & Connector Robustness Test (`unit_tests.cpp`)**:
  - Added `evaluateFullStreamTransitionRobustness()` consuming unified chronological `MOUSEEVENTF_MOVE`, `LEFTDOWN`/`LEFTUP`, and `VK_CONTROL` down/up events (including inter-stroke cursor travel) under synthetic delayed-state scenarios (*not* claimed as verified Dota 2 client behavior).
  - Under synthetic delayed cursor/Ctrl commit (`MoveLag=24 ms`, `CtrlDownLag=12 ms`, `LmbUpLag=8 ms`), `1.0.23 SamplingFast` produced `72` unintended connectors (`4,002.7 px` total, `17.9 px` max off-path) and `32` polled connectors (`15.0 px` max off-path), whereas **Profiles A, B, C, and D all achieved `0` connectors, `0.7 px` max off-path (`1.5–1.7 px` polled), `0` missing starts, and `0` missing endpoints**.

## 1.0.23 — Sampling-Aware Fast (`SamplingFast` / `Mode 10`, Known Live Regression)
- **Root-Cause Profiling of `1.0.22 Sampling Robust` (`I HAVE A BIG DICK`: `7.07s` / `1,582 px` / `19` strokes / `48` segments)**:
  - Straight cruise consumed only `15%` (`1052 ms` at `856 px/s` nominal); `85%` of execution time came from deceleration shoulders (`decelMove = 1694 ms`), short-segment precision crawls (`607 ms` across `15/48` segments), stacked `preSplit + dwells` (`1635 ms`), and inter-stroke transitions (`2079 ms`).
- **One New Experimental Profile: `Experimental 1.0.23: Sampling-Aware Fast` (`SamplingFast`, `InterpolationMode=10`)**:
  - **Higher Straight-Line Cruise & Compact Deceleration Envelopes**: Accelerates straight segments from `5.1 px / 6 ms` (`850 px/s`) to **`9.5 px / 6 ms`** (**`~1,550–1,595 px/s`** expected straight velocity) while protecting corners and closing curves with `MinPrecisionSegPx=18.0`, `ApproachStep=5.5 px / 7 ms`, `ShortApproach=3.8 px / 8 ms`, `EndLandingZonePx=7.0` (`2.8 px` core), and `2.1 px / 8 ms` core landings.
  - **Vertex-Anchored Pre-Arrival Split (`1.6 px` anchor) + Controlled Takeoff (`2.0 px / 10 ms`)**: Anchors the final step before non-seam corners and exposed endpoints at `1.6 px` from the vertex so `VertexPreSplitMs=10` sits cleanly inside the `<= 2.2 px` precision zone without double-counting stationary holds (`CornerBudgetMs=51`, `BevelBudgetMs=38`, `EndBudgetMs=56`), and holds `PostPressSettleMs=23` + `StartTakeoffStep=2.0 px / 10 ms` to lock stroke starts.
  - **Selective Seam Overlap Optimization (`SelectiveSeamRetrace`, `SeamEndDwellMs=15`)**: Detects short closing seam stubs (`segLen <= 16 px` ending within `1.2 px` of an earlier segment of the same stroke, e.g. `B`, `P`, `R` inner seams) and uses a compact `15 ms` hold without redundant pre-split/retrace overhead, while preserving compact `2.0 px` endpoint retrace on all exposed endpoints `>= 4.5 px`.
  - **Strict Transition Safety & Preset Preservation**: Retains full `48 ms` inter-stroke `LEFTUP -> next Move` isolation (`ReleaseGapMs=12` + `PostReleaseSettleMs=36`, `HoldCtrlThroughout=0`) while trimming conservative transition settles (`InitialSettleMs=36`, `PrePressSettleMs=9`, `CtrlSettleMs=8`, `FinalSettleMs=8`). Keeps `Fidelity1020` as the production default and preserves `1.0.9`, `1.0.21`, `SamplingRobust`, `SamplingStrokeRel`, **Advanced / Diagnostics**, Parsec/DeskIn compatibility, existing `Version=13..22` `config.ini` files, and all Sampling Lab components untouched.
- **Measured Offline Benchmark & Multi-Hypothesis Gains (`217x218 px`, 1080p)**:
  - Reduces `I HAVE A BIG DICK` from `7.07s` (`SamplingRobust`) / `6.53s` (production control) / `6.86s` (`1.0.9`) to **`5.47s`** (**`-22.6%` vs `SamplingRobust`**, **`-16.3%` vs the production control**, **`-20.3%` vs `1.0.9`**), `STOP FEEDING MID` from `7.53s` -> **`5.92s`**, `UNDERSTAND` from `6.27s` -> **`4.72s`**, `DO U GET IT?` from `5.08s` -> **`3.95s`**, `BUY BKB` from `4.56s` -> **`3.70s`**, and `FEEDER` from `3.96s` -> **`3.10s`**.
  - Across 6 offline sampling hypotheses over all 18 test phrases, achieves **`100.0%` endpoint capture** (both all strokes and exposed tips, worst exposed tip `<= 2.5 px`) and improves on `SamplingRobust` in both corner% and RMSE on 5 of 6 hypotheses (`Global33.3`: `99.5%` corners / `0.27 px` RMSE; `Global38.0`: `96.4%` / `0.32 px`; `Global40.0`: `95.0%` / `0.34 px`; `StrokeRel49.5`: `91.2%` / `0.32 px`; `Coalesce50`: `89.9%` / `0.38 px`), while outperforming the production control on `Elapsed46` (`68.1%` vs `48.9%` corners, `100.0%` vs `71.6%` ends, `0.46 px` vs `0.69 px` RMSE). Live Dota 2 validation remains to be tested in-game.

## 1.0.22 — Sampling-Aware Drawing Engine (Production Default Preserved + `Mode 8` Robust / `Mode 9` Stroke-Relative)
- **Grounded in Sampling Lab `v0.3.1` Research (`40/40` Usable Zigzag Trials)**:
  - Empirical zigzag sweeps (`validation_passed=2/2`, `0` exclusions) observed a sharp completeness transition between `<= 45 ms` (`0.26–0.40` visible fraction, `2.86–5.71%` retained vertices) and `>= 50–60 ms` (`0.59–0.68` visible fraction, `17.14%` vertices / `80.62%` peak amplitude at `55–60 ms`), while minimap ink stayed visible at `6500 ms` and faded by `8000 ms`.
  - Descriptive model comparisons ranked **`stroke-relative-period`** (`49.500 ms`, trial holdout `4.413 px [3.844, 4.853]`) and **`elapsed-time-gate`** (`46.000 ms`, trial holdout `4.610 px [4.122, 5.209]`) lowest among tested proxies, ahead of `displacement-gate` (`18.0 px`, `4.797 px`), `trailing-event-coalescing` (`50.0 ms`, `5.120 px`), and fixed-period baselines (`5.437–5.663 px`). Because only one pattern family was tested and paired holdout deltas among `33.33 ms`, `38–40 ms`, and `49–50 ms` overlapped zero, a single fixed client clock period remains unverified.
  - Combined with earlier `1.0.20` live Dota 2 testing (**Combined** landing+retrace succeeded while **Dwell Only** truncated endpoints), stationary holds alone fail event-gated / coalescing paths unless paired with controlled micro-movement (`pre-arrival split` + `compact retrace`).
- **Two New Experimental `1.0.22` Profiles (Production Default Unchanged, Existing User `config.ini` Preserved)**:
  - **`SamplingRobust` (`Experimental 1.0.22: Sampling-Aware Robust`, `InterpolationMode=8`)**: Phase-independent vertex & endpoint protection (`~850 px/s` straight cruise, `MinPrecisionSegPx=21.0`, `CornerCosThreshold=0.48`). Splits `VertexPreSplitMs=13` pause just before final `<= 2.3 px` landing onto corners/endpoints, budgets total near-vertex residence (`CornerBudgetMs=45`, `BevelBudgetMs=29`, `EndBudgetMs=50`), and applies compact `2.0 px` single-step endpoint retrace across all segments `>= 6.5 px` (`EndRetraceIndependentOnly=0`). Keeps `I HAVE A BIG DICK` at `7.07s` (`+8.2%` vs the `6.53s` production control), boosts offline `Elapsed46` worst-tip from `14.9 px -> 2.4 px` (`End2.5: 71.6% -> 100.0%`), and lifts corner capture across `Global33.3` (`85.2% -> 95.3%`), `Global38.0` (`78.9% -> 92.4%`), `Global40.0` (`77.7% -> 91.5%`), `StrokeRel49.5` (`66.9% -> 87.4%`), `Elapsed46` (`48.9% -> 77.3%`), and `Coalesce50` (`59.9% -> 82.3%`).
  - **`SamplingStrokeRel` (`Experimental 1.0.22: Sampling-Aware Stroke-Relative`, `InterpolationMode=9`)**: Dynamically queries QPC elapsed time from `MOUSEEVENTF_LEFTDOWN` (`StrokePeriodMs=49.5`, `StrokePhaseMarginMs=6.5`), skipping unnecessary pre-arrival splits when an estimated sample tick is imminent (`<= 6 ms`), aligning corner holds (`14–45 ms` corners, `9–36 ms` bevels) and holding exact endpoints past predicted tick boundaries before compact `2.0 px` backtrack. Achieves `98.7%` corner capture, `100.0%` endpoint capture, and `0.24 px` shape RMSE under the `49.5 ms` hypothesis while maintaining fallback protection (`90.6–93.9%` corners, `100.0%` ends under `33.3–40 ms`).
- **Safety, Compatibility & Packaging**:
  - `Version=22` config persistence exposes `VertexPreSplitMs`, `CornerBudgetMs`, `BevelBudgetMs`, `EndBudgetMs`, `StrokePeriodMs`, and `StrokePhaseMarginMs`; fresh installs remain on the production default (`Fidelity1020`) and existing `Version=21` user profiles are preserved untouched.
  - Sampling Lab (`research/sampling_lab/` and `docs/sampling-research.md`) preserved separately and verified alongside `MapDrawer.exe` via CTest (`6/6` tests passing).

## 1.0.21 — Fidelity Consolidation & Final Optimization (`Fidelity1020` Production Default, `Mode 7` Experimental Polish)
- **Empirical `1.0.20` Findings Consolidated**:
  - Live Dota 2 testing confirmed **`Fidelity1020` (Combined)** achieved the best overall glyph quality, complete vertical stems, and highest consistency across repeated strokes (`Retrace > Dwell > Landing ≈ Combined` in speed, with only minor perceived difference), while **Dwell Only** failed (`persistent endpoint truncation`).
  - Fresh installs and configurations without `[Timing]` now start cleanly on the production default (`Fidelity1020`) — preserving unchanged `1.0.20` Combined behavior without overwriting existing user selections (`Reference1014`, `ExpVel830`, `Fidelity1019`, `Custom`, etc.).
- **Tray Menu Profile Consolidation**:
  - **Primary Menu**: Simplified to the production default (`Fidelity1020`), **High Quality (`Reference1014`)**, **Fast (`Fidelity1020Retrace`)**, and **`Experimental 1.0.21` (`Fidelity1021`)**.
  - **Advanced / Diagnostics Submenu**: Preserves all historical and isolated A/B controls (`Fidelity1020Land`, `Fidelity1020Dwell`, `Fidelity1019`, `Fidelity1019Env`, `ExpVel830`, `ExpVel830Step8`, `ExpVel830Safe`, `Quality1014`, `Legacy109Exact`, `ExpFast400`) without cluttering regular use.
- **`Experimental 1.0.21` (`InterpolationMode=7`) Localized Quality & Overhead Refinements**:
  - **Root Cause of `'B'` Bowl Inconsistency**: In `1.0.20` (`BBBB` `56.5x68`, `BUY BKB` `60x60`), `bevel-to-bevel` segments had `totalBoundary + 6.0 = 13.50 px` — so upper bevels (`12.2–13.3 px`) ran in precision while `13.58–14.96 px` bevels (`lower bowl` / `upper chamfer`) crossed the cliff into `850 px/s` cruise. Setting `MinPrecisionSegPx=20.0` + `ShortApproachStepPx=3.2` + `BevelPauseMs=17` keeps ALL `'B'` bevels, `'D'` chamfers, and `'G'` inward spurs consistently out of high-speed cruise.
  - **Root Cause of `'S'` Stretched Corner Clipping**: On aspect-stretched phrases (`UNDERSTAND` `44.5x60`, `STOP FEEDING MID` `34.5x50`), `'S'`'s `~66°` mid-bends yielded `cosA = 0.378–0.402 >= 0.35`, dropping out of sharp-corner deceleration. Raising `CornerCosThreshold` to `0.48` (with `CornerPauseMs=26`) protects `'S'`, `'D'`, `'R'`, and `'G'` corners without slowing gentle `~45°` (`cosA >= 0.55`) octagon bevels.
  - **Short Independent Crossbars & Endpoint Dwell Trimming**: Lowered `EndRetraceMinSegPx` (`18.0 -> 14.0 px`) so compact `E`/`F` crossbars (`17.25 px` in `STOP FEEDING MID`) retain selective retrace, and trimmed redundant stationary holds already covered by `14 px` landing + retrace movement (`EndDwellMs` `36 -> 30 ms`, `EndRetracePreDwellMs` `20 -> 14 ms`, `EndRetracePostDwellMs` `12 -> 8 ms`) — making `IIII`/`HHHH`/`KKKK`/`TTTT`/`AAAA`/`I HAVE A BIG DICK` equal or `-0.6%..-3.9%` faster than the production control while investing cleanly into `'B'`/`'D'`/`'G'`/`'S'` (`835–862 px/s` straight speed preserved).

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
