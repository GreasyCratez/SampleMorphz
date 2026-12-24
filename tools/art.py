"""SampleMorphz artwork that is not part of the rendered panel, drawn from code (Pillow + NumPy).

What lies under the glass: the chart paper (four inks, one a corner, their rings crossing where the sounds mix), the
player's puck, the red pen that shows the sound, the ink dots that draw the path; the spectrum's bars; the pictures of the sources;
the lit keys and the recorder's progress line. And the Sounds mode tile.
"""
import math
from functools import lru_cache
from pathlib import Path
import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont
import panel
import panel_geom as G

HERE = Path(__file__).resolve().parent
BONE = (238, 236, 228)
SRC = G.SRC
RUN = [G.AMBER, (244, 150, 66), (232, 92, 48)]
BAR_FRAMES = 12                                # the plugin reports the bars in elevenths


@lru_cache(None)
def font(size, kind="semi"):
    name = {"semi": "BarlowSemiCondensed-SemiBold.ttf", "medium": "BarlowSemiCondensed-Medium.ttf",
            "black": "TitilliumWeb-Black.ttf", "bold": "TitilliumWeb-Bold.ttf"}[kind]
    return ImageFont.truetype(str(HERE / "fonts" / name), size)


def strip(frames):
    w, h = frames[0].size
    im = Image.new("RGBA", (w, h * len(frames)))
    for i, f in enumerate(frames):
        im.paste(f, (0, i * h))
    return im


def spectrum_colour(t):
    """A colour of the run amber - orange - red, t = 0..1."""
    stops = RUN
    x = max(0.0, min(0.9999, t)) * (len(stops) - 1)
    i = int(x)
    f = x - i
    return tuple(int(round(a + (b - a) * f)) for a, b in zip(stops[i], stops[i + 1]))


# ---- the chart paper --------------------------------------------------------------------------------------------
def rings(n, full=True):
    """The four inks on paper, n x n: A top left, B top right, C bottom left, D bottom right. Each source sends rings
    out from its corner, each with its own hand (smooth, scalloped, wavering, toothed); where they cross are the hybrids."""
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / (n - 1)
    out = np.ones((n, n, 3), np.float32) * (np.array(G.PAPER, np.float32) / 255.0)
    px = 1.0 / (n - 1)
    step = 1 / 20.0
    for k, ink in enumerate(G.INKS):
        cx, cy = k % 2, k // 2
        dx, dy = np.abs(xx - cx), np.abs(yy - cy)
        r = np.sqrt(dx * dx + dy * dy)
        a = np.arctan2(dy, dx)
        grow = np.clip(r / 0.5, 0, 1)
        wob = (0.0 * a, 0.0065 * np.abs(np.sin(a * 14)), 0.0045 * np.sin(a * 16), 0.0045 * (np.abs((a * 8 / math.pi * 2) % 1 - 0.5) * 4 - 1))[k] * grow
        phase = ((r + wob) / step) % 1.0
        dist = np.minimum(phase, 1 - phase) * step                          # to the middle of the nearest line
        weight = np.clip(1.0 - r / 0.86, 0, 1)
        half = (0.0010 + 0.0026 * weight ** 1.5)                             # bold at the corner, a hair far away
        line = np.clip((half - dist) / px * 0.5 + 0.5, 0, 1) * np.clip(weight * 1.25, 0, 0.80)
        wash = 0.24 * np.clip(1 - r / 0.62, 0, 1) ** 1.4
        cover = np.clip(line + wash, 0, 1)[:, :, None]
        out *= 1 - cover * (1 - np.array(ink, np.float32) / 255.0)          # inks multiply, as in print
    return Image.fromarray((np.clip(out, 0, 1) * 255).astype(np.uint8), "RGB")


