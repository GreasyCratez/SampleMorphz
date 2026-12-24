"""SampleMorphz factory programs: the source of truth. Writes src/sm_bank.h.

    python tools/bank.py            write the header (uses tools/bank_levels.json when it is there)
    python tools/bank.py --level    read build/levels.txt (written by build/probe bank) and store a Volume for every
                                    program so they all play at the same loudness, then write the header

A program is a name plus the parameters that differ from the defaults (ids from tools/panel.py). Names are moods and
materials, never brands or artists. Takes belong to the project, not to a program, so none plays My Motion.
"""
import json
import pathlib
import sys

import panel

root = pathlib.Path(__file__).resolve().parents[1]
LISTS = dict(path=panel.PATHS, psync=panel.SYNC, dtime=panel.DIVS, wheel=panel.DEST, touch=panel.DEST, mstep=panel.STEPS,
             ptrig=["Free", "Note", "Once"], voices=["Mono", "Legato", "4", "8", "12"], mdir=["Forward", "Backward", "Ping Pong"])
for c in "ABCD":
    LISTS["loop" + c] = panel.LOOPS
TARGET_DB = -19.0       # RMS of the probe's four-note chord


def prog(name, sources, **kw):
    v = {"model" + c: panel.SOURCES.index(s) for c, s in zip("ABCD", sources)}
    for k, x in kw.items():
        if k == "real":                      # one number for all four corners
            v.update({"real" + c: x for c in "ABCD"})
        else:
            v[k] = LISTS[k].index(x) if isinstance(x, str) else x
    return name, v


