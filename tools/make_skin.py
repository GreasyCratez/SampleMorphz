"""SampleMorphz's skin: live controls over the Blender plates.

    python tools/make_skin.py build/params.json skins --preview docs/skin-preview
"""
import argparse
import json
import os
import sys
from pathlib import Path
from PIL import Image, ImageDraw

here = Path(__file__).resolve().parent
sdk = Path(os.getenv("MPC_SDK", here.parents[2]))
sys.path.insert(0, str(sdk / "tools"))
from gen_ui import (  # noqa: E402
    Obj, obj, entry, component_definition as comp, action,
    knob_filmstrip_data, overlay_component, knob_overlay_data, dump_json,
)
import art, gc_mark, panel  # noqa: E402  # gc_mark prints the Greasy.wtf logo via panel_paint.py
import panel_geom as G  # noqa: E402
from knob_indent_line import indent_line_strip  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("params", type=Path)
ap.add_argument("out", type=Path)
ap.add_argument("--preview", type=Path, required=True)
args = ap.parse_args()
for path in (args.out, args.preview):
    path.mkdir(parents=True, exist_ok=True)

P = json.loads(args.params.read_text(encoding="utf-8"))["params"]
assert len(P) == len(panel.params) and all(p["name"] == q[1] for p, q in zip(P, panel.params)), \
    "panel.py and build/params.json disagree"

ID = panel.ID
CHASSIS = here / "chassis"
PTR = json.loads((CHASSIS / "pointer.json").read_text(encoding="utf-8"))

WARM = (250, 240, 220)
FOCUS = (176, 28, 18)
KNOB_BOX = 72
NAME_SIZE = 26
POINTER_FRAMES = 101
VALUE_SIZE = 28

MODELS = json.loads((args.params.parent / "pictures.json").read_text(encoding="utf-8"))
assert [m["name"] for m in MODELS] == panel.MODELS + panel.STONES, "build/pictures.json is out of date"
MODELS.append(None)                                   # Your Sample

# what the previews show in the places the plugin fills in while it plays
TEXT = {"nameA": "Solo Cello", "nameB": "Hello Robot", "nameC": "Temple Bell", "nameD": "Grandma Piano", "mtext": "Take 1: 2 bars",
        "status": "D is Grandma Piano", "info": "Corner D: 4.2 s, G3", "path": "My Motion", "take": "1", "loadto": "Corner D", "startB": "20.9 %",
        "modelA": "Solo Cello", "modelB": "Hello Robot", "modelC": "Temple Bell", "modelD": "Your Sample",
        "brpath": "/media/az01-internal/SampleMorphz Samples", "brl1": "[Field Recordings]", "brl2": "[Vocals]", "brl3": "Bus Station Hum",
        "brl4": "Grandma Piano", "brl5": "Kettle Boiling", "brl6": "Mum Singing", "brl7": "Rain On Tent"}
names = panel.SOURCES
SHOW = {ID["model" + c]: names.index(TEXT["model" + c]) / (len(names) - 1.0) for c in "ABCD"}
SHOW.update({ID["path"]: 1.0, ID["mstate"]: 1.0, ID["mprog"]: 0.62, ID["loadto"]: 1.0, ID["startB"]: 0.22})
for k in range(panel.DOTS):
    SHOW[ID["dotx1"] + 2 * k], SHOW[ID["dotx1"] + 2 * k + 1] = art.gesture(k / panel.DOTS)
SHOW[ID["livex"]], SHOW[ID["livey"]] = art.gesture(0.62)
SHOW.update({ID["bar1"] + b: v / 11.0 for b, v in enumerate([10, 9, 9, 7, 8, 6, 7, 5, 6, 4, 5, 3, 3, 2, 2, 1])})


def handle(i): return "Parameter %d" % i
def rect(*v): return " ".join(str(int(round(x))) for x in v)
def argb(c): return "ff%02x%02x%02x" % tuple(c[:3])
def norm(i): return SHOW.get(i, P[i]["default"])


assets = {}
defs = {"knob overlay": overlay_component("KnobOverlay", knob_overlay_data(False), "ff1c1a18")}
tabs, links, touch = [], [], []
ACTS = [
    action("Mouse Down", "Q-Link", "Data", ""),
    action("Double Click", "Show Overlay", "Data", "knob overlay"),
    action("Enter Pressed", "Show Overlay", "Data", "knob overlay"),
]


