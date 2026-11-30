#!/usr/bin/env python3
"""tour_report.py <tour out dir>: tour.sh's results. Prints the points with a problem (crash, app exit, GPU hang,
frames over 20 ms after the load, a nearly black or missing picture at frame 2700) and writes contact sheets:
sheet_N.png, 30 points each (frame 2700, labelled; red label = a problem). Needs Pillow and NumPy
(~/laar-build/venv)."""
import os, re, sys
import numpy as np
from PIL import Image, ImageDraw

out = sys.argv[1]
rows = []
for line in open(os.path.join(out, "results.txt")):
    f = line.split()
    if len(f) < 7: continue
    vals = dict(kv.split("=") for kv in f[3:])
    rows.append({"tag": f[0], "level": f[1], "start": f[2], **{k: int(v) for k, v in vals.items()}})

W, H, COLS, PER = 320, 180, 6, 30
problems = []
for r in rows:
    png = os.path.join(out, r["tag"] + ".002700.png")
    r["img"] = Image.open(png).convert("RGB").resize((W, H)) if os.path.exists(png) else None
    r["light"] = float(np.asarray(r["img"]).mean()) if r["img"] else 0.0
    why = [w for w, bad in (("crash", r["crash"]), ("app exit", r["exited"]), (f"{r['hangs']} GPU hangs", r["hangs"]),
                            (f"{r['slow']} slow frames", r["slow"] > 2), ("no picture", r["img"] is None),
                            ("dark", r["img"] is not None and r["light"] < 6)) if bad]
    r["why"] = why
    if why: problems.append(r)

print(f"{len(rows)} points, {len(problems)} with a problem")
for r in problems:
    print(f"  {r['tag']} ({r['start']}): {', '.join(r['why'])}")
for page in range(0, len(rows), PER):
    part = rows[page:page + PER]
    sheet = Image.new("RGB", (COLS * W, ((len(part) + COLS - 1) // COLS) * (H + 20)), (24, 24, 24))
    draw = ImageDraw.Draw(sheet)
    for i, r in enumerate(part):
        x, y = (i % COLS) * W, (i // COLS) * (H + 20)
        if r["img"]: sheet.paste(r["img"], (x, y + 20))
        draw.text((x + 4, y + 4), r["tag"] + (" - " + ", ".join(r["why"]) if r["why"] else ""),
                  fill=(255, 90, 90) if r["why"] else (230, 230, 230))
    name = os.path.join(out, f"sheet_{page // PER + 1}.png")
    sheet.save(name)
    print("wrote", name)
