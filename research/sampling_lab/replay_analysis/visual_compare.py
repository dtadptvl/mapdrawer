#!/usr/bin/env python3
"""
Visual fallback methodology tool for MapDrawer Sampling Lab.

Supports:
  1. Generating intended geometry reference SVG & PNG diagrams from session JSON
     (strictly labeled as intended geometry, not guaranteed game output).
  2. Comparing user-captured minimap screenshots against intended geometry:
     - Accounts for stroke thickness, antialiasing, coordinate crop, and fading timing.
     - Measures stroke completeness, missing head/tail length, endpoint error,
       zigzag vertex retention / amplitude ratio, and unintended pen-up connectors.
     - Refuses to guess discrete point counts from perfectly straight lines alone.
"""

from __future__ import annotations

import argparse
import json
import math
import os
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


def load_session(path: str) -> Dict[str, Any]:
    return json.loads(Path(path).read_text(encoding="utf-8"))


def render_reference(session: Dict[str, Any], out_dir: Path, scale: int = 3) -> Dict[str, str]:
    out_dir.mkdir(parents=True, exist_ok=True)
    cal = session.get("calibration", {})
    tr = cal.get("target_rect", {"left": 0, "top": 0, "width": 240, "height": 240})
    w = max(64, int(tr.get("width", 240)))
    h = max(64, int(tr.get("height", 240)))
    ox = int(tr.get("left", 0))
    oy = int(tr.get("top", 0))

    trials = session.get("trials", [])
    # Build clean vector SVG
    svg_lines = [
        f'<svg xmlns="http://www.w3.org/2000/svg" width="{w*scale}" height="{h*scale}" viewBox="0 0 {w} {h}">',
        f'  <rect width="{w}" height="{h}" fill="#14181f"/>',
        f'  <rect x="14" y="14" width="{max(4, w-28)}" height="{max(4, h-28)}" fill="none" stroke="#3c6e47" stroke-width="0.8" stroke-dasharray="3,3"/>',
        f'  <text x="6" y="11" fill="#ffd460" font-family="monospace" font-size="7">INTENDED GEOMETRY REFERENCE ({len(trials)} trials) - NOT GAME OUTPUT</text>',
    ]

    palette = ["#50e1ff", "#ffaa44", "#88ff88", "#ff77aa", "#d099ff", "#ffee66", "#66ffd9"]
    for ti, trial in enumerate(trials[:21]):
        verts = trial.get("intended_vertices", [])
        strokes_by_id: Dict[int, List[Tuple[float, float, str]]] = {}
        for v in verts:
            sid = int(v.get("stroke_id", 0))
            x = float(v.get("intended_x", v.get("screen_x", ox))) - ox
            y = float(v.get("intended_y", v.get("screen_y", oy))) - oy
            strokes_by_id.setdefault(sid, []).append((x, y, str(v.get("role", ""))))
        color = palette[ti % len(palette)]
        op = "0.95" if ti < 7 else "0.35"
        for sid, pts in sorted(strokes_by_id.items()):
            if len(pts) >= 2:
                pts_attr = " ".join(f"{x:.2f},{y:.2f}" for x, y, _ in pts)
                svg_lines.append(
                    f'  <polyline points="{pts_attr}" fill="none" stroke="{color}" stroke-opacity="{op}" stroke-width="1.2"/>'
                )
            for x, y, role in pts:
                if "start" in role:
                    svg_lines.append(f'  <circle cx="{x:.2f}" cy="{y:.2f}" r="1.8" fill="#55ee66" fill-opacity="{op}"/>')
                elif "end" in role:
                    svg_lines.append(f'  <rect x="{x-1.5:.2f}" y="{y-1.5:.2f}" width="3" height="3" fill="#ff5555" fill-opacity="{op}"/>')
                elif "vertex" in role:
                    svg_lines.append(f'  <circle cx="{x:.2f}" cy="{y:.2f}" r="1.4" fill="#ffdd44" fill-opacity="{op}"/>')

    svg_lines.append("</svg>")
    svg_path = out_dir / "intended_reference.svg"
    svg_path.write_text("\n".join(svg_lines), encoding="utf-8")

    outputs = {"svg": str(svg_path)}
    try:
        from PIL import Image, ImageDraw
        img = Image.new("RGB", (w * scale, h * scale), (20, 24, 31))
        draw = ImageDraw.Draw(img)
        draw.rectangle([14 * scale, 14 * scale, (w - 14) * scale, (h - 14) * scale], outline=(60, 110, 71), width=1)
        for ti, trial in enumerate(trials[:14]):
            verts = trial.get("intended_vertices", [])
            strokes_by_id = {}
            for v in verts:
                sid = int(v.get("stroke_id", 0))
                x = (float(v.get("intended_x", ox)) - ox) * scale
                y = (float(v.get("intended_y", oy)) - oy) * scale
                strokes_by_id.setdefault(sid, []).append((x, y, str(v.get("role", ""))))
            for sid, pts in sorted(strokes_by_id.items()):
                if len(pts) >= 2:
                    draw.line([(x, y) for x, y, _ in pts], fill=(80, 225, 255), width=max(1, scale))
                for x, y, role in pts:
                    if "start" in role:
                        draw.ellipse([x - 4, y - 4, x + 4, y + 4], fill=(80, 235, 110))
                    elif "end" in role:
                        draw.rectangle([x - 4, y - 4, x + 4, y + 4], fill=(245, 95, 95))
                    elif "vertex" in role:
                        draw.ellipse([x - 3, y - 3, x + 3, y + 3], fill=(255, 215, 70))
        png_path = out_dir / "intended_reference.png"
        img.save(png_path)
        outputs["png"] = str(png_path)
    except ImportError:
        pass
    return outputs