def asset(name, make):
    if name not in assets:
        assets[name] = make()
    return name


def frame_of(name, frames, v):
    im = assets[name]
    h = im.height // frames
    f = min(frames - 1, max(0, int(round(v * (frames - 1)))))
    return im.crop((0, f * h, im.width, (f + 1) * h))


def shown(i):
    return TEXT.get(panel.params[i][0]) or P[i]["display"]


def value_label(col, size, just="left"):
    return obj(
        ("version", 1),
        ("textStyle", obj(
            ("version", 1),
            ("font", obj(("version", 1), ("name", "Titillium Web"), ("style", "SemiBold"), ("height", float(size)))),
            ("colour", argb(col)),
            ("justification", just + " verticallyCentred"),
            ("case", "Original"),
        )),
        ("type", "Value"),
        ("handleName", "Data"),
    )


def focus(w, h, col):
    return entry(
        "focus", "Focus",
        obj(("version", 1), ("backgroundColour", "10ffffff"), ("outlineColour", argb(col)),
            ("backgroundInset", 1.0), ("outlineThickness", 2.0)),
        rect(0, 0, w, h), "No", "Show", "WhenFocussed",
    )


def film(file, frames, animated=False):
    pairs = [("version", 2), ("imageType", "FilmStrip"), ("colour", "0"),
             ("image", file), ("numFrames", frames), ("handleName", "Data")]
    if animated:
        pairs.append(("animated", True))
    return Obj(pairs)


def picture(name, file, frames, i, x, y):
    im = assets[file]
    w, h = im.width, im.height // frames
    kids.append(entry(name, "Image", film(file, frames), rect(x, y, w, h), "No", "Show", "Always",
                      remap=[("Data", handle(i))]))
    fg.alpha_composite(frame_of(file, frames, norm(i)), (int(x), int(y)))


def still(name, file, x, y):
    im = assets[file]
    kids.append(entry(name, "Image", obj(("version", 2), ("imageType", "Regular"), ("colour", "0"), ("image", file)),
                      rect(x, y, im.width, im.height), "No", "Show", "Always"))
    fg.alpha_composite(im, (int(x), int(y)))


def pointer_strip():
    c = KNOB_BOX / 2.0
    return indent_line_strip(
        KNOB_BOX, POINTER_FRAMES, (c, c + PTR["dy"]), (PTR["rx"], 0), (0, -PTR["ry"]),
        sweep=G.SWEEP, rho=(0.16, 0.95), width=0.19, depth=1.0, paint=(250, 246, 238),
    )


def live_text(x, y, w, h, s, size, col, just="left"):
    at = {"left": (x, "lm"), "horizontallyCentred": (x + w / 2.0, "mm"), "right": (x + w, "rm")}[just]
    ImageDraw.Draw(fg).text((at[0], y + h / 2.0), s, font=art.font(int(round(size * 0.72)), "bold"), fill=col, anchor=at[1])


def label(i, x, y, w, h, size, col=WARM, just="left"):
    kids.append(entry(P[i]["name"], "Label", value_label(col, size, just), rect(x, y, w, h), "No", "Show", "Always", remap=[("Data", handle(i))]))
    live_text(x, y, w, h, shown(i), size, col, just)


def cell(i, q, col):
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    p = G.parts(q)
    kx, ky = p["knob"]
    wx0, wy0, wx1, wy1 = p["window"]
    pid = panel.params[i][0]
    size = 24 if x1 - x0 < 220 else NAME_SIZE if pid.startswith("model") else VALUE_SIZE
    file = asset("pointer.png", pointer_strip)
    text_w = wx1 - wx0 - 12
    for t in P[i]["choices"] or [P[i]["display"]]:
        if art.font(int(round(size * 0.72)), "bold").getlength(t) > text_w:
            sys.exit("%s: '%s' does not fit its glass" % (P[i]["name"], t))
    key = "cell %d %d %d %s" % (w, text_w, size, argb(col))
    if key not in defs:
        defs[key] = comp(
            ACTS,
            [
                focus(w, h, FOCUS),
                entry("knob", "Knob", knob_filmstrip_data(file, POINTER_FRAMES),
                      rect(kx - x0 - KNOB_BOX / 2, ky - y0 - KNOB_BOX / 2, KNOB_BOX, KNOB_BOX), "No", "Show", "Always"),
                entry("value", "Label", value_label(col, size), rect(wx0 - x0 + 9, wy0 - y0, text_w, wy1 - wy0), "No", "Show", "Always"),
            ],
            "00000000",
        )
    kids.append(entry(P[i]["name"], key, obj(("version", 1), ("handleName", "Data")),
                      rect(x0, y0, w, h), "Yes", "Hide", "Always", remap=[("Data", handle(i))]))
    touch.append((len(tabs), P[i]["name"], x0, y0, w, h))
    live_text(wx0 + 9, wy0, text_w, wy1 - wy0, shown(i), size, col)
    fg.alpha_composite(frame_of(file, POINTER_FRAMES, norm(i)), (int(kx - KNOB_BOX / 2), int(ky - KNOB_BOX / 2)))