def field(n=G.SQ):
    """The paper under the glass: the inks, a faint chart grid, the corners' letters."""
    s = 3
    m = n * s
    im = rings(m).convert("RGBA")
    over = Image.new("RGBA", im.size)
    od = ImageDraw.Draw(over)
    for k in range(1, 8):                                            # eight divisions: hairlines, the centre lines stronger
        p = round(k * (m - 1) / 8)
        c = (70, 58, 40, 96 if k == 4 else 40)
        od.line((p, 0, p, m), fill=c, width=s)
        od.line((0, p, m, p), fill=c, width=s)
    for k in range(1, 40):                                           # ticks along the centre lines, a chart's fine scale
        p = round(k * (m - 1) / 40)
        t = (6 if k % 5 == 0 else 3.5) * s
        od.line((p, m / 2 - t, p, m / 2 + t), fill=(70, 58, 40, 96), width=s)
        od.line((m / 2 - t, p, m / 2 + t, p), fill=(70, 58, 40, 96), width=s)
    f = font(44 * s, "black")                                        # each corner's letter in a clean patch of its ink
    for k, letter in enumerate("ABCD"):
        x = m - 36 * s if k % 2 else 36 * s
        y = m - 36 * s if k // 2 else 36 * s
        od.ellipse((x - 26 * s, y - 26 * s, x + 26 * s, y + 26 * s), fill=G.INKS[k] + (255,))
        od.text((x, y - s), letter, font=f, fill=G.PAPER + (255,), anchor="mm")
    im.alpha_composite(over)
    im = im.resize((n, n), Image.Resampling.LANCZOS)
    # glass: the frame's shade along the top and left, a soft glare across the upper left
    yy, xx = np.mgrid[0:n, 0:n].astype(np.float32) / (n - 1)
    shade = np.clip(1 - yy / 0.045, 0, 1) ** 1.6 * 120 + np.clip(1 - xx / 0.035, 0, 1) ** 1.6 * 90
    shade += np.clip(1 - (1 - yy) / 0.02, 0, 1) ** 2 * 40 + np.clip(1 - (1 - xx) / 0.02, 0, 1) ** 2 * 40
    im.alpha_composite(Image.fromarray(np.dstack([shade * 0 + 34, shade * 0 + 24, shade * 0 + 10, np.clip(shade, 0, 255)]).astype(np.uint8), "RGBA"))
    mask = Image.new("L", (n * 4, n * 4), 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, n * 4 - 1, n * 4 - 1), 7 * 4, fill=255)
    im.putalpha(mask.resize((n, n), Image.Resampling.LANCZOS))
    return im


def puck(size=76):
    """The player's puck: a black ring with an ivory line on it and four sight marks, clear in the middle."""
    s = 4
    im = Image.new("RGBA", (size * s, size * s))
    c = size * s / 2
    shadow = Image.new("RGBA", im.size)
    R = size * s * 0.41
    ImageDraw.Draw(shadow).ellipse((c - R + s, c - R + 4 * s, c + R + s, c + R + 4 * s), outline=(30, 18, 4, 170), width=int(size * s * 0.13))
    im.alpha_composite(shadow.filter(ImageFilter.GaussianBlur(2.4 * s)))
    d = ImageDraw.Draw(im)
    for r, col, wd in ((0.43, (24, 21, 20, 255), 0.135), (0.385, BONE + (255,), 0.030)):
        R = size * s * r
        d.ellipse((c - R, c - R, c + R, c + R), outline=col, width=int(size * s * wd))
    for k in range(4):
        a = math.pi / 2 * k
        p0, p1 = size * s * 0.10, size * s * 0.29
        d.line((c + p0 * math.cos(a), c + p0 * math.sin(a), c + p1 * math.cos(a), c + p1 * math.sin(a)), fill=(24, 21, 20, 255), width=2 * s)
    return im.resize((size, size), Image.Resampling.LANCZOS)


def live_puck(size=60):
    """Where the sound really is (after the path, envelope, wheel): the pen, wet red ink with a light on it."""
    s = 4
    im = Image.new("RGBA", (size * s, size * s))
    c = size * s / 2
    q = lambda d, r, col, ox=0, oy=0: d.ellipse((c - r * size * s + ox, c - r * size * s + oy, c + r * size * s + ox, c + r * size * s + oy), fill=col)
    q(ImageDraw.Draw(im), 0.27, G.RED + (120,))
    im = im.filter(ImageFilter.GaussianBlur(size * s * 0.07))
    d = ImageDraw.Draw(im)
    q(d, 0.185, G.PAPER + (255,))
    q(d, 0.150, G.RED + (255,))
    q(d, 0.040, (255, 214, 196, 230), -0.045 * size * s, -0.05 * size * s)
    return im.resize((size, size), Image.Resampling.LANCZOS)


def dot(size, alpha):
    """One of the ink dots that draw the path; a paper edge keeps it clear of the rings."""
    s = 6
    im = Image.new("RGBA", (size * s, size * s))
    d = ImageDraw.Draw(im)
    c, r = size * s / 2, size * s * 0.34
    d.ellipse((c - r * 1.40, c - r * 1.40, c + r * 1.40, c + r * 1.40), fill=G.PAPER + (min(255, alpha + 20),))
    d.ellipse((c - r, c - r, c + r, c + r), fill=G.RED + (alpha,))
    return im.resize((size, size), Image.Resampling.LANCZOS)


