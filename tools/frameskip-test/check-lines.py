"""Compare complete smoke.c cycles and optionally summarize individual 3D waits."""
import argparse
import re
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("base", type=Path)
parser.add_argument("candidate", type=Path)
parser.add_argument("frames", type=int)
parser.add_argument("--trace", type=Path)
args = parser.parse_args()


def read(path):
    rows = []
    with path.open() as stream:
        for line in stream:
            if not line.startswith("cycle "):
                continue
            cycle, n, frame, i, count, audio, video = line.split()
            if n != "0" or frame != "frame" or int(i) != len(rows):
                raise SystemExit(f"{path}: invalid sequence at {line}")
            rows.append((int(count), int(audio, 16), int(video, 16)))
    if not rows or len(rows) != args.frames:
        raise SystemExit(f"{path}: expected {args.frames} frames, found {len(rows)}")
    return rows


base, candidate = read(args.base), read(args.candidate)
if args.trace:
    samples = []
    with args.trace.open() as stream:
        for line in stream:
            if not line.startswith("line_wait "):
                continue
            y, sem, data, sync, total = map(int, re.findall(r"=(-?\d+)", line))
            if not (0 <= y < 192 and sem in (0, 1) and min(data, sync) >= 0
                    and data + sync == total):
                raise SystemExit(f"invalid timing: {line}")
            samples.append((sem, data, sync, total))
    if not samples:
        raise SystemExit("No line_wait records")
    print(f"{len(samples)} misses, {sum(x[0] for x in samples)} semaphore waits")
    for k, label in enumerate(("data", "sync", "total"), 1):
        values = sorted(x[k] for x in samples)
        print(f"{label} ns: median={values[len(values)//2]} "
              f"p95={values[(len(values)*95-1)//100]} max={values[-1]}")

failed = False
for k, name in enumerate(("sample count", "audio", "video")):
    diff = [i for i, (a, b) in enumerate(zip(base, candidate)) if a[k] != b[k]]
    if diff:
        failed = True
        print(f"{name}: {len(diff)} differences, first {diff[0]}, last {diff[-1]}")
    else:
        print(f"{name}: {args.frames} identical frames")
raise SystemExit(int(failed))
