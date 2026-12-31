"""One ordered contract for SampleMorphz: the parameter list (order and ids are permanent once released), which page and
Q-Link column each parameter is on, and src/sm_params.h for the engine. tools/make_skin.py imports it to draw the skin.

    python tools/panel.py        writes src/sm_params.h and refreshes plugin.json
"""
import json
import pathlib

VERSION = "0.1.1"
UID = "SMrz"
DESCRIPTION = (
    "Morphing synthesizer for your own samples. Put a WAV on each corner of the square: SampleMorphz takes it apart into "
    "64 partials, 16 noise bands and its own pitch movement, and the puck blends those, not the finished sounds. Then "
    "record the puck: press REC, draw on the pad, and your motion plays back in time with the MPC, looped, reversed, "
    "stretched, stepped or once per note, eight takes to a project. 32 built-in spectra, 16 factory samples, spectral "
    "filter, vowel, two envelopes, chorus, delay and reverb."
)
root = pathlib.Path(__file__).resolve().parents[1]

# what can sit on a corner, in the permanent order of the Source parameters: 32 formula spectra, the factory samples,
# then the player's own file (always last)
MODELS = ["Saw", "Square", "Pulse", "Pure", "Strings", "Cello", "Choir Ah", "Choir Oo", "Choir Ee", "Breath", "Flute",
          "Reed", "Brass", "Tine", "Hammer", "Organ", "Pipe", "Pluck", "Nylon", "Bell", "Glass", "Chime", "Gong",
          "Mallet", "Vibes", "Hollow", "Shimmer", "Vox Sweep", "Metal Pad", "Sub", "Fifths", "Air"]
STONES = ["Silver Flute", "Solo Cello", "String Room", "Oo Then Ah", "Hello Robot", "Steel String", "Upright", "Stage Tine",
          "Gospel Organ", "Tenor Horn", "Koto", "Temple Bell", "Acid Line", "Wind Harp", "Vowel Talk", "Crate Loop"]
SOURCES = MODELS + STONES + ["Your Sample"]
PATHS = ["Off", "Circle", "Eight", "Corners", "Diagonal", "Sweep X", "Sweep Y", "Spiral", "Drift", "Steps", "My Motion"]
SYNC = ["Free", "8 Bars", "4 Bars", "2 Bars", "1 Bar", "1/2", "1/4", "1/8", "1/16"]
RECLEN = ["Free", "1 Beat", "2 Beats", "1 Bar", "2 Bars", "4 Bars", "8 Bars", "16 Bars"]
STEPS = ["Smooth", "1/4", "1/8", "1/8 T", "1/16", "1/16 T", "1/32"]
LOOPS = ["Auto", "Once", "Swing", "Round", "Freeze"]
DIVS = ["1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 D", "1/2"]
DEST = ["Vibrato", "Morph X", "Morph Y", "Bright", "Cutoff"]
TAKES = 8
BARS = 16
DOTS = 24          # dots that draw the path on the pad
LINES = 7          # browser lines

pages = {}      # page -> list of columns, each (caption, [parameter indices])
params = []     # (id, name, default, lo, hi, unit, kind, choices, decimals)
refs = []


def page(label):
    global cols
    cols = pages.setdefault(label, [])


def col(caption):
    global slots
    slots = []
    cols.append((caption, slots))


def ref(id):
    """A parameter that is declared elsewhere, at this place in the column."""
    refs.append((slots, len(slots), id))
    slots.append(None)


def add(id, name, val, lo=0, hi=100, unit="%", kind="float", choices=None, dec=0):
    slots.append(len(params))
    params.append((id, name, val, lo, hi, unit, kind, choices, dec))


def choice(id, name, opts, index=0):
    add(id, name, index, 0, len(opts) - 1, "", "choice", opts)


def adsr(pre, name, a, d, s, r):
    add(pre + "atk", name + " Attack", a, 1, 8000, "ms", "log")
    add(pre + "dec", name + " Decay", d, 5, 10000, "ms", "log")
    add(pre + "sus", name + " Sustain", s)
    add(pre + "rel", name + " Release", r, 5, 12000, "ms", "log")


