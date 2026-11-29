# MapDrawer Sampling Lab v0.3.1

The lab sends scheduled mouse and keyboard input to Dota 2 and records what appears on the minimap. It runs separately from `MapDrawer.exe`. Use it only in a private empty lobby or Demo Hero, never in public matchmaking.

## Run a session

For a source checkout on Windows, run `research\sampling_lab\build_sampling_lab.bat`, then `research\sampling_lab\run_sampling_lab.bat`. A prebuilt `MapDrawerSamplingLab.exe` can be launched directly.

1. Start Dota 2 in a private session. Leave an unobstructed minimap visible, preferably in borderless or windowed mode. Launch `MapDrawerSamplingLab.exe`.
2. Check the calibration and timer status. If calibration is missing or the rectangle no longer matches the drawable minimap, select **Calibrate…**, focus Dota and drag across the drawable area. **Validate timer** runs a timing check without sending input.
3. Check the private-lobby confirmation, focus Dota and press **Ctrl+Alt+F9** once. **Run All Experiments** can also arm the run before switching to Dota. Keep Dota focused and leave the mouse alone. Progress identifies the current experiment and shows an ETA. **Esc**, **F10**, or **Cancel** stops or disarms the run; loss of game focus also interrupts an active run. Keep default settings for a first run; other settings are in **Advanced Mode…**.
4. At completion choose **Latest Report** for `SUMMARY.md` or **Open Results Folder** to find all evidence, including `FINDINGS.json`. Keep the session directory or ZIP, not just the summary: trial images and input traces let another reader check a reported effect. Review captures and metadata before sharing.
5. Optional: choose **Import Replay…** and select a `.dem` from the same lobby session if one exists. Replay evidence supplements the automatic visual report; no replay, manual screenshot, or Python installation is needed to run the default study.

## Duration and saved evidence

The default measures fade and validates capture using two separate strokes, then runs 40 zigzag trials: five each at 30, 33.33, 38, 40, 45, 50, 55, and 60 ms. The measured fade delay and before/after subtraction determine isolation. Failed validation, two consecutive unusable results, or a third unusable result stop the run and preserve a diagnostic ZIP. See `fade_validation.csv` and `session_status.txt`. Use the live ETA after fade validation. The 534-trial **Sampling Interval Identification** and the **Comprehensive Suite (v0.2)** remain opt-in under Advanced Mode; select the suite and click **Back** before using the hotkey.

By default, `sampling_lab_runs` beside `MapDrawerSamplingLab.exe` contains `SamplingLab_Results_<timestamp>.zip` and an unpacked session directory of the same name. Compare `baseline.png`, then `trial_<id>_pre.png` and `_post.png` with `_intended.svg` or `_intended.png`; `_overlay.png` shows the comparison when available. Use the `*_events.csv` and `*_session.json` files to check trial identity, order and timing. A partial session can also produce an archive: verify completion before quoting a result.

## Reading the results

| Evidence | What it measures | What it cannot establish |
|---|---|---|
| Scheduled events and QPC trace | Intended event spacing and actual sender timing; compare timing error across trials | A successful send is not proof that Dota sampled, drew or broadcast the point. |
| Before/after minimap crops | Visible path coverage, missing endpoints or peaks relative to the intended geometry | A line joins points: the number of lit pixels is not a count of accepted input events. Moving icons, old ink, fading, occlusion and miscalibration can change those pixels too. |
| Replay MapLine messages | Recorded points and stroke starts grouped by player and replay tick | A replay tick timestamps a packet, not an individual input. Missing messages or an unrelated replay do not prove rejection. |

Check the images and usable trial count before comparing conditions. A failed or contaminated capture is missing evidence, not zero coverage. Environment labels describe the session; they do not prove achieved frame rate or network latency. Repeat a suspected effect in the same calibration and environment before generalizing. See the [research notes](../../docs/sampling-research.md) for historical observations and open questions.

## Experiment families

Start with `SUMMARY.md` and `SAMPLING_MODEL_REPORT.md`; inspect `MODEL_COMPARISON.csv`, the per-trial predictions, and `RECOMMENDED_FOLLOWUP.md` before choosing a candidate. The historical **38–40 ms** fit is a hypothesis, not a timing constant. A periodic model, distance filtering, event coalescing, and other rules can leave similar marks. Compare out-of-sample performance and uncertainty rather than picking the smallest training error. FPS and lobby comparisons require separate runs; replay tick spacing is never the client sampling period.
