#!/usr/bin/env python3
"""soak_report.py samples.txt run.log tag: heat_soak.sh's report, one row per minute.
samples: seconds, GPU busy %, GPU clock Hz, CPU kHz (little, mid, prime), hottest CPU / GPU zone, xo-therm (m-degC),
battery current (uA). log: the app's log.txt (frame stats every 300 frames, drs: lines, res: lines)."""
import re
import sys

samples = [list(map(int, l.split())) for l in open(sys.argv[1]) if re.match(r"^\d+( -?\d+){9}\s*$", l)]
log = open(sys.argv[2], errors="replace").read().splitlines()
tag = sys.argv[3] if len(sys.argv) > 3 else ""

print(f"{tag}: {len(samples)} samples over {samples[-1][0] if samples else 0} s")
print(" min  GPU busy  MHz  Mcyc/s  little  mid  prime GHz   CPU C  GPU C  board C  battery mA")
rows = {}
for s in samples:
    rows.setdefault(s[0] // 60, []).append(s)
for m, rs in sorted(rows.items()):
    avg = lambda i: sum(r[i] for r in rs) / len(rs)
    work = sum(r[1] * r[2] for r in rs) / len(rs) / 1e8
    print(f"{m:4d}  {avg(1):6.0f}%  {avg(2) / 1e6:4.0f}  {work:6.0f}  {avg(3) / 1e6:5.2f} {avg(4) / 1e6:5.2f} {avg(5) / 1e6:5.2f}"
          f"     {max(r[6] for r in rs) / 1000:5.1f}  {max(r[7] for r in rs) / 1000:5.1f}  {max(r[8] for r in rs) / 1000:6.1f}"
          f"  {-avg(9) / 1000:8.0f}")

frames = [l for l in log if "nvn: frames:" in l]
over = [int(re.search(r"(\d+) over 20 ms", l).group(1)) for l in frames]
apart = [float(re.search(r"frames: ([\d.]+) ms apart", l).group(1)) for l in frames]
if frames:
    play = over[6:]          # (the first 1800 frames: start-up and the save loading)
    print(f"frames: {len(frames) * 300} counted; after the load {sum(play)} over 20 ms in {len(play) * 300}, "
          f"average spacing {sum(apart[6:]) / max(len(apart[6:]), 1):.2f} ms")
drs = [(int(m.group(1)), float(m.group(2))) for m in (re.search(r"drs: frame (\d+): \d+ timestamps, last ([\d.]+) ms", l) for l in log) if m]
drs = [d for f, d in drs if f >= 1800]
if drs:
    drs.sort()
    print(f"game-measured GPU ms per frame: average {sum(drs) / len(drs):.2f}, median {drs[len(drs) // 2]:.2f}, "
          f"90% {drs[int(len(drs) * 0.9)]:.2f}")
res = [(int(m.group(1)), m.group(2), m.group(3), int(m.group(4))) for m in
       (re.search(r"res: frame (\d+): scene (\S+) \(was (\S+) for (\d+) frames\)", l) for l in log) if m]
if res:
    spent = {}
    for f, now, was, n in res:
        spent[was] = spent.get(was, 0) + n
    last_frame = max([int(m.group(1)) for m in (re.search(r"frame (\d+) presented", l) for l in log) if m] or [res[-1][0]])
    spent[res[-1][1]] = spent.get(res[-1][1], 0) + max(last_frame - res[-1][0], 0)
    total = sum(spent.values())
    print("scene resolution: " + ", ".join(f"{k} {100 * v / total:.0f}%" for k, v in sorted(spent.items(), key=lambda kv: -kv[1]) if v * 100 >= total))
for l in log:
    if l.startswith("thor_run:"):
        print(l)
