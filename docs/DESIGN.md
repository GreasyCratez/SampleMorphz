# How SampleMorphz works

**Analysis** (`src/sm_analysis.h`, worker thread, 35 to 190 ms a sample on a PC). Pitch by normalised autocorrelation, a pitch
line, then 64 partials measured in windows of four periods, their inharmonicity, and what is left as 16 noise bands. Sounds without one
pitch ("free") get the strongest tones of their average spectrum instead. A loop is chosen by itself; Loop overrides it. The factory
samples ship their result as `.morph` files. **If the analyser changes**, run `build/analysis Content/Samples --write`
(`tests/analysis.cpp`); the build fails while they are out of date.

**Engine** (`src/sm_engine.h`, from Morphz). Up to 12 voices of 64 sines and 16 noise bands, blended partial by partial. Keep Body
holds a sample's resonances still when the key moves. The *Real* layer plays the recording in grains at the note's pitch.

**Motion** (`src/sm_motion.h`, audio thread, no allocation). A take is 32 points a beat, up to 64 beats. Position = puck + Size x Turn (point
minus the take's centre). One counter of cycles runs for all; while the MPC plays it is tied to the song position, jumps when the
transport jumps and is otherwise steered gently. The counter does not wrap at 1, so Drift and Steps no longer repeat early or jump
(they do in Morphz 0.2.0).

**Threads** (`src/SampleMorphz.cpp`). The worker reads, analyses and browses. The audio thread swaps a pointer after an 8 ms fade
and hands the old set back to be freed. Only the audio thread talks to the host: at most eight reports a block, none for two seconds
after a load. Key flips in those two seconds are not presses, because a project load flips keys too.

**State**: magic `SMO1`, the parameters by id, four file paths, eight takes.

**Skin** (redrawn 2026-12-22, so it does not look like a second Morphz): a field recorder. Mustard enamel, solid walnut cheeks with
rounded edges, black knobs; the pad is chart paper under glass, where four inks send rings out of the corners (A smooth, B scalloped,
C wavering, D toothed) and the motion is red ink. Red means the motion everywhere: REC, the pen, the path, MORPHZ in the name. Colours
are in `panel_geom.py` (`MUSTARD`, `PAPER`, `SRC` = an ink on glass, `INKS` = the same ink in print). `tools/panel.py` (parameters, pages) -> `panel_geom.py` ->
`panel_paint.py` -> Blender `render_plates.py` -> `make_skin.py`.

**Tests**: `tests/probe.cpp` (`pitch morph motion state bank stress speed`), `tests/analysis.cpp`, `tools/files_test.py` (WSL),
`tools/check_linux.sh` (ASan/UBSan/TSan, after files_test),
`tests/live_shot.cpp` (photographs of the desktop editor while a motion is recorded and played).
