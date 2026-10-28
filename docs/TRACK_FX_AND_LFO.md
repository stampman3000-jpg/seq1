# Track FX and contextual LFOs

## Choosing an insert

Each track has one insert: **NONE**, **TAPE**, **COMB**, **FORMANT**, or **REVERB**. Open **Shift+E**, press **Right** to switch from SOUND to FX, turn the encoder or use Up/Down, then confirm with the encoder click or action key. Left returns to sound engines. The track FX page is reached with the existing Ctrl+Left/Right page navigation. With NONE, its left area reads **ADD TRACK FX**; with an insert selected, its controls occupy that area. The four sends remain on the right.

The route is track → insert → main mix and shared sends. Tape/Buffer keeps its previous controls, step locks and LFO routes. New/reset tracks start with NONE. Choosing TAPE starts with its saved/default MIX (normally zero), so turn MIX up to hear it. Choosing NONE skips insert DSP after a short transition. Tape's delay history is suspended while inactive, as it was when its MIX was zero; its settings remain available when reselected.

On a switch there is a 5 ms crossfade. If another selection arrives during that fade it waits for the current fade to finish. Comb, Formant and Reverb state is cleared in constant time once faded out, so their old tails cannot return unexpectedly. During a transition both inserts can run briefly; only the selected one runs steadily. There are no effect-type P-locks; the effect's parameters have independent step locks.

## Comb

The Comb is a mono track insert with a pitchable short delay and bipolar feedback. Its sound depends strongly on the input spectrum and pitch; a setting may emphasize some notes and cancel others.

- **TUNE**: approximate delay pitch, 35–8000 Hz on supported 32/44.1/48/96 kHz rates.
- **FDB**: 50 is neutral; lower values use negative feedback, higher values positive feedback. Extremes produce stronger resonances.
- **DAMP**: 0 bright, 99 dark.
- **DRIVE**: 0 clean, increasing values add saturation to the loop.
- **MIX**: dry-to-wet. When the selected Comb's MIX goes to zero it fades dry over approximately 3 ms; its internal delay continues to run while selected, allowing later mix changes to reveal its current tail. Select NONE to skip the insert entirely.

All five controls have P-locks and the LFO destinations C.TUN, C.FDB, C.DMP, C.DRV and C.MIX. The feedback loop has a transparent-at-low-level safety knee; dense tracks can still load the main mix.

`build/track-fx/comb_audition.wav` plays the same synthetic loop dry, then with positive feedback, then modulated negative feedback. All three use the same fixed preview trim; no device or effects sends are involved.

## Formant and Reverb

**FORMANT** is a three-resonance vocal filter. VOWEL sweeps between A, E, I, O and U, SHIFT moves the formants by up to an octave either side of 50, RESO raises their resonance, DRIVE adds saturation and MIX blends dry/wet. Moving or modulating VOWEL on harmonically rich material gives a talking quality; SHIFT and RESO reshape its character. Its five controls can be P-locked or targeted by LFO.

**REVERB** is a mono insert, before the four shared sends. SIZE changes the room scale, DECAY sets the tail length (approximately 0.2–8 seconds), DAMP darkens it, DIFFUSE moves from more distinct echoes towards a smoother tail, and MIX blends dry/wet. It complements the existing shared stereo reverb rather than replacing it. All five controls can be P-locked or targeted by LFO. Both inserts continue to evolve while selected at zero MIX and are cleared after switching away.

## LFO routing and filter page

On the shared filter/LFO page, the action key opens a routing popup on the chosen LFO row. Arrows select a slot and field; the encoder changes the focused value. Shift+arrows or +/- still edit; Space, Enter, Escape, or a fresh encoder click closes. A held click at entry must be released first. The header displays slot/field position and the bottom shows the target track's engine, insert and destination index.

The destination list follows the **target track**, including cross-track routes: PRISM shows SCAN/BANK/GRIT/SUB, LATEX shows GRIP/SURF/POS/PUSH, RUNG shows EDGE/MEM/LOG/CLK FIN, and Sample/Grain show their usable sample and grain targets. The selected insert's destinations appear for the target, including USB track 8. Generic filter/pitch/level destinations remain where the relevant audio path uses them. Two added engine-aware destinations target the main character and motion controls: for example PRISM WARP/TRVL, LATEX TENS/SPD, RUNG feedback/CLK, FM feedback/RATIO, and the corresponding Dual, Perc and String parameters. String has feedback but no motion destination. Existing numeric routes are never rewritten on an engine/FX change. An out-of-list saved route is labeled **SAVED**; this means it is preserved, not necessarily silent, because some historical IDs are aliases. Editing that field selects from the currently applicable list.

The filter and envelope now use dim frames, a clean ADSR curve, a focused curve node, and visible lock dots. Existing filter/LFO controls and navigation remain.

## Saves and compatibility

Patterns/projects now save as version 9, adding track-level pitch sweep depth/time, bit reduction and glide to version 8's FX settings. Those four values were not saved in older files and cannot be recovered from them. Version 7 and 8 retain their selected insert and settings. Existing version 2–6 files load with TAPE selected, even if the track MIX is zero: an old step lock or LFO can still raise the mix later. Old sound presets likewise default to TAPE. New sound presets append optional tails; a partial tail is rejected without changing the live track. Old files are not rewritten until saved.

A Soundboy build that only understands earlier versions cannot open newly saved v9 patterns/projects; update the Pi build before transferring those files. This pass does not deploy to the Pi.

## Verification and limits

`python3 tools/run_track_fx_test.py` builds the Mac target and uses temporary save slots. It runs actual audio callbacks against the pre-pass source snapshot `build/track-fx-start/Audio_Engine.cpp`: dry, Tape, Tape P-lock, Tape LFO and reverb-send renders are bit-identical. It compares existing insert and engine renders against the v7 snapshot and checks the new inserts' P-lock and LFO routing, legacy loads and v9 round trips, real input handlers, existing engine controls, contextual LFO destinations and P-lock framebuffer pixels. It also exercises FX type transitions, rapid changes, tail clearing, feedback, control sweeps and supported sample rates.

Mac-only stress fixtures render one second with 32 synth voices, eight Comb or eight Reverb inserts with their parameters modulated by fast LFOs and a shared reverb send. Elapsed time and callback deadline counts are printed by the test, but this is not a Pi timing certification. Eight preallocated Comb states use about 385 KiB, eight Reverb states about 577 KiB and Formant about 1.2 KiB; the existing Tape buffers remain allocated. Diagnostics show insert-path time as **I** (previously T). No audio-device initialization, transport clock, hardware interface, or master-send algorithm was changed.

Before a separately authorized Pi rollout, retain the previous build. Play and change inserts on sustained notes; test all knobs, step locks and cross-track LFO routes; save/reload old and new patterns; try dense eight-track playback with sends while watching the I/CPU/deadline diagnostics. Listen for audible clicks, resonance level and effect-tail behaviour on the hardware.