# ---- the spectrum -----------------------------------------------------------------------------------------------
def bar_strip(colour):
    """One bar: lit segments in its own colour (hotter towards the top), the rest just visible on the glass."""
    frames = []
    seg, gap = 6, 3
    rows = (G.BAR_H + gap) // (seg + gap)
    for f in range(BAR_FRAMES):
        im = Image.new("RGBA", (G.BAR_W, G.BAR_H))
        d = ImageDraw.Draw(im)
        lit = round(f / (BAR_FRAMES - 1) * rows)
        for r in range(rows):
            y1 = G.BAR_H - 1 - r * (seg + gap)
            t = r / max(1, rows - 1)
            col = tuple(min(255, int(c * (0.78 + 0.22 * t) + 255 * 0.30 * t * t)) for c in colour) + (255,) if r < lit \
                else tuple(int(c * 0.9) for c in colour) + (34,)
            d.rounded_rectangle((0, y1 - seg + 1, G.BAR_W - 1, y1), 1, fill=col)
        frames.append(im)
    return strip(frames)


# ---- what sits on a corner ----------------------------------------------------------------------------------------
def blank_picture(w, h, colour):
    """Your Sample: nobody knows how it looks before it is there."""
    s = 3
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    for k in range(29):
        x = (w / 2.0 + (k - 14) * 8.4) * s
        a = (0.16 + 0.84 * abs(math.sin(k * 0.9) * math.cos(k * 0.37))) * math.exp(-((k - 14) / 11.0) ** 2) * (h / 2.0 - 6) * s
        d.line((x, h * s / 2 - a, x, h * s / 2 + a), fill=colour + (150,), width=3 * s)
    return im.resize((w, h), Image.Resampling.LANCZOS)


def partials_picture(src, w, h, colour):
    """The partials as lines over log frequency (height = level in dB, two moments of the note), the noise as a haze."""
    if src is None:
        return blank_picture(w, h, colour)
    s = 3
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    lo, hi = math.log2(0.45), math.log2(70)

    def X(ratio):
        return (math.log2(max(ratio, 0.45)) - lo) / (hi - lo) * (w * s - 12 * s) + 6 * s

    def Y(a, top):
        return max(0.0, min(1.0, 1 + 20 * math.log10(max(a, 1e-6) / top) / 48))
    top = max(src["early"] + src["late"]) or 1.0
    ntop = max(max(src["noise"]), top * 0.2)
    base = h * s - 3 * s
    if max(src["noise"]) > 1e-4:
        pts = [(6 * s, base)] + [(X(80 * 2 ** (b * 7.4 / 15) / 110), base - Y(n, ntop) * (h * s - 8 * s) * 0.8) for b, n in enumerate(src["noise"])]
        d.polygon(pts + [(w * s - 6 * s, base)], fill=colour + (56,))
    for key, alpha in (("late", 110), ("early", 255)):
        for r, a in zip(src["ratio"], src[key]):
            y = Y(a, top)
            if y > 0.02 and r < 70:
                d.line((X(r), base, X(r), base - y * (h * s - 8 * s)), fill=colour + (alpha,), width=2 * s if key == "early" else s)
    d.line((4 * s, base + s, w * s - 4 * s, base + s), fill=colour + (90,), width=s)
    return im.resize((w, h), Image.Resampling.LANCZOS)


