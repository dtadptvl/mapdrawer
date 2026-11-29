#!/usr/bin/env python3
"""
Standalone Dota 2 Source 2 (.dem) MapLine extractor (zero external dependencies).

Decodes PBDEMS2 replay outer frames (EDemoCommands + raw Snappy decompression),
bit-packed inner packet messages (readUBitVar + varuint32), CNETMsg_Tick,
CSVCMsg_ServerInfo, CDOTAUserMsg_MapLine (DOTA_UM_MapLine = 478), and checks
CDOTAClientMsg_MapLine (DOTA_CM_MapLine = 301).

Tested directly against real Valve Dota 2 match replays (e.g., match 9108447355).
See clarity_mapline_poc.md for parser comparison (clarity, manta, Alice, smoke).
"""

from __future__ import annotations

import argparse
import collections
import csv
import json
import math
import os
import struct
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


DOTA_UM_MAPLINE = 478
DOTA_CM_MAPLINE = 301
NET_MSG_TICK = 4
SVC_MSG_SERVER_INFO = 40
DEM_IS_COMPRESSED = 64
DEM_FILE_HEADER = 1
DEM_FILE_INFO = 2
DEM_PACKET = 7
DEM_SIGNON_PACKET = 8
DEM_FULL_PACKET = 13


def read_stream_varint(data: bytes, pos: int) -> Tuple[int, int]:
    b = data[pos]
    if b < 0x80:
        return b, pos + 1
    x = b & 0x7F
    pos += 1
    shift = 7
    while True:
        b = data[pos]
        pos += 1
        x |= (b & 0x7F) << shift
        if b < 0x80:
            return x, pos
        shift += 7


def snappy_decompress(src: bytes) -> bytes:
    """Pure-Python raw Snappy block decompressor for PBDEMS2 demo chunks."""
    pos = 0
    n = len(src)
    ulen = 0
    shift = 0
    while True:
        b = src[pos]
        pos += 1
        ulen |= (b & 0x7F) << shift
        if b < 0x80:
            break
        shift += 7

    out = bytearray()
    while pos < n:
        tag = src[pos]
        pos += 1
        tt = tag & 3
        if tt == 0:
            length = tag >> 2
            if length < 60:
                length += 1
            else:
                nb = length - 59
                length = int.from_bytes(src[pos : pos + nb], "little") + 1
                pos += nb
            out.extend(src[pos : pos + length])
            pos += length
        else:
            if tt == 1:
                length = ((tag >> 2) & 7) + 4
                offset = ((tag & 0xE0) << 3) | src[pos]
                pos += 1
            elif tt == 2:
                length = (tag >> 2) + 1
                offset = int.from_bytes(src[pos : pos + 2], "little")
                pos += 2
            else:
                length = (tag >> 2) + 1
                offset = int.from_bytes(src[pos : pos + 4], "little")
                pos += 4

            if offset == 0 or offset > len(out):
                raise ValueError(f"Invalid snappy offset {offset} at out={len(out)}")
            if offset >= length:
                start = len(out) - offset
                out.extend(out[start : start + length])
            else:
                for _ in range(length):
                    out.append(out[-offset])

    if len(out) != ulen:
        raise ValueError(f"Snappy length mismatch: decoded {len(out)} != expected {ulen}")
    return bytes(out)