# Parameter 0 is the master volume: the MPC nudges parameter 0 on every load.
page("MORPH")
col("SOUND")
add("volume", "Volume", -8, -40, 6, "dB", dec=1)
add("bright", "Bright", 0, -100, 100)
add("formant", "Formant", 0, -12, 12, "st", dec=1)
add("time", "Time", 1, 0.1, 10, "x", "log", dec=2)
sound = cols.pop()
col("MORPH")
add("mx", "Morph X", 50, dec=1)
add("my", "Morph Y", 50, dec=1)
add("psize", "Path Size", 40)
add("protate", "Path Turn", 0, 0, 360, "deg")
col("PATH")
choice("path", "Path", PATHS, 1)
add("take", "Take", 1, 1, TAKES, "", "int")
add("speed", "Speed", 1, 0.1, 10, "x", "log", dec=2)
choice("ptrig", "Path Start", ["Free", "Note", "Once"], 0)
cols.append(("SOUND", [1, 2, 3, 0]))

page("MOTION")
col("RECORD")
choice("reclen", "Record Length", RECLEN, 0)
choice("recbegin", "Record Begin", ["Touch", "Note", "Bar"], 0)
choice("recmode", "Record Mode", ["New", "Overdub"], 0)
choice("recsnap", "Record Snap", ["Off", "Beat", "Bar"], 1)
col("PLAYBACK")
choice("mdir", "Direction", ["Forward", "Backward", "Ping Pong"], 0)
choice("mstep", "Step", STEPS, 0)
add("msmooth", "Smooth", 20)
add("mhuman", "Human", 0)
col("TIMING")
choice("psync", "Path Sync", SYNC, 0)
add("prate", "Path Rate", 0.2, 0.02, 8, "Hz", "log", dec=2)
add("fan", "Fan", 0)
add("velsize", "Vel Size", 0)

page("SAMPLES")
col("LOAD")
choice("loadto", "Load To", ["Corner A", "Corner B", "Corner C", "Corner D"], 0)
add("browse", "Browse", 0, 0, 999, "", "int")
choice("keep", "Keep", ["Nothing", "Sources", "Motion", "Both"], 0)
add("cutlen", "Max Length", 8, 0.25, 12, "s", "log", dec=2)
col("SAMPLE SOUND")
add("attack", "Real Attack", 60)
add("body", "Keep Body", 60)
add("life", "Pitch Life", 100)

page("SOURCES")
for letter, model in zip("ABCD", (4, 6, 19, 26)):
    col("CORNER " + letter)
    choice("model" + letter, letter + " Source", SOURCES, model)
    add("level" + letter, letter + " Level", 100)
    add("tune" + letter, letter + " Tune", 0, -24, 24, "st", "int")
    add("tone" + letter, letter + " Tone", 0, -100, 100)

page("CUT")
for letter in "ABCD":
    col("CORNER " + letter)
    add("start" + letter, letter + " Start", 0, 0, 95, dec=1)
    choice("loop" + letter, letter + " Loop", LOOPS, 0)
    add("real" + letter, letter + " Real", 0)
    add("root" + letter, letter + " Root", 0, 0, 96, "", "int")          # 0 = found by itself

page("SHAPE")
col("HARMONICS")
add("oddeven", "Odd Even", 0, -100, 100)
add("stretch", "Stretch", 0, -100, 100)
add("drift", "Drift", 25)
add("spread", "Spread", 60)
col("FILTER")
add("cutoff", "Cutoff", 100)
add("peak", "Peak", 0)
add("fenv", "Filter Env", 0, -100, 100)
add("fkey", "Filter Key", 50)
col("VOICE")
add("vowel", "Vowel", 0, 0, 100, "")
add("vowelmix", "Vowel Mix", 0)
add("noise", "Noise", 100, 0, 200)
add("ncolor", "Noise Tone", 0, -100, 100)

