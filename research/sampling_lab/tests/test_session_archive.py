import csv
import json
import subprocess
import sys
import tempfile
import unittest
import zipfile
from pathlib import Path, PurePosixPath


FIXTURE = str(Path(sys.argv.pop(1)).resolve())


class SessionArchiveTests(unittest.TestCase):
    def test_full_and_partial_archives(self):
        with tempfile.TemporaryDirectory() as temp:
            for mode in ("cancel", "focus", "targeted", "pilot-fail", "quality-fail", "no-capture"):
                capture_ok = mode != "no-capture"
                targeted = mode not in {"cancel", "focus"}
                with self.subTest(mode=mode):
                    root = Path(temp) / mode
                    subprocess.run([FIXTURE, str(root), mode], check=True, timeout=120)
                    archive, = root.glob("*.zip")
                    with zipfile.ZipFile(archive) as z:
                        self.assertIsNone(z.testzip())
                        names = z.namelist()
                        self.assertEqual(len(names), len(set(names)))
                        for name in names:
                            self.assertFalse(PurePosixPath(name).is_absolute())
                            self.assertNotIn("..", PurePosixPath(name).parts)
                            self.assertNotIn("\\", name)
                            self.assertNotIn(":", name)
                            self.assertNotIn(PurePosixPath(name).suffix.lower(), {".dem", ".zip"})
                        self.assertTrue({"SUMMARY.md", "FINDINGS.json"}.issubset(names))
                        self.assertEqual("baseline.png" in names, capture_ok)
                        if targeted:
                            self.assertTrue({
                                "SAMPLING_MODEL_REPORT.md", "MODEL_COMPARISON.csv", "RECOMMENDED_FOLLOWUP.md",
                                "SAMPLING_INTERVAL_CURVES.csv", "MODEL_PREDICTIONS.csv", "MODEL_TRIAL_ERRORS.csv",
                            }.issubset(names))
                        csv_name, = (name for name in names if name.endswith("_events.csv"))
                        session_name, = (name for name in names if name.endswith("_session.json"))
                        rows = list(csv.DictReader(z.read(csv_name).decode("utf-8-sig").splitlines()))
                        session = json.loads(z.read(session_name))
                        self.assertIn("SYNTHETIC OFFLINE FIXTURE", session["environment"]["notes"])
                        findings = json.loads(z.read("FINDINGS.json"))
                        self.assertIsNone(findings["replay"])
                        visual = findings["visual_and_timing"]
                        self.assertEqual(len(visual["trials"]), len(session["trials"]))
                        expected = {"targeted": 40, "pilot-fail": 0, "quality-fail": 2, "no-capture": 0}.get(mode, 1)
                        usable = 0 if mode in {"quality-fail", "pilot-fail", "no-capture"} else expected
                        self.assertEqual(visual["usable_visual_trials"], usable)
                        self.assertIn(b"Synthetic fixture only", z.read("SUMMARY.md"))
                        trials = {int(row["trial_id"]) for row in rows}
                        status = dict(line.split("=", 1) for line in z.read("session_status.txt").decode().splitlines())
                        self.assertEqual(int(status["completed"]), expected)
                        self.assertEqual(len([t for t in trials if t >= 0]), expected)
                        self.assertEqual(int(status["failed"]), 0)
                        self.assertEqual(int(status["skipped"]), (40 if targeted else 138) - expected)
                        interruption = {"cancel": "cancelled_by_user", "focus": "focus_lost", "pilot-fail": "capture_validation_failed: insufficient_new_ink", "quality-fail": "capture_quality_gate_failed", "no-capture": "capture_validation_failed_invalid_baseline"}
                        self.assertEqual(status["interruption"], interruption.get(mode, ""))
                        if targeted:
                            passes = 2 if mode in {"targeted", "quality-fail"} else 0
                            self.assertEqual(status["validation_passed"], f"{passes}/2")
                            self.assertEqual({t for t in trials if t < 0}, set() if mode == "no-capture" else {-2} if mode == "pilot-fail" else {-2, -1})
                            fade = list(csv.DictReader(z.read("fade_validation.csv").decode().splitlines()))
                            if passes == 2:
                                self.assertEqual([a["status"] for a in fade], ["residual"] * 6 + ["clear"])
                                self.assertEqual(int(fade[-1]["elapsed_ms"]), 10000)
                                self.assertGreaterEqual(int(status["clearing_wait_ms"]), 10150)
                        self.assertTrue(all(int(row["sendinput_result"]) <= 0 for row in rows))
                        self.assertEqual(len(trials), len(session["trials"]))
                        for kind in ("pre.png", "post.png", "intended.png", "intended.svg"):
                            self.assertEqual(sum(n.endswith("_" + kind) for n in names), len(trials))
                        extracted = root / "extracted"
                        z.extractall(extracted)
                        for name in names:
                            if not name.endswith("/"):
                                self.assertEqual((extracted / name).read_bytes(), (archive.with_suffix("") / name).read_bytes())


if __name__ == "__main__":
    unittest.main(verbosity=2)