class BitReader:
    """LSB-first Source 2 packet bitstream reader supporting readUBitVar and fast skipping."""

    def __init__(self, data: bytes) -> None:
        self.buf = data
        self.size = len(data)
        self.pos = 0
        self.bit_val = 0
        self.bit_count = 0

    def rem_bits(self) -> int:
        return (self.size - self.pos) * 8 + self.bit_count

    def _fill(self, nbits: int) -> None:
        while nbits > self.bit_count and self.pos < self.size:
            self.bit_val |= self.buf[self.pos] << self.bit_count
            self.pos += 1
            self.bit_count += 8

    def peek_bits(self, nbits: int) -> int:
        if nbits > self.bit_count:
            self._fill(nbits)
        return self.bit_val & ((1 << nbits) - 1)

    def skip_bits(self, nbits: int) -> None:
        if nbits > self.bit_count:
            self._fill(nbits)
        self.bit_val >>= nbits
        self.bit_count -= nbits

    def read_u_bit_var(self) -> int:
        v = self.peek_bits(34)
        ret = v & 0x3F
        flag = ret & 0x30
        if flag == 16:
            self.skip_bits(10)
            return (ret & 15) | ((v >> 6) & 0xF) << 4
        if flag == 32:
            self.skip_bits(14)
            return (ret & 15) | ((v >> 6) & 0xFF) << 4
        if flag == 48:
            self.skip_bits(34)
            return (ret & 15) | ((v >> 6) & 0xFFFFFFF) << 4
        self.skip_bits(6)
        return ret

    def read_varuint32(self) -> int:
        v = self.peek_bits(40)
        x = 0
        for i in range(5):
            b = (v >> (8 * i)) & 0xFF
            x |= (b & 0x7F) << (7 * i)
            if not (b & 0x80):
                self.skip_bits(8 * (i + 1))
                return x
        self.skip_bits(40)
        return x

    def read_bytes(self, nbytes: int) -> bytes:
        if nbytes == 0:
            return b""
        if (self.bit_count & 7) == 0:
            if self.bit_count:
                self.pos -= self.bit_count >> 3
                self.bit_val = 0
                self.bit_count = 0
            out = self.buf[self.pos : self.pos + nbytes]
            self.pos += nbytes
            return out
        bit_pos = self.pos * 8 - self.bit_count
        byte_idx = bit_pos >> 3
        shift = bit_pos & 7
        raw = int.from_bytes(self.buf[byte_idx : byte_idx + nbytes + 1], "little")
        out = ((raw >> shift) & ((1 << (8 * nbytes)) - 1)).to_bytes(nbytes, "little")
        end_idx = byte_idx + nbytes
        self.bit_val = self.buf[end_idx] >> shift
        self.bit_count = 8 - shift
        self.pos = end_idx + 1
        return out

    def skip_bytes(self, nbytes: int) -> None:
        if nbytes == 0:
            return
        if (self.bit_count & 7) == 0:
            if self.bit_count:
                self.pos -= self.bit_count >> 3
                self.bit_val = 0
                self.bit_count = 0
            self.pos += nbytes
            return
        bit_pos = self.pos * 8 - self.bit_count + nbytes * 8
        byte_idx = bit_pos >> 3
        shift = bit_pos & 7
        if shift == 0:
            self.pos = byte_idx
            self.bit_val = 0
            self.bit_count = 0
        else:
            self.bit_val = self.buf[byte_idx] >> shift
            self.bit_count = 8 - shift
            self.pos = byte_idx + 1


def decode_proto_fields(data: bytes) -> List[Tuple[int, int, Any]]:
    pos = 0
    n = len(data)
    fields: List[Tuple[int, int, Any]] = []
    while pos < n:
        tag, pos = read_stream_varint(data, pos)
        fn = tag >> 3
        wt = tag & 7
        if wt == 0:
            val, pos = read_stream_varint(data, pos)
            fields.append((fn, wt, val))
        elif wt == 2:
            ln, pos = read_stream_varint(data, pos)
            fields.append((fn, wt, data[pos : pos + ln]))
            pos += ln
        elif wt == 1:
            fields.append((fn, wt, data[pos : pos + 8]))
            pos += 8
        elif wt == 5:
            fields.append((fn, wt, data[pos : pos + 4]))
            pos += 4
        else:
            break
    return fields


def to_int32(u: int) -> int:
    u &= 0xFFFFFFFF
    return u - 0x100000000 if u >= 0x80000000 else u


def decode_mapline_submsg(raw: bytes) -> Tuple[Optional[int], Optional[int], bool]:
    x = y = None
    initial = False
    for mf, mwt, mv in decode_proto_fields(raw):
        if mf == 1 and mwt == 0:
            x = to_int32(mv)
        elif mf == 2 and mwt == 0:
            y = to_int32(mv)
        elif mf == 3 and mwt == 0:
            initial = bool(mv)
    return x, y, initial