page("ENV")
col("AMP ENVELOPE")
adsr("a", "Amp", 8, 900, 100, 500)
col("MOD ENVELOPE")
adsr("m", "Mod", 8, 700, 0, 500)
col("LFO")
add("lforate", "LFO Rate", 5, 0.05, 20, "Hz", "log", dec=2)
add("vibrato", "Vibrato", 0)
add("wobble", "Wobble", 0)
add("lfodelay", "LFO Delay", 200, 0, 3000, "ms")
col("ROUTING")
add("envx", "Env to X", 0, -100, 100)
add("envy", "Env to Y", 0, -100, 100)
add("velbright", "Vel Bright", 30)
add("vellevel", "Vel Level", 60)

page("FX")
col("CHORUS")
add("chorus", "Chorus", 20)
add("chrate", "Chorus Rate", 0.5, 0.05, 8, "Hz", "log", dec=2)
add("chdepth", "Chorus Depth", 50)
add("width", "Width", 100, 0, 200)
col("DELAY")
add("dmix", "Delay", 0)
choice("dtime", "Delay Time", DIVS, 3)
add("dfb", "Delay Repeat", 40, 0, 95)
add("dtone", "Delay Tone", 60)
col("REVERB")
add("rmix", "Reverb", 25)
add("rsize", "Reverb Size", 60)
add("rdamp", "Reverb Damp", 45)
add("rmod", "Reverb Mod", 30)
col("TONE")
add("drive", "Drive", 0)
add("low", "Low", 0, -12, 12, "dB", dec=1)
add("high", "High", 0, -12, 12, "dB", dec=1)

page("PLAY")
col("KEYS")
choice("voices", "Voices", ["Mono", "Legato", "4", "8", "12"], 3)
add("glide", "Glide", 0, 0, 2000, "ms")
add("bend", "Bend", 2, 1, 24, "st", "int")
add("tune", "Fine Tune", 0, -100, 100, "ct")
col("HANDS")
choice("wheel", "Wheel", DEST, 0)
add("wheelamt", "Wheel Amt", 50, -100, 100)
choice("touch", "Pressure", DEST, 3)
add("touchamt", "Press Amt", 0, -100, 100)

# ---- keys: every flip of one is a press. Not on a Q-Link, not automatable ----
page("KEYS")
col("KEYS")
KEYS = [("rec", "Record"), ("play", "Play Motion"), ("undo", "Undo Motion"), ("wipe", "Clear Motion"), ("brback", "Browse Back"),
        ("brup", "Browse Up"), ("brdown", "Browse Down"), ("bropen", "Browse Load"),
        ("toA", "To A"), ("toB", "To B"), ("toC", "To C"), ("toD", "To D")]
for k, name in KEYS:
    add(k, name, 0, 0, 1, "", "bool")
for n in range(LINES):
    add("brpk%d" % (n + 1), "Browse Pick %d" % (n + 1), 0, 0, 1, "", "bool")

# ---- displays: the plugin writes them, the skin draws them ----
page("LIVE")
col("LIVE")
TEXTS = [("nameA", "Name A"), ("nameB", "Name B"), ("nameC", "Name C"), ("nameD", "Name D"), ("mtext", "Motion Text"), ("status", "Status"),
         ("info", "Sample Info"), ("brpath", "Browse Path")] + [("brl%d" % (n + 1), "Browse Line %d" % (n + 1)) for n in range(LINES)]
for k, name in TEXTS:
    add(k, name, 0, 0, 1, "", "bool")
add("mstate", "Motion State", 0, 0, 4, "", "int")          # 0 still, 1 armed, 2 recording, 3 overdub, 4 playing
PROGRESS = 60
add("mprog", "Motion Place", 0, 0, PROGRESS, "", "int")
add("livex", "Live X", 0.5, 0, 1, "", dec=3)
add("livey", "Live Y", 0.5, 0, 1, "", dec=3)
for i in range(BARS):
    add("bar%d" % (i + 1), "Bar %d" % (i + 1), 0, 0, 1, "", dec=2)
