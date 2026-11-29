#!/usr/bin/env python3
"""End-to-end unit tests for extract_mapline.py, visual_compare.py, and analyze_sampling_lab.py."""

from __future__ import annotations

import csv
import json
import os
import shutil
import struct
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REPLAY_DIR = ROOT / "replay_analysis"
sys.path.insert(0, str(REPLAY_DIR))

import extract_mapline  # noqa: E402
import visual_compare  # noqa: E402
import analyze_sampling_lab  # noqa: E402


def encode_varint(v: int) -> bytes:
    v &= 0xFFFFFFFFFFFFFFFF
    out = bytearray()
    while True:
        b = v & 0x7F
        v >>= 7
        if v:
            out.append(b | 0x80)
        else:
            out.append(b)
            break
    return bytes(out)


def encode_signed_varint32(v: int) -> bytes:
    return encode_varint(v & 0xFFFFFFFF if v >= 0 else (0x10000000000000000 + v))


def encode_proto_bytes(fn: int, payload: bytes) -> bytes:
    return encode_varint((fn << 3) | 2) + encode_varint(len(payload)) + payload


def encode_proto_varint(fn: int, val: int, signed: bool = False) -> bytes:
    body = encode_signed_varint32(val) if signed else encode_varint(val)
    return encode_varint((fn << 3) | 0) + body


def pack_snappy_uncompressed(data: bytes) -> bytes:
    out = bytearray(encode_varint(len(data)))
    # Literal tag in chunks of <= 60 bytes
    pos = 0
    while pos < len(data):
        chunk = data[pos : pos + 60]
        out.append(((len(chunk) - 1) << 2) | 0)
        out.extend(chunk)
        pos += len(chunk)
    return bytes(out)


class BitWriter:
    def __init__(self) -> None:
        self.bits: list[int] = []

    def write_bits(self, val: int, n: int) -> None:
        for i in range(n):
            self.bits.append((val >> i) & 1)

    def write_u_bit_var(self, val: int) -> None:
        if val < 16:
            self.write_bits(val, 6)
        elif val < 256:
            self.write_bits((val & 0xF) | 16, 6)
            self.write_bits(val >> 4, 4)
        elif val < 4096:
            self.write_bits((val & 0xF) | 32, 6)
            self.write_bits(val >> 4, 8)
        else:
            self.write_bits((val & 0xF) | 48, 6)
            self.write_bits(val >> 4, 28)

    def write_varuint32(self, val: int) -> None:
        for b in encode_varint(val):
            self.write_bits(b, 8)

    def write_bytes(self, data: bytes) -> None:
        for b in data:
            self.write_bits(b, 8)

    def finish(self) -> bytes:
        while len(self.bits) % 8 != 0:
            self.bits.append(0)
        out = bytearray()
        for i in range(0, len(self.bits), 8):
            byte = 0
            for j in range(8):
                byte |= self.bits[i + j] << j
            out.append(byte)
        return bytes(out)