def extract_maplines(dem_path: str) -> Dict[str, Any]:
    data = Path(dem_path).read_bytes()
    if len(data) < 16 or data[:8] != b"PBDEMS2\x00":
        raise ValueError(f"Not a valid Source 2 PBDEMS2 replay: {dem_path} (magic={data[:8]!r})")

    pos = 16
    n = len(data)
    header_info: Dict[str, Any] = {}
    file_info: Dict[str, Any] = {}
    server_tick_interval: Optional[float] = None
    raw_events: List[Dict[str, Any]] = []
    tick_msg_counter: Dict[int, int] = collections.Counter()

    while pos < n:
        cmd, pos = read_stream_varint(data, pos)
        raw_tick, pos = read_stream_varint(data, pos)
        size, pos = read_stream_varint(data, pos)
        payload = data[pos : pos + size]
        pos += size

        mtype = cmd & ~DEM_IS_COMPRESSED
        compressed = bool(cmd & DEM_IS_COMPRESSED)
        demo_tick = 0 if raw_tick == 0xFFFFFFFF else raw_tick

        if mtype not in (DEM_FILE_HEADER, DEM_FILE_INFO, DEM_PACKET, DEM_SIGNON_PACKET, DEM_FULL_PACKET):
            continue
        if compressed:
            payload = snappy_decompress(payload)

        if mtype == DEM_FILE_HEADER:
            for fn, wt, v in decode_proto_fields(payload):
                if fn == 3 and wt == 2:
                    header_info["server_name"] = v.decode("utf-8", "replace")
                elif fn == 4 and wt == 2:
                    header_info["client_name"] = v.decode("utf-8", "replace")
                elif fn == 5 and wt == 2:
                    header_info["map_name"] = v.decode("utf-8", "replace")
                elif fn == 11 and wt == 2:
                    header_info["demo_version_name"] = v.decode("utf-8", "replace")
                elif fn == 13 and wt == 0:
                    header_info["build_num"] = int(v)
                elif fn == 14 and wt == 2:
                    header_info["game"] = v.decode("utf-8", "replace")
        elif mtype == DEM_FILE_INFO:
            for fn, wt, v in decode_proto_fields(payload):
                if fn == 1 and wt == 5:
                    file_info["playback_time_s"] = struct.unpack("<f", v)[0]
                elif fn == 2 and wt == 0:
                    file_info["playback_ticks"] = int(v)
                elif fn == 3 and wt == 0:
                    file_info["playback_frames"] = int(v)
        else:
            pkt_data = None
            if mtype in (DEM_PACKET, DEM_SIGNON_PACKET):
                for fn, wt, v in decode_proto_fields(payload):
                    if fn == 3 and wt == 2:
                        pkt_data = v
            elif mtype == DEM_FULL_PACKET:
                for fn, wt, v in decode_proto_fields(payload):
                    if fn == 2 and wt == 2:
                        for fn2, wt2, v2 in decode_proto_fields(v):
                            if fn2 == 3 and wt2 == 2:
                                pkt_data = v2

            if pkt_data:
                br = BitReader(pkt_data)
                cur_net_tick: Optional[int] = None
                while br.rem_bits() >= 8:
                    t = br.read_u_bit_var()
                    msz = br.read_varuint32()
                    if t in (NET_MSG_TICK, SVC_MSG_SERVER_INFO, DOTA_UM_MAPLINE, DOTA_CM_MAPLINE):
                        body = br.read_bytes(msz)
                        if t == NET_MSG_TICK:
                            for fn, wt, v in decode_proto_fields(body):
                                if fn == 1 and wt == 0:
                                    cur_net_tick = int(v)
                        elif t == SVC_MSG_SERVER_INFO:
                            for fn, wt, v in decode_proto_fields(body):
                                if fn == 13 and wt == 5:
                                    server_tick_interval = struct.unpack("<f", v)[0]
                        elif t == DOTA_UM_MAPLINE:
                            pid = -1
                            x = y = None
                            initial = False
                            for fn, wt, v in decode_proto_fields(body):
                                if fn == 1 and wt == 0:
                                    pid = to_int32(v)
                                elif fn == 2 and wt == 2:
                                    x, y, initial = decode_mapline_submsg(v)
                            widx = tick_msg_counter[demo_tick]
                            tick_msg_counter[demo_tick] += 1
                            raw_events.append(
                                {
                                    "sequence_index": len(raw_events),
                                    "source_msg": "CDOTAUserMsg_MapLine",
                                    "demo_tick": demo_tick,
                                    "net_tick": cur_net_tick,
                                    "within_tick_order": widx,
                                    "player_id": pid,
                                    "x": x,
                                    "y": y,
                                    "initial": initial,
                                }
                            )
                        elif t == DOTA_CM_MAPLINE:
                            x = y = None
                            initial = False
                            for fn, wt, v in decode_proto_fields(body):
                                if fn == 1 and wt == 2:
                                    x, y, initial = decode_mapline_submsg(v)
                            widx = tick_msg_counter[demo_tick]
                            tick_msg_counter[demo_tick] += 1
                            raw_events.append(
                                {
                                    "sequence_index": len(raw_events),
                                    "source_msg": "CDOTAClientMsg_MapLine",
                                    "demo_tick": demo_tick,
                                    "net_tick": cur_net_tick,
                                    "within_tick_order": widx,
                                    "player_id": -1,
                                    "x": x,
                                    "y": y,
                                    "initial": initial,
                                }
                            )
                    else:
                        br.skip_bytes(msz)

    tick_interval_s = server_tick_interval
    if not tick_interval_s and file_info.get("playback_time_s") and file_info.get("playback_ticks"):
        tick_interval_s = file_info["playback_time_s"] / float(file_info["playback_ticks"])
    if not tick_interval_s or tick_interval_s <= 0:
        tick_interval_s = 1.0 / 30.0

    # Derive stroke IDs, consecutive diffs per player/stroke, and per-player coordinate step quanta
    last_by_player: Dict[int, Dict[str, Any]] = {}
    stroke_counter: Dict[int, int] = collections.Counter()
    player_nonzero_deltas: Dict[int, List[int]] = collections.defaultdict(list)

    for ev in raw_events:
        pid = ev["player_id"]
        ev["tick_interval_s"] = round(tick_interval_s, 8)
        ev["replay_timestamp_s"] = round(ev["demo_tick"] * tick_interval_s, 6)

        prev = last_by_player.get(pid)
        is_new_stroke = ev["initial"] or prev is None or (ev["demo_tick"] - prev["demo_tick"] > 30)
        if is_new_stroke:
            stroke_counter[pid] += 1
            ev["stroke_id"] = stroke_counter[pid] - 1
            ev["dt_ticks"] = None
            ev["dt_ms"] = None
            ev["dx"] = None
            ev["dy"] = None
            ev["dist_map_units"] = None
        else:
            ev["stroke_id"] = prev["stroke_id"]
            dt_ticks = ev["demo_tick"] - prev["demo_tick"]
            ev["dt_ticks"] = dt_ticks
            ev["dt_ms"] = round(dt_ticks * tick_interval_s * 1000.0, 3)
            dx = (ev["x"] - prev["x"]) if (ev["x"] is not None and prev["x"] is not None) else 0
            dy = (ev["y"] - prev["y"]) if (ev["y"] is not None and prev["y"] is not None) else 0
            ev["dx"] = dx
            ev["dy"] = dy
            ev["dist_map_units"] = round(math.hypot(dx, dy), 2)
            if abs(dx) > 0:
                player_nonzero_deltas[pid].append(abs(dx))
            if abs(dy) > 0:
                player_nonzero_deltas[pid].append(abs(dy))

        last_by_player[pid] = ev

    # Estimate each player's minimal single-pixel map-unit quantum (handles rounding jitter +-1)
    player_summary: Dict[str, Any] = {}
    for pid, vals in sorted(player_nonzero_deltas.items()):
        small = min(vals) if vals else None
        # Refine estimate across all step clusters close to small integer multiples
        if small:
            cands = [v for v in vals if v <= small * 1.15]
            quantum = round(sum(cands) / len(cands), 3)
        else:
            quantum = None
        p_events = [e for e in raw_events if e["player_id"] == pid]
        for e in p_events:
            if quantum and e["dx"] is not None:
                e["est_pixel_dx"] = round(e["dx"] / quantum, 2)
                e["est_pixel_dy"] = round(e["dy"] / quantum, 2)
            else:
                e["est_pixel_dx"] = None
                e["est_pixel_dy"] = None
        same_tick_bursts = sum(1 for e in p_events if e["dt_ticks"] == 0)
        player_summary[str(pid)] = {
            "point_count": len(p_events),
            "stroke_count": stroke_counter[pid],
            "min_step_quantum_units": quantum,
            "same_tick_zero_dt_count": same_tick_bursts,
        }

    # Include players with only 1-point strokes
    for ev in raw_events:
        pid_key = str(ev["player_id"])
        if pid_key not in player_summary:
            player_summary[pid_key] = {
                "point_count": sum(1 for e in raw_events if e["player_id"] == ev["player_id"]),
                "stroke_count": stroke_counter[ev["player_id"]],
                "min_step_quantum_units": None,
                "same_tick_zero_dt_count": 0,
            }
            ev.setdefault("est_pixel_dx", None)
            ev.setdefault("est_pixel_dy", None)

    return {
        "schema_version": "mapline_extract_1",
        "replay_file": str(Path(dem_path).resolve()),
        "header": header_info,
        "file_info": file_info,
        "tick_interval_s": tick_interval_s,
        "tick_rate_hz": round(1.0 / tick_interval_s, 3),
        "total_mapline_messages": len(raw_events),
        "player_summary": player_summary,
        "caveats": [
            "SourceTV outer DEM_Packet frames typically step by 2 simulation ticks (66.67 ms at 30 Hz tick rate).",
            "Multiple CDOTAUserMsg_MapLine events frequently share the same demo_tick (dt_ticks == 0 bursts).",
            "Do not interpret SourceTV packet cadence as client minimap sampling interval directly.",
        ],
        "events": raw_events,
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="Extract Dota 2 MapLine messages from a Source 2 .dem replay.")
    ap.add_argument("dem_file", help="Path to Dota 2 .dem replay file")
    ap.add_argument("--out-dir", default="", help="Directory for extracted CSV & JSON (defaults to replay dir)")
    args = ap.parse_args()

    res = extract_maplines(args.dem_file)
    dem_path = Path(args.dem_file)
    out_dir = Path(args.out_dir) if args.out_dir else dem_path.parent
    out_dir.mkdir(parents=True, exist_ok=True)
    stem = dem_path.stem

    json_path = out_dir / f"{stem}_maplines.json"
    csv_path = out_dir / f"{stem}_maplines.csv"

    json_path.write_text(json.dumps(res, indent=2), encoding="utf-8")

    cols = [
        "sequence_index",
        "source_msg",
        "demo_tick",
        "net_tick",
        "within_tick_order",
        "tick_interval_s",
        "replay_timestamp_s",
        "player_id",
        "stroke_id",
        "initial",
        "x",
        "y",
        "dx",
        "dy",
        "dist_map_units",
        "dt_ticks",
        "dt_ms",
        "est_pixel_dx",
        "est_pixel_dy",
    ]
    with csv_path.open("w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=cols)
        w.writeheader()
        for row in res["events"]:
            w.writerow({k: row.get(k, "") for k in cols})

    print(f"Replay: {dem_path.name}")
    print(f"  Tick rate: {res['tick_rate_hz']} Hz (dt={res['tick_interval_s']*1000:.3f} ms)")
    print(f"  Extracted MapLine events: {res['total_mapline_messages']}")
    for pid, pinfo in res["player_summary"].items():
        print(f"  Player {pid}: {pinfo}")
    print(f"  JSON: {json_path}")
    print(f"  CSV:  {csv_path}")
    if res["total_mapline_messages"] == 0:
        print("  NOTE: 0 MapLine messages found in this demo. If players drew in a private lobby without SourceTV MapLine recording, use visual_compare.py.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