for i in range(DOTS):
    add("dotx%d" % (i + 1), "Dot X %d" % (i + 1), 0.5, 0, 1, "", dec=3)
    add("doty%d" % (i + 1), "Dot Y %d" % (i + 1), 0.5, 0, 1, "", dec=3)

# 0.1.1: a file of the Banks folder on a knob, for hosts without a touch screen. 0 = none. Appended last: the order is permanent
add("bank", "Bank", 0, 0, 99, "", "int")

ID = {p[0]: i for i, p in enumerate(params)}
assert len(ID) == len(params), "duplicate id"
assert len({p[1] for p in params}) == len(params), "duplicate name"
for lst, pos, pid in refs:
    lst[pos] = ID[pid]
SOUND = ID["rec"]            # below this: sound and sample parameters, all on the pages
LIVE0 = ID["nameA"]          # from here: displays the plugin writes
assert params[0][0] == "volume" and [params[i][0] for i in (1, 2, 3)] == ["bright", "formant", "time"]
# (page, function key, sub page)
TABS = [("MORPH", 0, 0), ("MOTION", 1, 0), ("SAMPLES", 2, 0), ("SOURCES", 3, 0), ("CUT", 3, 1), ("SHAPE", 4, 0), ("ENV", 4, 1),
        ("FX", 5, 0), ("PLAY", 5, 1)]


def generate():
    p = json.loads((root / "plugin.json").read_text(encoding="utf-8"))
    p.update(name="SampleMorphz", manufacturer="GreasyCratez", kind="instrument", version=VERSION, uid=UID, category="Synth",
             file32="VST/samplemorphz-arm32.so", file64="VST/samplemorphz-arm64.so", url="https://greasy.wtf/cratez", description=DESCRIPTION)
    (root / "plugin.json").write_text(json.dumps(p, indent=2) + "\n", encoding="utf-8")
    consts = dict(kSound="k" + params[SOUND][0], kLive0="k" + params[LIVE0][0], kBars=BARS, kDots=DOTS, kLines=LINES, kTakes=TAKES,
                  kModels=len(MODELS), kStones=len(STONES), kSourceCount=len(SOURCES), kPathCount=len(PATHS), kMine=len(PATHS) - 1,
                  kProgress=PROGRESS)
    src = ["// Written by tools/panel.py: do not edit. The order and the ids are permanent.", "#pragma once",
           '#include "mpc_plugin.h"', "namespace sm {", "enum Param { " + ", ".join("k" + a[0] for a in params) + ", Count };",
           "constexpr int " + ", ".join("%s = %s" % kv for kv in consts.items()) + ";",
           "static const char* const kStoneNames[kStones] = { " + ", ".join(json.dumps(s) for s in STONES) + " };",
           "inline mpc::Param descriptor(int i) {", "    switch (i) {"]
    for i, (pid, name, v, lo, hi, u, k, c, dec) in enumerate(params):
        if k == "choice":
            src.append('    case %d: return mpc::choiceParam("%s","%s",{%s},%d);' % (i, pid, name, ",".join(json.dumps(t) for t in c), v))
        elif k == "bool":
            src.append('    case %d: return mpc::boolParam("%s","%s",false);' % (i, pid, name))
        elif k == "int":
            src.append('    case %d: return mpc::intParam("%s","%s",%d,%d,%d,"%s");' % (i, pid, name, lo, hi, v, u))
        else:
            src.append('    case %d: return mpc::%sParam("%s","%s",%.6ff,%.6ff,%.6ff,"%s",%d);' % (i, k, pid, name, lo, hi, v, u, dec))
    (root / "src/sm_params.h").write_text("\n".join(src + ["    default: return {};", "    }", "}", "}"]) + "\n", encoding="utf-8")
    print("panel: %d parameters (%d sound, %d keys, %d display), %d tabs on 6 keys"
          % (len(params), SOUND, LIVE0 - SOUND, len(params) - LIVE0, len(TABS)))


if __name__ == "__main__":
    generate()
