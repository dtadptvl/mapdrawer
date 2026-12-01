"""Summarize local MAPDRAWER_DRAW_TRACE files without sampling the game."""

import argparse
import csv
import math
from collections import defaultdict
from pathlib import Path
from statistics import median


PHASES = ("transition", "precision", "cruise", "dwell", "retrace", "paced-cruise")
SUBMISSIONS = ("move", "stroke-start-move", "leftdown", "leftup",
               "ctrldown", "ctrlup", "initial-leftup", "initial-ctrlup")


def draws(path):
    header, rows = None, []
    with path.open(encoding="utf-8", newline="") as stream:
        for row in csv.reader(stream, delimiter="\t"):
            if not row:
                continue
            if row[0] == "draw":
                if header is not None:
                    yield header, rows
                header, rows = dict(item.split("=", 1) for item in row[1:]), []
            elif row[0] != "qpc":
                if header is None or len(row) != 8:
                    raise ValueError(f"Invalid trace row in {path}: {row}")
                rows.append(row)
    if header is not None:
        yield header, rows


def report(path, index, header, rows):
    waits = defaultdict(lambda: [0, 0.0, 0])
    submits = defaultdict(list)
    estimate = terminal = None
    for _, _, _, event, x, _, result, actual in rows:
        ms = float(actual)
        if event == "wait":
            row = waits[PHASES[int(x)]]
            row[0] += int(result)
            row[1] += ms
            row[2] += 1
        elif event in SUBMISSIONS:
            submits[event].append(ms)
        elif event == "estimate":
            estimate = ms
        elif event in ("completed", "aborted"):
            terminal = event, ms
    print(f"{path} draw {index}, profile={header['profile']}")
    if estimate is not None:
        print(f"  scheduled estimate {estimate:.3f} ms")
    if terminal is not None:
        print(f"  {terminal[0]} {terminal[1]:.3f} ms")
    else:
        print("  no terminal record")
    for phase in PHASES:
        if phase in waits:
            requested, actual, count = waits[phase]
            print(f"  {phase}: wait count {count}, requested {requested} ms, actual {actual:.3f} ms")
    for event in SUBMISSIONS:
        if event not in submits:
            continue
        values = sorted(submits[event])
        p95 = values[math.ceil(0.95 * len(values)) - 1]
        print(f"  {event}: n={len(values)} total={sum(values):.3f} median={median(values):.3f} "
              f"p95={p95:.3f} max={values[-1]:.3f} ms")
    if terminal is not None:
        requested = sum(v[0] for v in waits.values())
        waited = sum(v[1] for v in waits.values())
        submitted = sum(map(sum, submits.values()))
        print(f"  wait overshoot {waited - requested:.3f} ms; submission path {submitted:.3f} ms; "
              f"remaining runtime {terminal[1] - waited - submitted:.3f} ms")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("trace", nargs="+", type=Path)
    args = parser.parse_args()
    for path in args.trace:
        count = 0
        for count, (header, rows) in enumerate(draws(path), 1):
            report(path, count, header, rows)
        if not count:
            parser.error(f"No draw header in {path}")


if __name__ == "__main__":
    main()
