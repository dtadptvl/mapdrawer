# MapDrawer Sampling Lab (`MapDrawerSamplingLab.exe`)

Standalone Win32 research instrument designed to empirically measure and characterize Dota 2's minimap drawing input sampling, distance/time filtering, endpoint registration, zigzag resolution, stroke transitions, and environmental effects.

- **Does NOT alter production `MapDrawer.exe` behavior.**
- **Uses raw, deterministic movement schedules** (`SendInput` tagged via `md::selfInputExtraInfo()` for Parsec/DeskIn remote compatibility) with high-resolution `QueryPerformanceCounter` logging buffered in memory and exported to CSV/JSON after each run.

## Directory Layout

- `src/` — Core QPC scheduler, raw Experiments A–G & matrix builders, CSV/JSON trace logger, and native Win32 GUI.
- `tests/` — C++ unit tests (`sampling_lab_tests.cpp`) and Python replay/analysis tests (`test_replay_and_analysis.py`).
- `replay_analysis/` — Zero-dependency Python Source 2 `.dem` `MapLine` extractor (`extract_mapline.py`), visual reference & screenshot comparator (`visual_compare.py`), offline analyzer (`analyze_sampling_lab.py`), and parser comparison notes (`clarity_mapline_poc.md`).
- `build_sampling_lab.bat` / `run_sampling_lab.bat` — Standalone build and launch scripts.

## Quick-Start Protocol (Recommended Initial Batch)

Use a **private empty lobby or Demo Hero** — never public matchmaking.

1. Launch Dota 2 (private lobby) and `MapDrawerSamplingLab.exe`.
2. Click **Validate QPC Timer** first (offline, sends no input) to confirm OS timer jitter (typically P95 < 150 µs on Windows with `timeBeginPeriod(1)`).
3. Click **Calibrate in Dota 2** (if not already auto-loaded read-only from `MapDrawer`'s `config.ini`), left-drag across the minimap, and verify pixel dimensions.
4. Set **Experiment G Environment Metadata** (`Target FPS`, `Local Host` vs `Hosted Private Lobby`, `Transport`: `Local`/`Parsec`/`DeskIn`).
5. Click **Quick-Start (~45s)** (or select an individual Experiment A–G + single-variable Sweep).
6. Focus Dota 2 and press **`Ctrl + Alt + F9`** to run.
   - **Focus Safety:** Stops immediately if Dota 2 loses focus.
   - **Emergency Stop:** Press **`Esc`** or **`F10`** anytime to abort immediately and release `LMB` + `Ctrl`.
7. **Evidence Collection Options:**
   - **Visual Fallback (Recommended in single-player local demo/lobby):** Immediately after batch completion (within <2s to avoid fadeout), take a PNG screenshot (`Win+Shift+S` or Steam F12) and run:
     ```bat
     python replay_analysis\visual_compare.py render-ref --session <run_session.json> --out-dir report_out
     python replay_analysis\visual_compare.py compare --session <run_session.json> --screenshot <shot.png> --capture-delay-s 1.5 --out-dir report_out
     ```
   - **SourceTV / Replay Path:** If testing in a SourceTV-recorded match or lobby replay (`.dem`), extract accepted server MapLine messages with:
     ```bat
     python replay_analysis\extract_mapline.py <match.dem> --out-dir report_out
     ```
8. Generate combined statistical & model comparison report:
   ```bat
   python replay_analysis\analyze_sampling_lab.py --events <run_events.csv> --session <run_session.json> --maplines report_out\<match>_maplines.json --visual report_out\visual_compare_report.json --out-dir report_out
   ```

## Experiment Matrix Reference

| Experiment | Purpose | Isolated Variables |
|---|---|---|
| **Exp A** | Constant Velocity Straight Lines | Orientation, direction, length, velocity (`100..1200 px/s`), event interval (`2..60 ms`) |
| **Exp B** | Time vs Distance Filtering | Constant velocity + varying interval vs constant displacement + varying interval; duplicate coord flag |
| **Exp C** | Zigzag Frequency Sweep | Triangular/sawtooth pitch, amplitude, vertex interval (`5..70 ms`), event interval, vertex dwell, random phase |
| **Exp D** | Endpoint Registration | Immediate release, stationary dwell (`10..100 ms`), landing zone (`4..20 px`), retrace (`2..8 px`), matched duration, repeated identical coords |
| **Exp E** | Stroke Init & Termination | Isolated sweeps of `CtrlDown`, `LMBDown`, `InitMove`, `FinalMove->LMBUp`, `LMBUp->CtrlUp`, `PenUpMove`, gap, held Ctrl |
| **Exp F** | Sustained Drawing Behavior | Bounded sequence up to 48 strokes + rest pauses to distinguish throttling vs stroke fade |
| **Exp G** | Environment Benchmark | FPS (`20, 30, 60, 120, 200`), local vs hosted lobby, ping, minimap px, window mode, Local vs Parsec/DeskIn |
