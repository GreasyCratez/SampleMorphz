# SampleMorphz

![SampleMorphz playing a recorded motion](docs/screenshots/samplemorphz.png)

A morphing synthesizer for your own samples, for Akai MPC standalones. Put a WAV on each corner of a square. SampleMorphz
takes each one apart into 64 partials, 16 bands of noise and its own pitch movement, and the puck blends *those*: half way
between a bell and a voice is one new instrument, not two sounds at once. Then record the puck. Press **REC**, move it,
press **REC** again, and your motion loops in time with the MPC.

It is the sister of [Morphz](https://github.com/GreasyCratez/Morphz), which has formula sources and ten fixed paths only.

## Status

- **0.1.0, first release. Tested on an MPC Key 61.** The measurements below were made on a PC.
- Passed on the PC: every factory sample in tune within about 5 cents at three keys; a swap under a held note without a click;
  a recorded motion comes back within 1.5 % of the square; saving and reopening files and motions, plus 400 damaged saves;
  random settings at 44.1 / 48 / 96 kHz; all 32 programs levelled to -19 dB; browsing, loading, broken and missing
  files on Linux; the SDK validator, host simulator and preset report check.
- **CPU** on a PC: 8 voices about 3 % of one core, 12 voices with **Real** up about 8 %. An MPC is several times slower and has
  not been measured. If chords crackle, lower **Voices** (PLAY), then **Real** (CUT).

## Install

- Copy the folder `GreasyCratez - VST - SampleMorphz` into a `VST2 Plugins` folder at the top of an MPC drive.
- **MPC OS 3.10.1 or later**, with **Preferences → Enhancements (Beta) → Enable Enhancements** and
  **External Plugin Support** switched on.
- It is an **instrument**: it does **not** run on the MPC Sample.

## Your own samples

1. Make a folder called **`SampleMorphz Samples`** at the top of any drive and put WAV files in it, or browse to where they are.
2. Open **SAMPLES** (F3), press **A**, **B**, **C** or **D** for the corner, and touch a file.
3. The old sound keeps playing while the new one is analysed, then they swap.

- **WAV only**, 8 / 16 / 24 / 32 bit, mono or stereo, up to **12 seconds** (**Max Length**).
- **Single notes work best.** Their pitch is found automatically; correct it with **Root** (CUT). Chords, drums and noise have no
  single pitch: they play as recorded at C3 and, like in a sampler, run faster or slower on other keys.
- **Real Attack** lets the first moment be the recording itself, so a pluck keeps its pick. **Real** (CUT) mixes in the whole
  recording. Vowel, Odd Even and Stretch act on the partials only, not on the recording.
- **Keep** decides what a program change leaves alone: your sources, your motion, or both.
- A project remembers where your file is, not the audio. If the file is gone, the status line says so.

**Or without a touch screen:** put the files in `Content/Banks` inside the plugin folder. On SAMPLES, set **Load To** (Corner A to D) and turn **Bank** to a file: it loads there at once. Added files? Turn the knob back to None and it looks again. Updating the plugin replaces that folder, so keep a copy of your files.

## Recording a motion

1. On **MORPH** or **MOTION** press **REC**. It waits (amber).
2. Move the puck: by finger, with the Morph X / Y knobs, or by automation. It records from the first movement (red).
3. Press **REC** again, or let **Length** stop it. It loops at once (green), and **Path** is now **My Motion**.

| | |
|---|---|
| **Length** | Free, or 1 beat to 16 bars |
| **Begin** | at the first Touch, at a Note, or at the next Bar |
| **Mode** | New take, or Overdub: the motion keeps going and you repaint the parts you touch |
| **Snap** | a Free take ends on the next beat or bar, so it loops in time |
| **UNDO / CLEAR** | takes back the last recording (press again to redo) / empties the take |
| **Take** | eight takes in a project |

What you can do with it afterwards, and with the ten fixed paths too:

- **Morph X / Y** move the whole motion, **Path Size** scales it, **Path Turn** rotates it.
- **Speed**, **Direction** (forward, backward, ping pong), **Step** (jumps on the grid), **Smooth**, **Human** (never quite the same twice).
- **Path Start**: *Free* = one motion for all notes, *Note* = every note begins its own, *Once* = one run per note, like an envelope.
- **Fan** spreads the notes of a chord along the motion; **Vel Size** lets harder notes travel further.

A take is stored in beats, so it follows the tempo, and while the MPC plays it stays locked to the song position. Takes live in
the project, not in the programs.

## Pages (vertical Q-Link columns of four)

| Key | Page | What is on it |
|---|---|---|
| F1 | **MORPH** | the pad, REC and PLAY · MORPH X, Y, Size, Turn · PATH Path, Take, Speed, Start · SOUND Bright, Formant, Time, Volume |
| F2 | **MOTION** | the pad, REC, PLAY, UNDO, CLEAR · RECORD · PLAYBACK · TIMING |
| F3 | **SAMPLES** | file browser · LOAD Load To, Browse, Keep, Max Length · SAMPLE SOUND Real Attack, Keep Body, Pitch Life |
| F4 | **SOURCES**, again **CUT** | a column per corner: Source, Level, Tune, Tone · Start, Loop, Real, Root |
| F5 | **SHAPE**, again **ENV** | harmonics, spectral filter, voice, live spectrum · two envelopes, LFO, routing |
| F6 | **FX**, again **PLAY** | chorus, delay, reverb, tone · voices, wheel, pressure and a short guide |

## Factory sounds

32 formula spectra, 16 samples rendered from our own GreasyCratez synths (`tools/make_content.py`; none is anyone else's recording)
and 32 programs. **Your Turn** is the plain one to load your own files into.

## Limits

- No sampling inside the plugin, no AIFF / MP3 / FLAC, no MPE. Your Sample has a stand-in picture on SOURCES and CUT.
- Standalone MPCs only: no build for the MPC desktop software is shipped.

## Build

`python tools/build_all.py` (needs the MPC Plugin SDK, Pillow, NumPy, Zig). `python tools/files_test.py` needs WSL. How it works:
[docs/DESIGN.md](docs/DESIGN.md).

## Changes

- **0.1.1**: a `Banks` folder inside the plugin folder, with a Bank knob on the SAMPLES Q-Links, so your files load without a touch screen. Tested on the MPC Key 61 (MPC OS 3.11.0.12).
- **0.1.0**: first release.

## Contact

Found a bug? Open an issue here with the plugin version, your MPC model and MPC OS version.
Anything else: [support@greasy.wtf](mailto:support@greasy.wtf). New releases and announcements:
[Discord](https://greasy.wtf/discord). Made something with it? We love being tagged:
[X @GreasyCratez](https://x.com/GreasyCratez) · [Instagram @greasy.wtf](https://instagram.com/greasy.wtf) ·
[Reddit u/GreasyCratez](https://www.reddit.com/user/GreasyCratez/),
or post it in #show-and-tell on [Discord](https://greasy.wtf/discord).
All GreasyCratez plugins: [greasy.wtf/cratez](https://greasy.wtf/cratez) and [mpcplug.com](https://mpcplug.com).
The plugins are free. [Leave a tip](https://ko-fi.com/greazy).

## Licence

MIT (see [LICENSE](LICENSE)). Copyright (c) 2026 GreasyCratez. Fonts: SIL Open Font License, texts in `tools/fonts/`.