def sample_polyline(pts: List[Tuple[float, float]], step: float = 1.0) -> List[Tuple[float, float, float]]:
    """Returns dense [(x, y, arc_len), ...] along a polyline."""
    if not pts:
        return []
    out: List[Tuple[float, float, float]] = [(pts[0][0], pts[0][1], 0.0)]
    cum = 0.0
    for i in range(1, len(pts)):
        x0, y0 = pts[i - 1]
        x1, y1 = pts[i]
        seg = math.hypot(x1 - x0, y1 - y0)
        if seg <= 1e-6:
            continue
        n = max(1, int(math.ceil(seg / step)))
        for k in range(1, n + 1):
            t = k / float(n)
            out.append((x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, cum + seg * t))
        cum += seg
    return out


def compare_screenshot(
    session: Dict[str, Any],
    screenshot_path: str,
    out_dir: Path,
    capture_delay_s: float,
    trial_id: Optional[int] = None,
    crop_override: Optional[Tuple[int, int, int, int]] = None,
    radius_px: float = 4.0,
) -> Dict[str, Any]:
    import numpy as np
    from PIL import Image, ImageDraw

    img = Image.open(screenshot_path).convert("RGB")
    tr = session.get("calibration", {}).get("target_rect", {})
    if crop_override is not None:
        cx, cy, cw, ch = crop_override
    else:
        cx = int(tr.get("left", 0))
        cy = int(tr.get("top", 0))
        cw = max(1, int(tr.get("width", img.width)))
        ch = max(1, int(tr.get("height", img.height)))

    crop = img.crop((cx, cy, cx + cw, cy + ch))
    arr = np.asarray(crop, dtype=np.float32)

    # Dota 2 minimap drawn lines appear as bright saturated/high-luminance strokes against terrain.
    # Build an illumination/contrast score robust to moderate fading alpha.
    luminance = 0.2126 * arr[:, :, 0] + 0.7152 * arr[:, :, 1] + 0.0722 * arr[:, :, 2]
    max_rgb = arr.max(axis=2)
    min_rgb = arr.min(axis=2)
    chroma = max_rgb - min_rgb
    med_lum = float(np.median(luminance))
    ink_thresh = max(165.0, min(230.0, med_lum + 85.0))
    ink_mask = (luminance >= ink_thresh) | ((max_rgb >= 185.0) & (chroma <= 45.0))

    r_int = max(1, int(math.ceil(radius_px)))

    def has_ink_near(x: float, y: float, r: int = r_int) -> Tuple[bool, float]:
        ix = int(round(x))
        iy = int(round(y))
        x0 = max(0, ix - r)
        x1 = min(cw - 1, ix + r)
        y0 = max(0, iy - r)
        y1 = min(ch - 1, iy + r)
        if x1 < x0 or y1 < y0:
            return False, float("inf")
        sub = ink_mask[y0 : y1 + 1, x0 : x1 + 1]
        if not np.any(sub):
            return False, float("inf")
        ys, xs = np.nonzero(sub)
        dists = np.hypot((xs + x0) - x, (ys + y0) - y)
        min_d = float(dists.min())
        return min_d <= radius_px, min_d

    trials = session.get("trials", [])
    if trial_id is not None:
        trials = [t for t in trials if int(t.get("trial_id", -1)) == trial_id]

    trial_reports: List[Dict[str, Any]] = []
    vis = crop.copy()
    vdraw = ImageDraw.Draw(vis)

    for trial in trials:
        verts = trial.get("intended_vertices", [])
        strokes_by_id: Dict[int, List[Dict[str, Any]]] = {}
        for v in verts:
            strokes_by_id.setdefault(int(v.get("stroke_id", 0)), []).append(v)

        stroke_metrics = []
        all_prev_end = None
        connectors_detected = 0

        for sid, sverts in sorted(strokes_by_id.items()):
            pts = [(float(v.get("intended_x", v["screen_x"])) - cx, float(v.get("intended_y", v["screen_y"])) - cy) for v in sverts]
            dense = sample_polyline(pts, step=1.0)
            if not dense:
                continue
            hits = [has_ink_near(px, py)[0] for px, py, _ in dense]
            total_len = dense[-1][2]
            completeness = sum(1 for h in hits if h) / float(len(hits))

            first_hit_len = total_len
            for (_, _, arc), hit in zip(dense, hits):
                if hit:
                    first_hit_len = arc
                    break
            last_hit_len = 0.0
            for (_, _, arc), hit in zip(reversed(dense), reversed(hits)):
                if hit:
                    last_hit_len = arc
                    break

            missing_head_px = round(first_hit_len, 2)
            missing_tail_px = round(max(0.0, total_len - last_hit_len), 2)
            _, end_err = has_ink_near(pts[-1][0], pts[-1][1], r=r_int * 3)

            # Peak/vertex retention for zigzags (exclude start/end when checking interior corners)
            vtx_checks = []
            for v in sverts:
                role = str(v.get("role", ""))
                if "vertex_peak" in role or "vertex_trough" in role:
                    vx = float(v.get("intended_x", v["screen_x"])) - cx
                    vy = float(v.get("intended_y", v["screen_y"])) - cy
                    ok, dv = has_ink_near(vx, vy)
                    vtx_checks.append({"role": role, "retained": ok, "deviation_px": round(dv if math.isfinite(dv) else 999.0, 2)})

            retained_pct = (
                round(100.0 * sum(1 for c in vtx_checks if c["retained"]) / len(vtx_checks), 1)
                if vtx_checks
                else None
            )

            # Pen-up transition connector check against previous stroke end
            connector_hit = False
            if all_prev_end is not None and len(pts) > 0:
                gap_len = math.hypot(pts[0][0] - all_prev_end[0], pts[0][1] - all_prev_end[1])
                if gap_len > 12.0:
                    mid = sample_polyline([all_prev_end, pts[0]], step=2.0)
                    # Check central 50% of bridge corridor away from legitimate stroke endpoints
                    mid_interior = [p for p in mid if 6.0 < p[2] < gap_len - 6.0]
                    if mid_interior:
                        bridge_frac = sum(1 for px, py, _ in mid_interior if has_ink_near(px, py, r=2)[0]) / float(len(mid_interior))
                        connector_hit = bridge_frac >= 0.65
                        if connector_hit:
                            connectors_detected += 1
                            vdraw.line([all_prev_end, pts[0]], fill=(255, 225, 0), width=2)

            if len(pts) >= 2:
                vdraw.line(pts, fill=(0, 220, 255), width=1)
            all_prev_end = pts[-1]

            stroke_metrics.append(
                {
                    "stroke_id": sid,
                    "intended_length_px": round(total_len, 2),
                    "stroke_completeness_ratio": round(completeness, 4),
                    "missing_initial_px": missing_head_px,
                    "missing_terminal_px": missing_tail_px,
                    "endpoint_error_px": round(end_err if math.isfinite(end_err) else 999.0, 2),
                    "vertex_checks": vtx_checks,
                    "retained_vertex_pct": retained_pct,
                    "unintended_connector_after_prev": connector_hit,
                }
            )

        trial_reports.append(
            {
                "experiment_id": trial.get("experiment_id"),
                "trial_id": trial.get("trial_id"),
                "condition_label": trial.get("condition_label"),
                "sweep_param": trial.get("sweep_param"),
                "sweep_value": trial.get("sweep_value"),
                "unintended_connectors": connectors_detected,
                "strokes": stroke_metrics,
            }
        )

    out_dir.mkdir(parents=True, exist_ok=True)
    overlay_path = out_dir / "visual_overlay.png"
    vis.save(overlay_path)

    report = {
        "schema_version": "visual_compare_1",
        "screenshot": str(Path(screenshot_path).resolve()),
        "crop_rect": {"left": cx, "top": cy, "width": cw, "height": ch},
        "capture_delay_after_completion_s": capture_delay_s,
        "fade_warning": capture_delay_s > 4.0,
        "radius_tolerance_px": radius_px,
        "ink_luminance_threshold": round(ink_thresh, 1),
        "method_notes": [
            "Accounts for antialiasing & stroke width via pixel tolerance radius.",
            "Does not estimate point counts from straight lines alone (visually indistinguishable).",
            "High capture delay >4s can attenuate early strokes due to Dota 2 minimap fade.",
        ],
        "overlay_image": str(overlay_path),
        "trials": trial_reports,
    }
    report_path = out_dir / "visual_compare_report.json"
    report_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
    return {"report_json": str(report_path), "overlay_png": str(overlay_path), "report": report}