class SamplingLabPythonTests(unittest.TestCase):
    def test_synthetic_pbdems2_extraction_and_analysis(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            tmp = Path(td)

            # 1. Build valid synthetic PBDEMS2 replay with bit-shifted + Snappy-compressed MapLines
            bw = BitWriter()
            # ServerInfo (40) -> tick_interval = 1/30
            si_payload = encode_varint((13 << 3) | 5) + struct.pack("<f", 1.0 / 30.0)
            bw.write_u_bit_var(40)
            bw.write_varuint32(len(si_payload))
            bw.write_bytes(si_payload)

            # Packet 1: net_tick + 3 MapLine events (same tick burst + negative int32 coord!)
            expected_pts = [
                (14860, 5, 5000, 4800, True),
                (14862, 5, -120, 4650, False),
                (14862, 5, -850, 4500, False),  # dt_ticks == 0 burst + negative x
            ]
            # Wrap header + packet chunks
            dem = bytearray(b"PBDEMS2\x00" + b"\x00" * 8)

            def add_outer(cmd: int, tick: int, pb_payload: bytes, compress: bool = False) -> None:
                c = cmd | (64 if compress else 0)
                raw = pack_snappy_uncompressed(pb_payload) if compress else pb_payload
                dem.extend(encode_varint(c))
                dem.extend(encode_varint(tick))
                dem.extend(encode_varint(len(raw)))
                dem.extend(raw)

            # Packet 0 (ServerInfo compressed)
            add_outer(8, 0, encode_proto_bytes(3, bw.finish()), compress=True)

            # Packets with MapLines
            bw2 = BitWriter()
            ml1 = encode_proto_varint(1, 5) + encode_proto_bytes(2, encode_proto_varint(1, 5000, True) + encode_proto_varint(2, 4800, True) + encode_proto_varint(3, 1))
            bw2.write_u_bit_var(478)
            bw2.write_varuint32(len(ml1))
            bw2.write_bytes(ml1)
            add_outer(7, 14860, encode_proto_bytes(3, bw2.finish()), compress=True)

            bw3 = BitWriter()
            for _, pid, x, y, ini in expected_pts[1:]:
                nt = encode_proto_varint(1, 14862)
                bw3.write_u_bit_var(4)
                bw3.write_varuint32(len(nt))
                bw3.write_bytes(nt)
                sub = encode_proto_varint(1, x, True) + encode_proto_varint(2, y, True) + (encode_proto_varint(3, 1) if ini else b"")
                ml = encode_proto_varint(1, pid) + encode_proto_bytes(2, sub)
                bw3.write_u_bit_var(478)
                bw3.write_varuint32(len(ml))
                bw3.write_bytes(ml)
            add_outer(7, 14862, encode_proto_bytes(3, bw3.finish()), compress=False)

            dem_file = tmp / "synthetic_test.dem"
            dem_file.write_bytes(bytes(dem))

            ext = extract_mapline.extract_maplines(str(dem_file))
            self.assertEqual(ext["total_mapline_messages"], 3)
            self.assertAlmostEqual(ext["tick_rate_hz"], 30.0, places=2)
            self.assertEqual([(e["demo_tick"], e["player_id"], e["x"], e["y"], e["initial"]) for e in ext["events"]], expected_pts)
            self.assertEqual(ext["events"][2]["dt_ticks"], 0)
            ml_json = tmp / "ml.json"
            ml_json.write_text(json.dumps(ext), encoding="utf-8")

            # 2. Build matching synthetic session JSON + CSV + synthetic screenshot to test visual_compare & analyze
            sess = {
                "run_id": "py_unit_test",
                "calibration": {"valid": True, "target_rect": {"left": 0, "top": 0, "width": 200, "height": 200}},
                "environment": {"target_fps": 60, "lobby_type": "local_host", "minimap_width_px": 200, "minimap_height_px": 200, "input_transport": "local"},
                "trials": [
                    {
                        "experiment_id": "EXP_C_ZIGZAG",
                        "trial_id": 0,
                        "condition_label": "zig_test",
                        "sweep_param": "zigzag_vertex_interval_ms",
                        "sweep_value": 20.0,
                        "start_timestamp_us": 0.0,
                        "actual_duration_ms": 80.0,
                        "velocity_px_s": 500.0,
                        "event_interval_ms": 10.0,
                        "intended_vertices": [
                            {"stroke_id": 0, "vertex_index": 0, "intended_x": 30, "intended_y": 100, "screen_x": 30, "screen_y": 100, "role": "vertex_start"},
                            {"stroke_id": 0, "vertex_index": 1, "intended_x": 70, "intended_y": 60, "screen_x": 70, "screen_y": 60, "role": "vertex_trough"},
                            {"stroke_id": 0, "vertex_index": 2, "intended_x": 110, "intended_y": 140, "screen_x": 110, "screen_y": 140, "role": "vertex_peak"},
                            {"stroke_id": 0, "vertex_index": 3, "intended_x": 150, "intended_y": 100, "screen_x": 150, "screen_y": 100, "role": "vertex_end"},
                        ],
                    }
                ],
            }
            sess_json = tmp / "py_unit_test_session.json"
            sess_json.write_text(json.dumps(sess), encoding="utf-8")

            events_csv = tmp / "py_unit_test_events.csv"
            with events_csv.open("w", newline="", encoding="utf-8") as f:
                w = csv.writer(f)
                w.writerow([
                    "experiment_id", "trial_id", "stroke_id", "event_id", "event_type",
                    "scheduled_timestamp_us", "actual_timestamp_us", "post_send_timestamp_us",
                    "screen_x", "screen_y", "absolute_x", "absolute_y", "delta_x", "delta_y",
                    "ctrl_state", "lmb_state", "sendinput_result", "scheduling_jitter_us",
                    "actual_interval_us", "actual_displacement_px", "actual_velocity_px_s",
                    "intended_x", "intended_y", "rounding_error_px", "duplicate_coord",
                    "suppressed_duplicate", "point_role", "phase_offset_ms", "batch_order_index", "trial_aborted",
                ])
                w.writerow([
                    "EXP_C_ZIGZAG", 0, 0, 0, "MOVE_DRAW", 10000, 10040, 10050,
                    70, 60, 2000, 2000, 40, -40, 1, 1, 1, 40,
                    10040, 56.57, 5634, 70, 60, 0, 0, 0, "vertex_trough", 0, 0, 0,
                ])

            ref_out = visual_compare.render_reference(sess, tmp / "refs")
            self.assertTrue(Path(ref_out["svg"]).exists())

            from PIL import Image, ImageDraw
            shot = Image.new("RGB", (200, 200), (20, 30, 25))
            d = ImageDraw.Draw(shot)
            # Draw white line along most of zigzag, stopping early before (150, 100) to simulate terminal truncation
            d.line([(30, 100), (70, 60), (110, 140), (130, 120)], fill=(245, 250, 255), width=3)
            shot_path = tmp / "shot.png"
            shot.save(shot_path)

            vcmp = visual_compare.compare_screenshot(sess, str(shot_path), tmp / "vis", capture_delay_s=1.2)
            st0 = vcmp["report"]["trials"][0]["strokes"][0]
            self.assertGreater(st0["missing_terminal_px"], 15.0)
            self.assertEqual(st0["retained_vertex_pct"], 100.0)

            summary = analyze_sampling_lab.analyze_session(
                str(events_csv), str(sess_json), str(ml_json), vcmp["report_json"]
            )
            self.assertEqual(summary["event_count"], 1)
            self.assertTrue(summary["replay_correlation"]["available"])
            md = analyze_sampling_lab.render_markdown_report(summary)
            self.assertIn("Evidence Classification Matrix", md)

    def test_real_local_replay_smoke_if_present(self) -> None:
        real_dem = Path(r"E:\SteamLibrary\steamapps\common\dota 2 beta\game\dota\replays\9108447355.dem")
        if not real_dem.exists():
            self.skipTest("Optional local replay 9108447355.dem not present.")
        ext = extract_mapline.extract_maplines(str(real_dem))
        self.assertEqual(ext["total_mapline_messages"], 89)


if __name__ == "__main__":
    unittest.main(verbosity=2)
