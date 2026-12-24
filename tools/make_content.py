"""Makes the 16 factory samples in Content/Samples from GreasyCratez' own synths (all MIT, all ours, no recordings).

    python tools/make_content.py [name ...]

One held note each, around C, dry where the synth allows it: what a morph likes best. A part is (synth, program,
notes, gain); notes are "start:note:velocity:length" in seconds. Crate Loop is the one rhythm, copied from Strataz.
"""
import json
import pathlib
import re
import shutil
import subprocess
import sys
import wave

import numpy as np

root = pathlib.Path(__file__).resolve().parents[1]
plugins = root.parent
sim = root.parents[1] / ".sdk-tools/host_sim.exe"
OUT = root / "Content/Samples"
TMP = root / "build/content"
SR = 44100

# name: (synth, program, notes, seconds)
C = {
    "Silver Flute": ("Breathz", "Silver Flute", ["0:72:96:4.2"], 4.8),
    "Solo Cello": ("Breathz", "Solo Cello", ["0:48:98:4.4"], 5.0),
    "String Room": ("Velvetz", "Velvet Ensemble", ["0:60:92:4.2"], 5.0),
    "Oo Then Ah": ("Velvetz", "Oo Then Ah", ["0:60:96:4.4"], 5.0),
    "Hello Robot": ("Voxbotz", "Hello Robot", ["0:48:100:4.0"], 4.4),
    "Steel String": ("Acousticz", "Lead Steel", ["0:60:104:4.6"], 5.0),
    "Upright": ("Uprightz", "Gut And Ebony", ["0:36:104:3.6"], 4.0),
    "Stage Tine": ("Tinez", "Brass and Steel", ["0:60:100:4.6"], 5.0),
    "Gospel Organ": ("Drawbarz", "Gospel Shout", ["0:60:100:4.0"], 4.4),
    "Tenor Horn": ("Breathz", "Tenor Subtone", ["0:55:100:4.0"], 4.6),
    "Koto": ("Breathz", "Koto", ["0:60:104:3.8"], 4.2),
    "Temple Bell": ("Breathz", "Temple Bell", ["0:60:100:5.4"], 6.0),
    "Acid Line": ("Monoz", "Cascade Growl", ["0:36:110:2.6"], 3.0),
    "Wind Harp": ("Breathz", "Wind Harp", ["0:60:92:4.6"], 5.4),
    "Vowel Talk": ("Breathz", "Vowel Talker", ["0:48:100:4.2"], 4.6),
}


def make(name):
    synth, prog, notes, seconds = C[name]
    dll = next((plugins / synth / "build/native").glob("*.dll"))
    txt = subprocess.run([sim, dll, "dump"], capture_output=True).stdout.decode("utf-8", "replace")
    names = json.loads("[" + re.search(r'"programs":\s*\[(.*?)\]', txt, re.S).group(1) + "]")
    wav = TMP / (name + ".wav")
    r = subprocess.run([sim, dll, "render", "--out", wav, "--program", str(names.index(prog)), "--notes", ",".join(notes),
                        "--seconds", "%.3f" % seconds, "--bpm", "90"], capture_output=True)
    if r.returncode:
        raise SystemExit("%s: %s" % (name, r.stdout.decode(errors="replace")[-400:]))
    with wave.open(str(wav)) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, w.getnchannels()).astype(np.float64) / 32768
    loud = np.abs(x).max(axis=1)
    top = loud.max()
    assert top > 0.01, name + " is silent"
    first = max(0, int(np.argmax(loud > top * 0.01)) - 64)          # no waiting before the note
    x = x[first:]
    fade = int(0.05 * SR)
    x[-fade:] *= np.linspace(1, 0, fade)[:, None]
    x *= 0.8 / top
    out = np.round(x * 32767).astype("<i2")
    with wave.open(str(OUT / (name + ".wav")), "wb") as w:
        w.setnchannels(x.shape[1]); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes(out.tobytes())
    print("%-14s %.2f s  rms %.1f dB" % (name, len(x) / SR, 20 * np.log10(np.sqrt(np.mean(x ** 2)))))


if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    TMP.mkdir(parents=True, exist_ok=True)
    for name in sys.argv[1:] or C:
        make(name)
    shutil.copy(plugins / "Strataz/Content/Samples/Crate Loop.wav", OUT / "Crate Loop.wav")