PROGRAMS = [
    # ---- pads and slow movers ----
    prog("Four Rooms", ("String Room", "Oo Then Ah", "Silver Flute", "Wind Harp"), path="Circle", psize=55, prate=0.12, aatk=120, arel=1100, attack=30, rmix=30, chorus=20),
    prog("Rosin And Breath", ("Solo Cello", "Silver Flute", "String Room", "Breath"), tuneA=0, path="Eight", psize=60, prate=0.1, aatk=90, arel=900, attack=40, rmix=32),
    prog("Glass Choir", ("Oo Then Ah", "Glass", "Choir Ah", "Temple Bell"), levelD=60, path="Drift", psize=60, prate=0.1, aatk=350, arel=2500, attack=0, rmix=45, rsize=78),
    prog("Harp In The Wall", ("Wind Harp", "Shimmer", "Koto", "Air"), path="Circle", psize=70, prate=0.08, aatk=200, arel=2500, attack=20, rmix=45, rsize=75, drift=35),
    prog("Slow Weather", ("Wind Harp", "String Room", "Metal Pad", "Oo Then Ah"), path="Drift", psize=80, prate=0.06, time=2, aatk=900, arel=4000, attack=0, rmix=50, rsize=80),
    prog("Frozen Bow", ("Solo Cello", "String Room", "Solo Cello", "Wind Harp"), loopA="Freeze", startA=45, loopC="Freeze", startC=70, tuneC=12, path="Sweep Y", psize=70, prate=0.09, aatk=300, arel=1800, attack=0, rmix=40),
    prog("Tape Orchard", ("String Room", "Tenor Horn", "Wind Harp", "Silver Flute"), real=70, path="Circle", psize=40, prate=0.15, aatk=60, arel=900, drift=60, chorus=35, rmix=25, high=-4),
    prog("Warm Machine", ("Hello Robot", "Strings", "Choir Oo", "Saw"), path="Eight", psize=60, prate=0.13, cutoff=66, fkey=60, aatk=180, arel=1200, attack=20, chorus=40, rmix=28),
    # ---- keys and plucks: a struck corner that opens into something else ----
    prog("Tine Opens", ("Stage Tine", "Silver Flute", "Stage Tine", "String Room"), mx=5, my=95, path="Off", psize=0, matk=900, mdec=5000, msus=80, envx=70, attack=80, velbright=50, arel=500, chorus=25, rmix=20),
    prog("Koto To Choir", ("Koto", "Oo Then Ah", "Koto", "Choir Ah"), mx=0, my=80, path="Off", psize=0, matk=700, msus=100, envx=75, attack=90, arel=900, rmix=32),
    prog("Steel And Silk", ("Steel String", "String Room", "Koto", "Strings"), mx=8, my=75, path="Off", psize=0, matk=1200, msus=90, envx=60, attack=90, arel=900, chorus=20, rmix=28),
    prog("Bell Lands Soft", ("Temple Bell", "Wind Harp", "Bell", "Oo Then Ah"), mx=0, my=70, path="Off", psize=0, matk=1500, msus=100, envx=90, attack=70, arel=2500, rmix=42, rsize=75),
    prog("Two Strings", ("Koto", "Steel String", "Nylon", "Pluck"), path="Steps", psync="1/8", psize=90, attack=80, arel=600, dmix=22, dtime="1/8 D", rmix=22),
    prog("Mallet Ghosts", ("Stage Tine", "Temple Bell", "Vibes", "Mallet"), path="Circle", ptrig="Note", prate=0.9, psize=70, attack=70, arel=900, dmix=20, rmix=30),
    prog("Velvet Tines", ("Stage Tine", "Tine", "Gospel Organ", "Choir Oo"), mx=10, my=85, path="Off", psize=0, wheel="Morph Y", wheelamt=-85, attack=60, velbright=60, chorus=40, chrate=0.9, arel=400, rmix=18),
    prog("Sunday Drawer", ("Gospel Organ", "Organ", "Pipe", "Tenor Horn"), path="Circle", psync="1 Bar", psize=45, attack=30, aatk=4, arel=120, chorus=50, chrate=5.2, chdepth=30, drive=18, rmix=20),
    # ---- voices and talking things ----
    prog("Hello Again", ("Hello Robot", "Vowel Talk", "Hello Robot", "Choir Ee"), loopA="Swing", loopC="Freeze", startC=30, path="Sweep X", psize=80, psync="2 Bars", attack=20, aatk=12, arel=350, rmix=20, dmix=15),
    prog("Vowel Weather", ("Vowel Talk", "Oo Then Ah", "Vox Sweep", "Hello Robot"), path="Corners", psync="4 Bars", psize=90, attack=10, aatk=60, arel=700, body=100, rmix=30),
    prog("Small Mouths", ("Vowel Talk", "Vowel Talk", "Hello Robot", "Hello Robot"), loopA="Freeze", startA=12, loopB="Freeze", startB=38, loopC="Freeze", startC=20, loopD="Freeze", startD=62, path="Steps", psync="1/8", psize=100, attack=0, aatk=3, arel=180, dmix=25, rmix=18),
    prog("Ah Machine", ("Choir Ah", "Oo Then Ah", "Square", "Vowel Talk"), path="Eight", psync="1 Bar", psize=85, attack=0, aatk=20, arel=400, formant=2, chorus=30, rmix=25),
    # ---- leads and winds ----
    prog("Reed Meets Steel", ("Tenor Horn", "Silver Flute", "Reed", "Steel String"), voices="Legato", glide=60, path="Off", psize=0, mx=20, my=80, wheel="Morph X", wheelamt=80, vibrato=12, lfodelay=500, attack=50, arel=300, dmix=18, rmix=22),
    prog("Horn Section Of One", ("Tenor Horn", "Brass", "Tenor Horn", "Saw"), tuneC=-12, path="Off", psize=0, mx=30, my=70, touch="Morph X", touchamt=70, attack=60, velbright=60, aatk=15, arel=250, rmix=22),
    prog("Night Flute", ("Silver Flute", "Breath", "Silver Flute", "Hollow"), tuneC=12, levelC=60, path="Sweep Y", psize=45, prate=0.2, attack=70, body=80, aatk=30, arel=700, dmix=22, dtime="1/4 D", rmix=38),
    prog("Acid Halo", ("Acid Line", "Saw", "Acid Line", "Vowel Talk"), tuneC=12, voices="Mono", glide=40, path="Eight", psync="1 Bar", psize=80, cutoff=78, peak=35, fenv=20, attack=50, arel=150, drive=30, dmix=20, rmix=12),
    # ---- low end ----
    prog("Upright Shadow", ("Upright", "Sub", "Upright", "Hollow"), mx=5, my=80, path="Off", psize=0, voices="Mono", matk=300, msus=60, envx=45, attack=100, realA=60, arel=250, rmix=8, chorus=0, spread=15),
    prog("Rubber Floor", ("Acid Line", "Upright", "Sub", "Square"), tuneB=0, path="Circle", ptrig="Note", prate=1.2, psize=50, voices="Mono", glide=30, cutoff=60, fenv=30, mdec=350, attack=60, arel=140, chorus=0, rmix=6, spread=20),
    prog("Cello Engine", ("Solo Cello", "Saw", "Acid Line", "Solo Cello"), tuneA=-12, tuneB=-12, path="Sweep X", psync="1/4", psize=70, voices="Legato", glide=45, attack=30, aatk=6, arel=180, drive=30, rmix=10, chorus=15),
    # ---- rhythm and motion ----
    prog("Crate Morph", ("Crate Loop", "Metal Pad", "Crate Loop", "Temple Bell"), tuneC=-12, realA=85, realC=60, path="Steps", psync="1/4", psize=90, attack=100, aatk=1, arel=120, rmix=16, chorus=0),
    prog("Dust Under Glass", ("Crate Loop", "Glass", "Wind Harp", "Shimmer"), realA=70, path="Sweep X", psync="2 Bars", psize=80, attack=60, aatk=5, arel=800, rmix=35),
    prog("Step Museum", ("Koto", "Vowel Talk", "Temple Bell", "Acid Line"), path="Steps", psync="1/2", mstep="1/16", psize=100, attack=30, aatk=2, arel=220, dmix=25, dtime="1/8 D", rmix=20),
    prog("Four Corners Bell", ("Temple Bell", "Bell", "Chime", "Glass"), path="Corners", psync="1/2", psize=90, attack=60, arel=2200, stretch=15, rmix=40, rsize=70),
    # ---- a clean start: load four of your own ----
    prog("Your Turn", ("Silver Flute", "Solo Cello", "Koto", "Oo Then Ah"), path="Off", psize=0, mx=50, my=50, chorus=0, rmix=0, drift=0, attack=60, arel=250),
]


