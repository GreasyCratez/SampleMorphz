"""panel_geom.py - where everything sits on SampleMorphz's nine pages, in final screen pixels (1280 x 628).

The print painter (panel_paint.py), the Blender bake (render_plates.py) and the skin (make_skin.py) all read this one
file, so the art, the hardware and the touch areas cannot drift apart. It needs only panel.py.

Camera is orthographic, tilted TILT degrees: panel rectangles stay rectangles, raised knob caps shift up by
height * sin(TILT) * PPU pixels.
"""
import math

import panel

W, H = 1280, 628
PPU = 100.0
TILT = 15.0
CT = math.cos(math.radians(TILT))
PANEL_Z = 0.42
CHEEK = 36
KNOB = (0.33, 0.37)
CAP = 0.56
SWEEP = 270.0

HEADER_Y = 32
COL_TOP, COL_BOT = 64, 620
TAB_H = 26
CELL_H = 124
WIN_H = 42

# the enamel, and the four corners' inks: A orange, B blue, C green, D plum. SRC is an ink as light (on glass, in a
# lamp), INKS the same one printed on the paper or the panel. The motion is always red.
MUSTARD = (232, 182, 78)
PAPER = (232, 223, 200)
SRC = [(244, 138, 84), (112, 176, 232), (128, 196, 126), (206, 158, 218)]
INKS = [(188, 78, 22), (28, 92, 150), (40, 112, 58), (116, 54, 128)]
RED = (206, 38, 26)
AMBER = (246, 190, 88)
CREAM = (250, 240, 220)

# page -> x of the first column, column width, gap, top of the frames, first cell, row pitch, cell height
LAYOUT = {
    "MORPH": (550, 223, 8, 158, 192, 107, 102),
    "MOTION": (550, 223, 8, 158, 192, 107, 102),
    "SAMPLES": (656, 286, 8, 64, 98, 129, 124),
    "SOURCES": (44, 292, 8, 64, 182, 108, 104),
    "CUT": (44, 292, 8, 64, 182, 108, 104),
}
PLAIN = (44, 292, 8, 64, 98, 129, 124)


def layout(page):
    return LAYOUT.get(page, PLAIN)


def cell_rect(page, c, r):
    x0, w, gap, _, row0, pitch, ch = layout(page)
    x = x0 + (w + gap) * c
    return (x + 5, row0 + pitch * r, x + w - 5, row0 + pitch * r + ch)


def parts(cell):
    x0, y0, x1, y1 = cell
    d = (y1 - y0 - CELL_H) // 2            # the shorter cells keep the same picture, closed up
    return dict(knob=(x0 + 50, y0 + 66 + d), name=(x0 + 104, y0 + 36 + d), window=(x0 + 100, y0 + 56 + d, x1 - 9, y0 + 56 + d + WIN_H))


# ---- the chart paper, on MORPH and MOTION in the same place ----------------------------------------------------------
SQ = 468
TABLE = (56, 100, 56 + SQ, 100 + SQ)
LABEL_Y = (76, 598)                        # the corner names: above and below the table


def corner(s):
    """Corner s (0-3 = A B C D): its lamp's centre, where its letter is printed, its name's box and side."""
    right, low = s % 2, s // 2
    y = LABEL_Y[low]
    if right:
        return dict(lamp=(TABLE[2] - 9, y), letter=(TABLE[2] - 26, y, "rm"), name=(TABLE[2] - 50 - 186, y - 16, 186, 32), just="right")
    return dict(lamp=(TABLE[0] + 9, y), letter=(TABLE[0] + 26, y, "lm"), name=(TABLE[0] + 50, y - 16, 186, 32), just="left")


# ---- the recorder's strip over the columns -----------------------------------------------------------------------------
STRIP = (550, 66, 1235, 148)
REC_KEYS = {"MORPH": ("rec", "play"), "MOTION": ("rec", "play", "undo", "wipe")}


def strip_key(n):
    return (554 + n * 86, 70, 554 + n * 86 + 78, 144)


def strip_glass(page):
    return (554 + 86 * len(REC_KEYS[page]) + 6, 72, 1229, 142)


# ---- SAMPLES: the browser ----------------------------------------------------------------------------------------------
LIST_FRAME = (44, COL_TOP, 642, COL_BOT)
LIST_GLASS = (58, 96, 628, 538)
PATH_Y, LINE_Y, LINE_H, STATUS_Y, INFO_Y = 98, 130, 48, 468, 502
LIST_KEYS = {"to" + c: (58 + n * 64, 552, 58 + n * 64 + 56, 610) for n, c in enumerate("ABCD")}
LIST_KEYS.update({k: (324 + n * 77, 552, 324 + n * 77 + 71, 610) for n, k in enumerate(("brback", "brup", "brdown", "bropen"))})

# ---- SHAPE: the live spectrum -------------------------------------------------------------------------------------------
SPECTRUM = (962, 104, 1218, 330)
BAR_W, BAR_H = 12, 206


