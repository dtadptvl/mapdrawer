# Minimap sampling: evidence and limits

For setup, controls, session duration and result files, use the [Sampling Lab operator guide](../research/sampling_lab/README.md). The default study automatically collects visual evidence in a private lobby. A replay is optional.

## Historical replay result

The earlier study of `9108447355.dem` recovered 89 `DOTA_UM_MapLine` (478) messages from players 0, 4, 5 and 9, including stroke starts (`initial=true`) and continuations. Its replay header gives about 30 ticks/s (107498 ticks in 3583.27 s); outer packets typically span two ticks. Two or three messages occur at the same recorded tick in several places, including tick 14870. A replay tick is therefore not a one-point bin and intervals between replay messages cannot identify the client sampling clock. The replay is **not** a run of the current lab.

Observed per-player coordinate step sizes clustered near 48, 54.5 and 72.86 world units. This is consistent with quantization on different minimap pixel grids, not proof of the players’ HUD sizes or a universal distance threshold. A new replay must be matched to the study, player and strokes before drawing trial-specific conclusions.

## Sampling interval hypothesis

The v0.2 session `SamplingLab_Results_20261129_044234_480Z.zip` recorded 138 completed trials, 8,384 submitted events and 113 usable visual trials at 226 × 231 px. Residual ink excluded 25 trials. A separate visual fit favored 38 ms over 33 ms and 40 ms; it did not establish an internal 25 Hz clock. The v0.3 targeted study tests that hypothesis with unchanged geometry across the primary timing sweep and compares models on held-out trials and patterns. A ranking that changes with alignment, rendering assumptions, or the validation split is tentative.

## How to interpret a new session

- **Timing:** Compare scheduled event times with actual sender timestamps. Scheduler jitter measures delivery attempts on this machine, not Dota’s consumption time. An offline fixture can validate analysis and packaging but cannot measure the game.
- **Geometry:** Compare endpoints and zigzag peaks in the intended path with the clean and post-trial crops. Similar coverage on a straight line can result from very different sample counts. Look for repeated differences between matched conditions, not just the best image.
- **Alternative explanations:** Moving HUD elements, fading ink, foreground loss and a shifted calibration can all mimic a missing or extra segment. Exclude unusable trials and retain their failure reasons. A missing replay, failed capture or aborted trial is not evidence of zero accepted points.
- **Environment:** FPS targets, host type and transport describe conditions; they do not measure actual frame times or latency. Vary one condition at a time and keep minimap geometry fixed. Do not pool different environments as independent repetitions of one condition.

Earlier interactive glyph comparisons favored the combined landing/retrace profile over stationary dwell alone. Those comparisons do not isolate the causal mechanism. The client sampling interval, distance threshold, duplicate-coordinate handling, safe transition gaps and sustained rate limits remain unresolved without matched live evidence. No production timing change follows from a synthetic test or a single visual comparison.
