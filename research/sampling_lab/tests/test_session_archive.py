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
            for mode in ("full", "invalid", "cancel", "focus"):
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
                        self.assertEqual("baseline.png" in names, mode != "invalid")
                        csv_name, = (name for name in names if name.endswith("_events.csv"))
                        session_name, = (name for name in names if name.endswith("_session.json"))
                        rows = list(csv.DictReader(z.read(csv_name).decode("utf-8-sig").splitlines()))
                        session = json.loads(z.read(session_name))
                        self.assertIn("SYNTHETIC OFFLINE FIXTURE", session["environment"]["notes"])
                        findings = json.loads(z.read("FINDINGS.json"))
                        self.assertIsNone(findings["replay"])
                        visual = findings["visual_and_timing"]
                        self.assertEqual(len(visual["trials"]), len(session["trials"]))
                        self.assertEqual(visual["usable_visual_trials"], 0 if mode == "invalid" else len(session["trials"]))
                        for trial in visual["trials"]:
                            if mode == "invalid":
                                self.assertTrue(trial["visual_exclusion"])
                            else:
                                self.assertGreater(trial["completeness_ratio"], 0.9)
                        self.assertIn(b"Synthetic fixture only", z.read("SUMMARY.md"))
                        trials = {row["trial_id"] for row in rows}
                        status = dict(line.split("=", 1) for line in z.read("session_status.txt").decode().splitlines())
                        self.assertEqual(int(status["completed"]), len(trials))
                        self.assertEqual(int(status["failed"]), 0)
                        self.assertEqual(int(status["skipped"]), 138 - len(trials))
                        self.assertEqual(status["interruption"], {"cancel": "cancelled_by_user", "focus": "focus_lost"}.get(mode, ""))
                        captures = list(csv.DictReader(z.read("capture_timestamps.csv").decode().splitlines()))
                        self.assertEqual(len(captures), 1 + 2 * len(trials))
                        capture_ok = mode != "invalid"
                        self.assertTrue(all(c["valid"] == str(int(capture_ok)) for c in captures))
                        self.assertTrue(all((int(c["qpc_ticks"]) > 0) == capture_ok for c in captures))
                        self.assertTrue(all(int(row["sendinput_result"]) <= 0 for row in rows))
                        self.assertEqual(len(trials), len(session["trials"]))
                        self.assertEqual(len(trials), 138 if mode in {"full", "invalid"} else 1)
                        for kind in ("pre.png", "post.png", "intended.png", "intended.svg"):
                            missing_capture = mode == "invalid" and kind in {"pre.png", "post.png"}
                            self.assertEqual(sum(n.endswith("_" + kind) for n in names), 0 if missing_capture else len(trials))
                        extracted = root / "extracted"
                        z.extractall(extracted)
                        for name in names:
                            if not name.endswith("/"):
                                self.assertEqual((extracted / name).read_bytes(), (archive.with_suffix("") / name).read_bytes())


if __name__ == "__main__":
    unittest.main(verbosity=2)
