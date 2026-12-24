"""panel_paint.py - the print on SampleMorphz's mustard enamel (3x screen pixels), and on its key caps.

    python tools/panel_paint.py     writes tools/chassis/print_<page>.png and key_<name>.png

Black ink on mustard, like a field recorder; the only colours are the four corners' inks and the motion's red. Uses gc_mark.stamp for
the Greasy.wtf logo (never text).
"""
import math
import os
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gc_mark  # noqa: E402
import panel  # noqa: E402
import panel_geom as G  # noqa: E402

S = 3
ENAMEL = G.MUSTARD
INK = (28, 23, 18)
SOFT = (56, 39, 14)
RULE = (132, 98, 38)
PEN = (176, 28, 18)
OUT = os.path.join(HERE, "chassis")


def deep(c, f=0.72):
    """a colour, darker"""
    return tuple(int(v * f) for v in c)


def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(os.path.join(HERE, "fonts", name), int(round(size * S)))


def text(d, x, y, s, size, fill=INK, anchor="lm", track=0.0, kind="semi"):
    f = font(size, kind)
    if not track:
        d.text((x * S, y * S), s, font=f, fill=fill, anchor=anchor)
        return f.getlength(s) / S
    w = sum(f.getlength(c) for c in s) / S + track * (len(s) - 1)
    cx = x - w / 2.0 if anchor[0] == "m" else x - w if anchor[0] == "r" else x
    for c in s:
        d.text((cx * S, y * S), c, font=f, fill=fill, anchor="l" + anchor[1])
        cx += f.getlength(c) / S + track
    return w


def frame(d, box, title, tab=INK):
    x0, y0, x1, y1 = box
    d.rounded_rectangle([x0 * S, y0 * S, x1 * S, y1 * S], radius=9 * S, outline=SOFT, width=int(1.4 * S))
    f = font(19)
    w = sum(f.getlength(c) for c in title) / S + 1.8 * (len(title) - 1)
    d.rounded_rectangle([x0 * S, y0 * S, (x0 + w + 30) * S, (y0 + G.TAB_H) * S], radius=9 * S, fill=tab)
    d.rectangle([x0 * S, (y0 + 12) * S, (x0 + 12) * S, (y0 + G.TAB_H) * S], fill=tab)
    d.rectangle([(x0 + w + 18) * S, y0 * S, (x0 + w + 30) * S, (y0 + 12) * S], fill=tab)
    text(d, x0 + 15, y0 + G.TAB_H / 2.0 - 0.5, title, 19, (244, 238, 226), "lm", 1.8)