def begin(name):
    global bg, fg, kids
    bg = Image.open(CHASSIS / ("plate_%s.png" % name.lower())).convert("RGBA")
    assert bg.size == (G.W, G.H)
    fg = Image.new("RGBA", bg.size)
    kids = []


def qmap(groups):
    q = {13 + c - 4 * r: v for c, col in enumerate(groups) for r, v in enumerate(col)}
    return Obj(("Q-Link %d" % n, q.get(n, -1)) for n in range(1, 17))


def finish(name, groups, boxes):
    num = len(tabs)
    _, key, sub = panel.TABS[num]
    assert panel.TABS[num][0] == name
    file = "page_%d.png" % num
    assets[file] = bg.convert("RGB")
    tabs.append(obj(
        ("version", 1),
        ("tabName", name),
        ("fnKeyIndex", key),
        ("fnKeySubIndex", sub),
        ("componentDefinition", comp([], kids, "ffd2a040", bg_image=file)),
        ("qlinkBoundsData", boxes),
    ))
    links.append(obj(("Tab", key + 1), ("SubTab", sub + 1), ("Bank Direction", "Column"), ("Q-Links", qmap(groups))))
    im = bg.copy()
    im.alpha_composite(fg)
    im.convert("RGB").save(args.preview / ("%d-%s.png" % (num + 1, name)))
    d = ImageDraw.Draw(im)
    for b in boxes:
        x, y, w, h = map(int, b.split())
        d.rounded_rectangle((x, y, x + w, y + h), 6, outline=(220, 60, 30), width=2)
    im.convert("RGB").save(args.preview / ("%d-%s (Q-Link frames).png" % (num + 1, name)))


def key(pid, q):
    """a whole key cap is the touch area; the cap itself is in the plate"""
    x0, y0, x1, y1 = q
    w, h = x1 - x0, y1 - y0
    off = asset("clear_%dx%d.png" % (w, h), lambda: Image.new("RGBA", (w, h), (0, 0, 0, 0)))
    lamp = {"rec": ("mstate", 5, lambda: art.rec_strip(w, h)), "play": ("mstate", 5, lambda: art.play_strip(w, h))}.get(pid)
    if pid[:2] == "to":
        lamp = ("loadto", 4, lambda: art.corner_strip(w, h, "ABCD".index(pid[2])))
    if lamp:                                                  # the lamp first: the button must be on top or it gets no touch
        picture(pid + " lamp", asset("lit_%s.png" % pid, lamp[2]), lamp[1], ID[lamp[0]], x0, y0)
    data = obj(("version", 2), ("onImage", off), ("offImage", off), ("buttonId", 1), ("numButtonsInGroup", 1),
               ("handleName", "Data"), ("gestureBehaviour", "Instant"))
    name = "key %d %d" % (w, h)
    defs[name] = comp([], [entry("button", "Button", data, rect(0, 0, w, h), "No", "Show", "Always")], "00000000")
    kids.append(entry(P[ID[pid]]["name"], name, obj(("version", 1), ("handleName", "Data")), rect(x0, y0, w, h), "Yes", "Hide", "Always",
                      remap=[("Data", handle(ID[pid]))]))
    touch.append((len(tabs), P[ID[pid]]["name"], x0, y0, w, h))


def pad_of(x, y, image):
    return obj(("version", 1), ("xPositionHandle", handle(x)), ("yPositionHandle", handle(y)), ("image", image))


def on_table(file, ix, iy):
    im = assets[file]
    fg.alpha_composite(im, (int(G.TABLE[0] + norm(ix) * G.SQ - im.width / 2), int(G.TABLE[1] + (1 - norm(iy)) * G.SQ - im.height / 2)))


