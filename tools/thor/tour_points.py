#!/usr/bin/env python3
"""tour_points.py romfs [--tour] > points.txt: every player start point (TagPlayerStart) in the game's levels, read from the
player's own romfs (region_common/level/<Level>/<Level>_<cell>.leb): level, start name, cell, x y z, rotation y, zone id.
Actor blocks (zeldamods.org/las/LEB): u64 key (the hex after the actor's label) at 0, position float[3] at 0x14,
rotation float[3] at 0x20;
the room's zone id (u32) at 0x10. The list stays outside the repo (game data).
--tour: one point per level (its dungeon entrance or front door if it has one), and one per 4x4 block of the
overworld's 16x16 cells (start points whose names are used once), for tour.sh."""
import os, re, struct, sys
from collections import Counter

points = []
lv = os.path.join(sys.argv[1], "region_common", "level")
for level in sorted(os.listdir(lv)):
    d = os.path.join(lv, level)
    if not os.path.isdir(d): continue
    for f in sorted(os.listdir(d)):
        if not f.endswith(".leb"): continue
        data = open(os.path.join(d, f), "rb").read()
        for m in re.finditer(rb"TagPlayerStart-([0-9A-F]{16})\0([\x21-\x7e]+)\0", data):
            at = data.find(struct.pack("<Q", int(m.group(1), 16)))
            if at < 0: continue
            x, y, z = struct.unpack_from("<3f", data, at + 0x14)
            ry = struct.unpack_from("<f", data, at + 0x24)[0]
            zone = struct.unpack_from("<I", data, at + 0x10)[0]
            points.append([level, m.group(2).decode(), f[:-4], f"{x:g}", f"{y:g}", f"{z:g}", f"{ry:g}", str(zone)])

if "--tour" in sys.argv:
    chosen, blocks = [], {}
    # (not loadable from a save: the Chamber Dungeon's own levels need a layout made in its editor, and the fishing
    #  boat its event: the game itself reads garbage / NULL there and the app dies, 2026-11-30)
    skip = {"Field", "FishingBoat"} | {p[0] for p in points if p[0].startswith("Panel") and p[0] != "PanelEdit"}
    for level in sorted({p[0] for p in points} - skip):
        ps = [p for p in points if p[0] == level]
        names = Counter(p[1] for p in ps)
        pick = next((p for n in ("DungeonIn", "EntranceIn", "Opening") for p in ps if p[1] == n), None)
        chosen.append(pick or next((p for p in ps if names[p[1]] == 1), ps[0]))
    field = [p for p in points if p[0] == "Field"]
    names = Counter(p[1] for p in field)
    for p in field:                                  # cells are Field_<row 01-16><column A-P>
        cell = p[2].split("_")[1]
        if names[p[1]] == 1: blocks.setdefault(((int(cell[:2]) - 1) // 4, (ord(cell[2]) - 65) // 4), p)
    points = chosen + list(blocks.values())
for p in points:
    print(" ".join(p))