def scale(d, x, y, bipolar, steps=0):
    r = G.KNOB[0] * G.PPU
    n = steps if 2 <= steps <= 12 else 11
    for i in range(n):
        a = math.radians(-G.SWEEP / 2.0 + G.SWEEP * i / (n - 1))
        major = i in (0, n - 1) or (n % 2 == 1 and i == n // 2) or 2 <= steps <= 12
        centre = bipolar and n % 2 == 1 and i == n // 2
        p = [(x + q * math.sin(a), y - q * math.cos(a)) for q in (r + 5, r + (13 if centre else 12 if major else 9.5))]
        d.line([(p[0][0] * S, p[0][1] * S), (p[1][0] * S, p[1][1] * S)], fill=INK if major else SOFT,
               width=int((3.2 if centre else 2.2 if major else 1.5) * S))


def enamel():
    """baked enamel: one flat colour with a very fine grain"""
    rng = np.random.default_rng(8)
    h, w = G.H * S, G.W * S
    speck = Image.fromarray((rng.random((h // 2, w // 2)) * 255).astype(np.uint8)).resize((w, h), Image.BILINEAR).filter(ImageFilter.GaussianBlur(1.1))
    v = (np.asarray(speck, np.float32) - 127) * .05
    im = np.array(ENAMEL, np.float32)[None, None] + v[..., None] * np.array([1, .95, .7], np.float32)
    return Image.fromarray(np.clip(im, 0, 255).astype(np.uint8))


def squiggle(d, x, y, w, h):
    """the badge: a drawn motion and the pen at its end"""
    pts = [(x + w * t / 60.0, y - h / 2.0 * math.sin(t / 60.0 * 2 * math.pi * 1.25) * (0.55 + 0.45 * t / 60.0)) for t in range(61)]
    d.line([(px * S, py * S) for px, py in pts], fill=INK, width=int(2.6 * S), joint="curve")
    px, py = pts[-1]
    d.ellipse([(px - 5) * S, (py - 5) * S, (px + 5) * S, (py + 5) * S], fill=PEN)


def header(im, d, page):
    gc_mark.stamp(im, 64 * S, int((G.HEADER_Y - 100 / gc_mark.ASPECT / 2) * S), 100 * S, INK)
    x = 182 + text(d, 182, G.HEADER_Y - 1, "SAMPLE", 31, INK, "lm", 3.6, "black") + 6
    x += text(d, x, G.HEADER_Y - 1, "MORPHZ", 31, PEN, "lm", 3.6, "black") + 20
    d.line([x * S, (G.HEADER_Y - 14) * S, x * S, (G.HEADER_Y + 14) * S], fill=SOFT, width=int(1.4 * S))
    text(d, x + 20, G.HEADER_Y, G.SUBTITLE[page], 22, SOFT, "lm", 0.4, "medium")
    w = text(d, G.W - 74, G.HEADER_Y, page, 22, INK, "rm", 3.2)
    x1 = G.W - 74 - w - 16
    squiggle(d, x1 - 40, G.HEADER_Y, 34, 20)
    d.line([44 * S, 57 * S, (G.W - 44) * S, 57 * S], fill=RULE, width=int(1.2 * S))


def paint(page, ground):
    im = ground.copy()
    d = ImageDraw.Draw(im)
    header(im, d, page)
    for c, (caption, box, _) in enumerate(G.columns(page)):
        k = G.corner_of(page, c)
        frame(d, box, caption, INK if k is None else deep(G.INKS[k], .80))
    if page in G.REC_KEYS:
        for s in range(4):
            c = G.corner(s)
            text(d, c["letter"][0], c["letter"][1], "ABCD"[s], 28, deep(G.INKS[s], .58), c["letter"][2], 0, "black")
    if page == "SAMPLES":
        frame(d, G.LIST_FRAME, "FILES")
        text(d, 628, 77, "TOUCH A LINE TO OPEN OR LOAD IT", 18, SOFT, "rm", 1.2)
    for i, cell in G.cells(page):
        p = G.parts(cell)
        par = panel.params[i]
        n = len(par[7]) if par[6] == "choice" else par[4] if par[0] == "take" else 0
        scale(d, p["knob"][0], p["knob"][1], par[3] < 0, n)
        text(d, p["name"][0], p["name"][1], G.short(i), 22, INK, "lm", 1.1 if len(G.short(i)) > 10 else 1.4)
    for box, title, x, y, lines in G.notes(page):
        if box:
            frame(d, box, title)
        for line in lines:
            text(d, x, y, line, 23, SOFT, "lm", 0.2, "medium")
            y += 31 if line else 16
    im.save(os.path.join(OUT, "print_%s.png" % page.lower()))


DARK = ((44, 42, 42), (238, 230, 214))
KEY_COLOUR = {"rec": ((168, 40, 30), (255, 236, 226))}
KEY_COLOUR.update({"to" + c: (G.INKS[k], G.PAPER) for k, c in enumerate("ABCD")})


def key_print(name, box):
    w, h = box[2] - box[0], box[3] - box[1]
    base, ink = KEY_COLOUR.get(name, DARK)
    im = Image.new("RGB", (w * S, h * S), base)
    d = ImageDraw.Draw(im)
    cx, cy = w / 2.0, h / 2.0
    s = G.KEY_TEXT[name]
    if name in ("rec", "play", "undo", "wipe"):
        y, r = cy - 12, 11
        if name == "rec":
            d.ellipse([(cx - r) * S, (y - r) * S, (cx + r) * S, (y + r) * S], fill=ink)
        elif name == "play":
            d.polygon([((cx - 9) * S, (y - r) * S), ((cx + 13) * S, y * S), ((cx - 9) * S, (y + r) * S)], fill=ink)
        elif name == "undo":
            d.arc([(cx - 11) * S, (y - 8) * S, (cx + 11) * S, (y + 14) * S], 190, 60, fill=ink, width=int(3.6 * S))
            d.polygon([((cx - 18) * S, (y - 1) * S), ((cx - 3) * S, (y - 1) * S), ((cx - 11) * S, (y + 11) * S)], fill=ink)
        else:
            for q in (-1, 1):
                d.line([((cx - 9) * S, (y - 9 * q) * S), ((cx + 9) * S, (y + 9 * q) * S)], fill=ink, width=int(4 * S))
        text(d, cx, cy + 20, s, 20, ink, "mm", 1.2)
    else:
        text(d, cx, cy, s, 30 if len(s) == 1 else 22, ink, "mm", 0.6, "black" if len(s) == 1 else "semi")
    im.save(os.path.join(OUT, "key_%s.png" % name))


if __name__ == "__main__":
    os.makedirs(OUT, exist_ok=True)
    ground = enamel()
    for page in G.PAGES:
        paint(page, ground)
        for name, box in G.keys(page).items():
            key_print(name, box)
    print("print: %d pages" % len(G.PAGES))