def table():
    """The chart paper: the corner names, the path's dots, the pen, and on top the player's puck."""
    x0, y0, x1, y1 = G.TABLE
    bg.alpha_composite(art.field(), (x0, y0))
    for s, letter in enumerate("ABCD"):
        c = G.corner(s)
        nx, ny, nw, nh = c["name"]
        label(ID["name" + letter], nx, ny, nw, nh, 27, tuple(int(v * .50) for v in G.INKS[s]), c["just"])
    box = rect(0, 0, G.SQ, G.SQ)
    dots = []
    for k in range(panel.DOTS):                               # fainter at its beginning, so it shows which way it goes
        file = asset("dot_%d.png" % (k // 6), lambda: art.dot(15 + k // 6, 135 + 40 * (k // 6)))
        ix = ID["dotx1"] + 2 * k
        dots.append(entry("dot %d" % (k + 1), "XYPad", pad_of(ix, ix + 1, file), box, "No", "Show", "Always"))
        on_table(file, ix, ix + 1)
    asset("live.png", art.live_puck)
    asset("puck.png", art.puck)
    dots.append(entry("light", "XYPad", pad_of(ID["livex"], ID["livey"], "live.png"), box, "No", "Show", "Always"))
    on_table("live.png", ID["livex"], ID["livey"])
    defs["live table"] = comp([], dots, "00000000", ignore_mouse=True)
    kids.append(entry("live table", "live table", obj(("version", 1), ("handleName", "Data")), rect(x0, y0, G.SQ, G.SQ), "No", "Show", "Always"))
    kids.append(entry("morph pad", "XYPad", pad_of(ID["mx"], ID["my"], "puck.png"), rect(x0, y0, G.SQ, G.SQ), "No", "Show", "Always"))
    touch.append((len(tabs), "morph pad", x0, y0, G.SQ, G.SQ))
    on_table("puck.png", ID["mx"], ID["my"])
    gx0, gy0, gx1, gy1 = G.strip_glass(name)                  # the recorder's window
    label(ID["mtext"], gx0 + 14, gy0 + 4, gx1 - gx0 - 28, 40, 31, WARM)
    w = gx1 - gx0 - 28
    picture("place", asset("place_%d.png" % w, lambda: art.progress_strip(w)), panel.PROGRESS + 1, ID["mprog"], gx0 + 14, gy1 - 18)


def spectrum():
    for b in range(panel.BARS):
        file = asset("bar_%02d.png" % (b + 1), lambda: art.bar_strip(art.spectrum_colour(b / (panel.BARS - 1.0))))
        picture("bar %d" % (b + 1), file, art.BAR_FRAMES, ID["bar1"] + b, *G.bar_xy(b))


def windows():
    """SOURCES: the partials of what sits on each corner. CUT: its wave, dark before the Start."""
    for c in range(4):
        x0, y0, x1, y1 = G.column_window(name, c)
        w, h = x1 - x0, y1 - y0
        wash = Image.new("RGBA", (w, h), tuple(int(v * .5) for v in G.SRC[c]) + (70,))
        bg.alpha_composite(wash, (x0, y0))
        draw = art.partials_picture if name == "SOURCES" else art.wave_picture
        file = asset("%s.png" % name.lower(), lambda: art.strip([draw(m, w, h, WARM) for m in MODELS]))
        picture("picture " + "ABCD"[c], file, len(MODELS), ID["model" + "ABCD"[c]], x0, y0)
        if name == "CUT":
            picture("start " + "ABCD"[c], asset("start.png", lambda: art.start_strip(w, h)), art.START_FRAMES, ID["start" + "ABCD"[c]], x0, y0)
        fx0, fy0, fx1, _ = G.columns(name)[c][1]
        label(ID["name" + "ABCD"[c]], fx0 + 128, fy0 + 2, fx1 - fx0 - 142, 28, 26, tuple(int(v * .50) for v in G.INKS[c]), "right")


def files():
    x0, y0, x1, y1 = G.LIST_GLASS
    d = ImageDraw.Draw(bg)
    mid = G.LINE_Y + G.LINE_H * (panel.LINES // 2)
    veil = Image.new("RGBA", bg.size)
    ImageDraw.Draw(veil).rectangle([x0 + 4, mid, x1 - 5, mid + G.LINE_H - 1], fill=G.AMBER + (54,))
    bg.alpha_composite(veil)
    for n in range(panel.LINES + 1):
        y = G.LINE_Y + G.LINE_H * n
        d.line([x0 + 8, y, x1 - 9, y], fill=(58, 54, 50))
    label(ID["brpath"], x0 + 14, G.PATH_Y, x1 - x0 - 28, 30, 25, (190, 180, 164))
    for n in range(panel.LINES):
        y = G.LINE_Y + G.LINE_H * n
        label(ID["brl1"] + n, x0 + 14, y, x1 - x0 - 28, G.LINE_H, 30, WARM)
        key("brpk%d" % (n + 1), (x0 + 4, y, x1 - 4, y + G.LINE_H))
    label(ID["status"], x0 + 14, G.STATUS_Y + 2, x1 - x0 - 28, 32, 27, G.AMBER)
    label(ID["info"], x0 + 14, G.INFO_Y, x1 - x0 - 28, 32, 27, (190, 180, 164))


def build_page():
    begin(name)
    {"MORPH": table, "MOTION": table, "SAMPLES": files, "SOURCES": windows, "CUT": windows, "SHAPE": spectrum}.get(name, lambda: None)()
    for pid, q in G.keys(name).items():
        key(pid, q)
    _, _, _, _, row0, pitch, ch = G.layout(name)
    groups, boxes = [], []
    for c, (caption, (fx0, fy0, fx1, fy1), col) in enumerate(G.columns(name)):
        k = G.corner_of(name, c)
        for i, q in col:
            cell(i, q, WARM if k is None else tuple(int(a + (b - a) * .45) for a, b in zip(G.SRC[k], WARM)))
        groups.append([i for i, _ in col])
        boxes.append(rect(fx0 + 3, row0 - 3, fx1 - fx0 - 6, pitch * (len(col) - 1) + ch + 6))
    if name == "SAMPLES":   # Bank beside Load To on the Q-Links (all a host without a touch screen has); Browse goes to the third column
        groups = [[ID["bank"], ID["loadto"]] + [i for i in groups[0] if i not in (ID["loadto"], ID["browse"])], groups[1], [ID["browse"]]]
        assert len(groups[0]) == 4
    finish(name, groups, boxes)


for name in G.PAGES:
    build_page()
art.tile_art().save(args.params.parent / "tile_art.png")

# the 16 knobs in the MPC's Program mode: MORPH's columns, then the filter, envelope and effects
PROGRAM_MODE = [
    ["mx", "my", "psize", "protate"],
    ["path", "take", "speed", "ptrig"],
    ["bright", "formant", "time", "volume"],
    ["cutoff", "aatk", "arel", "rmix"],
]

# Overlap & completeness checks
for a in range(len(touch)):
    for b in range(a + 1, len(touch)):
        ta, na, ax, ay, aw, ah = touch[a]
        tb, nb, bx, by, bw, bh = touch[b]
        if ta == tb and ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah:
            sys.exit("touch areas overlap on page %d: %s / %s" % (ta + 1, na, nb))

placed = {n for _, n, *_ in touch}
missing = [p[1] for p in panel.params[:panel.LIVE0] if p[1] not in placed]
assert not missing, "not on any page: %s" % missing
assert len(tabs) == len(panel.TABS)

total = 0
for name, im in assets.items():
    im.save(args.out / name, optimize=True)
    if not name.startswith("page_"):
        total += im.width * im.height * 4
print("skin: %d images, strips unpack to %.1f MB (pages %.1f MB)" %
      (len(assets), total / 1e6, len(tabs) * 1280 * 628 * 4 / 1e6))

strings = [obj(("key", handle(p["index"])), ("value", p["choices"]))
           for p in P if p["choices"] and panel.params[p["index"]][6] == "choice"]
info = obj(("version", 1), ("type", "CompleteDescription"))
tui = obj(
    ("version", 1),
    ("componentDefinitions", obj(
        ("version", 2),
        ("importFiles", []),
        ("localComponentDefinitions", [obj(("key", k), ("value", v)) for k, v in defs.items()]),
    )),
    ("replacementStrings", strings),
    ("info", info),
    ("tabs", tabs),
)
q = obj(
    ("version", 4),
    ("info", info),
    ("Screen Mode Q-Links", obj(("version", 4), ("map", links))),
    ("Program Mode Q-Links", qmap([[ID[k] for k in col] for col in PROGRAM_MODE])),
)
for fn, data in (("TUI", obj(("pageData", tui))), ("Q-Links", q)):
    (args.out / (fn + ".json")).write_text(dump_json(data) + "\n", encoding="utf-8")