def wave_picture(src, w, h, colour):
    """A recording's outline; for a formula, three turns of its wave."""
    if src is None:
        return blank_picture(w, h, colour)
    s = 3
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    mid, half, inner = h * s / 2.0, (h / 2.0 - 5) * s, (w - 12) * s
    if "peaks" in src:
        top = max(src["peaks"])
        n = (w - 12) // 2
        for k in range(n):
            p = max(src["peaks"][k * 256 // n:(k + 1) * 256 // n + 1]) / top
            x = 6 * s + (k + 0.5) * inner / n
            d.line((x, mid - max(1.0, p * half), x, mid + max(1.0, p * half)), fill=colour + (235,), width=int(1.4 * s))
    else:
        top = max(abs(v) for v in src["wave"]) or 1.0
        d.line([(6 * s + inner * k / 255.0, mid - v / top * half * 0.9) for k, v in enumerate(src["wave"])], fill=colour + (240,), width=int(2.2 * s), joint="curve")
    return im.resize((w, h), Image.Resampling.LANCZOS)


START_FRAMES = 40


def start_strip(w, h):
    """Start: what lies before it is in the dark."""
    frames = []
    for f in range(START_FRAMES):
        im = Image.new("RGBA", (w, h))
        x = 6 + int(round((w - 12) * 0.95 * f / (START_FRAMES - 1)))
        d = ImageDraw.Draw(im)
        if f:
            d.rectangle((0, 0, x, h), fill=(8, 8, 9, 190))
        d.line((x, 2, x, h - 3), fill=(255, 250, 238, 255), width=2)
        d.polygon(((x - 1, 2), (x + 9, 2), (x - 1, 12)), fill=(255, 250, 238, 255))
        frames.append(im)
    return strip(frames)


# ---- lit keys and the progress line ----------------------------------------------------------------------------------
def lit(w, h, colour, alpha):
    """A key's lamp: a bright edge and a wash, over the rendered cap."""
    s = 4
    im = Image.new("RGBA", (w * s, h * s))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle((s, s, (w - 1) * s, (h - 1) * s), 6 * s, fill=colour + (alpha // 11,), outline=colour + (alpha,), width=5 * s)
    soft = im.filter(ImageFilter.GaussianBlur(2.6 * s))
    soft.alpha_composite(im)
    return soft.resize((w, h), Image.Resampling.LANCZOS)


def rec_strip(w, h):
    """by Motion State: still, armed, recording, overdub, playing"""
    none = Image.new("RGBA", (w, h))
    return strip([none, lit(w, h, (255, 196, 120), 235), lit(w, h, (255, 96, 70), 255), lit(w, h, (255, 96, 70), 255), none])


def play_strip(w, h):
    none = Image.new("RGBA", (w, h))
    return strip([none, none, none, none, lit(w, h, (112, 226, 150), 240)])


def corner_strip(w, h, corner):
    none = Image.new("RGBA", (w, h))
    return strip([lit(w, h, (255, 250, 236), 255) if k == corner else none for k in range(4)])


def progress_strip(w, h=8):
    frames = []
    for f in range(panel.PROGRESS + 1):
        im = Image.new("RGBA", (w * 2, h * 2))
        d = ImageDraw.Draw(im)
        d.rounded_rectangle((0, 0, w * 2 - 1, h * 2 - 1), h, fill=(255, 255, 255, 26))
        x = f / panel.PROGRESS * (w * 2 - 1)
        if x > h * 2:
            d.rounded_rectangle((0, 0, x, h * 2 - 1), h, fill=(250, 226, 184, 255))
        frames.append(im.resize((w, h), Image.Resampling.LANCZOS))
    return strip(frames)


# ---- the gesture on the tile and in the previews -------------------------------------------------------------------------
def gesture(t):
    """a hand-drawn loop, t = 0..1, in 0..1"""
    a = 2 * math.pi * t
    return (0.52 + 0.30 * math.sin(a + 0.3) + 0.07 * math.sin(2 * a + 1.9), 0.52 + 0.20 * math.cos(a) + 0.17 * math.sin(2 * a + 0.35))


def tile_art():
    """the Sounds mode tile: the chart paper with a recorded motion across it, mustard above and below"""
    n = 1080
    im = rings(n * 2).resize((n, n), Image.Resampling.LANCZOS).crop((0, 320, n, 760)).convert("RGBA")
    over = Image.new("RGBA", im.size)
    d = ImageDraw.Draw(over)
    pts = []
    for k in range(400):
        t = 2 * math.pi * k / 400.0 + 0.9                              # a loop round the name, not behind it
        x, y = math.cos(t), math.sin(t)
        pts.append((n * (0.5 + 0.465 * math.copysign(abs(x) ** 0.55, x)), 220 + (118 + 12 * math.sin(3 * t)) * math.copysign(abs(y) ** 0.7, y)))
    for k in range(0, 400, 14):
        x, y = pts[k]
        r = 6 + 9 * (k / 400.0) ** 1.4
        d.ellipse((x - r - 3, y - r - 3, x + r + 3, y + r + 3), fill=G.PAPER + (255,))
        d.ellipse((x - r, y - r, x + r, y + r), fill=G.RED + (120 + int(135 * k / 400),))
    im.alpha_composite(over)
    e = ImageDraw.Draw(im)
    for y in (0, 440 - 44):
        e.rectangle((0, y, n, y + 44), fill=G.MUSTARD + (255,))
    for y in (44, 440 - 50):
        e.rectangle((0, y, n, y + 6), fill=(28, 23, 18, 255))
    return im.convert("RGB")