def main() -> int:
    ap = argparse.ArgumentParser(description="Visual reference & screenshot comparison utility for Sampling Lab.")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_ref = sub.add_parser("render-ref", help="Render intended geometry SVG & PNG references.")
    p_ref.add_argument("--session", required=True, help="Path to *_session.json")
    p_ref.add_argument("--out-dir", required=True, help="Output directory")
    p_ref.add_argument("--scale", type=int, default=3, help="Integer upscaling factor for reference canvas")

    p_cmp = sub.add_parser("compare", help="Compare user screenshot against intended geometry.")
    p_cmp.add_argument("--session", required=True, help="Path to *_session.json")
    p_cmp.add_argument("--screenshot", required=True, help="Path to PNG/BMP screenshot")
    p_cmp.add_argument("--out-dir", required=True, help="Output directory")
    p_cmp.add_argument("--capture-delay-s", type=float, required=True, help="Seconds elapsed between drawing completion and capture")
    p_cmp.add_argument("--trial-id", type=int, default=None, help="Optional single trial ID filter")
    p_cmp.add_argument("--crop", default="", help="Optional crop left,top,width,height")
    p_cmp.add_argument("--radius", type=float, default=4.0, help="Match tolerance radius in pixels")

    args = ap.parse_args()
    session = load_session(args.session)

    if args.cmd == "render-ref":
        out = render_reference(session, Path(args.out_dir), scale=max(1, args.scale))
        print("Rendered reference assets:", out)
        return 0

    crop_ov = None
    if args.crop:
        parts = [int(x.strip()) for x in args.crop.split(",")]
        if len(parts) != 4:
            raise ValueError("--crop must be left,top,width,height")
        crop_ov = (parts[0], parts[1], parts[2], parts[3])

    out = compare_screenshot(
        session=session,
        screenshot_path=args.screenshot,
        out_dir=Path(args.out_dir),
        capture_delay_s=args.capture_delay_s,
        trial_id=args.trial_id,
        crop_override=crop_ov,
        radius_px=args.radius,
    )
    print("Visual comparison report:", out["report_json"])
    print("Overlay image:", out["overlay_png"])
    return 0


if __name__ == "__main__":
    sys.exit(main())