def main():
    levels_file = root / "tools/bank_levels.json"
    levels = json.loads(levels_file.read_text()) if levels_file.exists() else {}
    if "--level" in sys.argv:
        for line in (root / "build/levels.txt").read_text().splitlines():
            name, rms = line.split("\t")
            now = levels.get(name, panel.params[0][2])
            levels[name] = round(max(-30.0, min(5.0, now + TARGET_DB - float(rms))), 1)
        levels_file.write_text(json.dumps(levels, indent=1) + "\n")
    names = [n for n, _ in PROGRAMS]
    assert len(set(names)) == len(names)
    out = ["// Written by tools/bank.py: do not edit.", "#pragma once", '#include "sm_params.h"', "namespace sm {",
           "struct BankValue { int id; float value; };", "struct BankProgram { const char* name; int count; BankValue values[48]; };",
           "static const BankProgram factoryBank[] = {"]
    for name, v in PROGRAMS:
        v = dict(v)
        if name in levels:
            v["volume"] = levels[name]
        for k, x in v.items():
            lo, hi = panel.params[panel.ID[k]][3:5]
            assert lo <= x <= hi, (name, k, x)
        assert len(v) <= 48 and len(name) <= 24, name
        items = ", ".join("{k%s, %gf}" % (k, x) if isinstance(x, float) and x != int(x) else "{k%s, %d}" % (k, x) for k, x in v.items())
        out.append('    {"%s", %d, {%s}},' % (name, len(v), items))
    (root / "src/sm_bank.h").write_text("\n".join(out + ["};", "}"]) + "\n", encoding="utf-8", newline="\n")
    print("bank: %d programs%s" % (len(PROGRAMS), "" if levels else " (not levelled yet)"))


if __name__ == "__main__":
    main()