def bar_xy(b):
    x0, y0, x1, y1 = SPECTRUM
    step = (x1 - x0 - 12) / 16.0
    return (int(round(x0 + 6 + step * b + (step - BAR_W) / 2.0)), y0 + (y1 - y0 - BAR_H) // 2)


def column_window(page, c):
    """SOURCES and CUT: the glass over a column's cells."""
    x0, w, gap, top, row0, _, _ = layout(page)
    x = x0 + (w + gap) * c
    return (x + 14, top + TAB_H + 12, x + w - 14, row0 - 8)


def glasses(page):
    if page in REC_KEYS:
        return [TABLE, strip_glass(page)]
    if page == "SAMPLES":
        return [LIST_GLASS]
    if page in ("SOURCES", "CUT"):
        return [column_window(page, c) for c in range(4)]
    return [SPECTRUM] if page == "SHAPE" else []


def keys(page):
    if page in REC_KEYS:
        return {k: strip_key(n) for n, k in enumerate(REC_KEYS[page])}
    return dict(LIST_KEYS) if page == "SAMPLES" else {}


KEY_TEXT = {"rec": "REC", "play": "PLAY", "undo": "UNDO", "wipe": "CLEAR", "brback": "BACK", "brup": "UP", "brdown": "DOWN",
            "bropen": "LOAD", "toA": "A", "toB": "B", "toC": "C", "toD": "D"}

PAGES = [t[0] for t in panel.TABS]
SUBTITLE = {
    "MORPH": "four corners, one puck",
    "MOTION": "press REC, move the puck, keep it",
    "SAMPLES": "your own WAVs on the corners",
    "SOURCES": "what sits on each corner",
    "CUT": "which part of the sample, and how much of it",
    "SHAPE": "harmonics, filter, voice",
    "ENV": "two envelopes, one LFO",
    "FX": "chorus, delay, reverb",
    "PLAY": "voices, wheel and pressure",
}

# (column, lines): a column the page does not have becomes a frame of its own (first line = its title)
NOTES = {
    "SAMPLES": [(1, ["Real Attack: the first", "moment is your recording."])],
    "SHAPE": [(3, ["SPECTRUM", "The partials as they", "sound now, low to high.", "", "All of this happens on the", "partials themselves, so",
                   "nothing aliases."])],
    "FX": [(3, ["Delay follows the tempo.", "Volume is on MORPH."])],
    "PLAY": [
        (2, ["RECORD A MOTION", "1  Press REC on MORPH.", "2  Move the puck: it", "    records from there.", "3  Press REC again. It",
             "    loops, in time.", "", "Then the puck moves the", "whole motion, Size scales", "it, Turn rotates it.", "",
             "Path Start: Note gives", "each note its own run."]),
        (3, ["YOUR SAMPLES", "WAV files on the drive.", "The folder SampleMorphz", "Samples is listed first.", "",
             "Pick a corner (A B C D),", "touch a file. Single notes", "find their own pitch;", "for others set Root, or", "play from C3.", "",
             "Keep: try programs", "without losing yours."]),
    ],
}

PREFIX = ("Path ", "Record ", "Morph ", "Amp ", "Mod ", "Chorus ", "Delay ", "Reverb ", "A ", "B ", "C ", "D ", "LFO ", "Filter ")
NAMES = {"mx": "MORPH X", "my": "MORPH Y", "path": "PATH", "vellevel": "VEL LEVEL", "attack": "REAL ATTACK", "life": "PITCH LIFE",
         "msmooth": "SMOOTH", "cutlen": "MAX LENGTH", "dfb": "REPEAT", "chorus": "CHORUS", "dmix": "DELAY", "rmix": "REVERB",
         "lfodelay": "DELAY", "fenv": "ENVELOPE", "fkey": "KEY TRACK"}


def short(i):
    pid, name = panel.params[i][:2]
    if pid in NAMES:
        return NAMES[pid]
    for pre in PREFIX:
        if name.startswith(pre) and len(name) > len(pre):
            name = name[len(pre):]
            break
    return name.upper()


def columns(page):
    """[(caption, frame, [(parameter, cell)])]"""
    x0, w, gap, top, _, _, _ = layout(page)
    out = []
    for c, (caption, ids) in enumerate(panel.pages[page]):
        x = x0 + (w + gap) * c
        out.append((caption, (x, top, x + w, COL_BOT), [(i, cell_rect(page, c, r)) for r, i in enumerate(ids)]))
    return out


def corner_of(page, c):
    """which corner a column belongs to, or None"""
    return c if page in ("SOURCES", "CUT") else None


def cells(page):
    return [q for _, _, col in columns(page) for q in col]


def notes(page):
    x0, w, gap, top, row0, pitch, _ = layout(page)
    n = len(panel.pages[page])
    out = []
    for c, lines in NOTES.get(page, []):
        x = x0 + (w + gap) * c
        if c >= n:
            y = SPECTRUM[3] + 34 if page == "SHAPE" else top + 62
            out.append(((x, top, x + w, COL_BOT), lines[0], x + 18, y, lines[1:]))
        else:
            out.append((None, None, x + 18, row0 + pitch * len(panel.pages[page][c][1]) + 24, lines))
    return out
