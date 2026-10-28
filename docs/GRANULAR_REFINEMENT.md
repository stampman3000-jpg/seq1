# Granular refinement and visible Sampler looping — 26 October 2026

Implemented in the Mac build. No Pi deployment and no audio-device/startup changes.

## Controls

Sampler keeps its existing controls and playback. The loop target at the lower left now displays **both 1S and LP**, with the current choice framed. Select that target and turn the encoder to toggle; hold a step to lock it as before. LS/LE retain their original meaning inside the selected sample/slice range. Four ordinary Sample renders (one-shot/looping, whole/sliced) match the pre-pass floating-point output exactly.

Granular uses the former inactive Sample loop targets for three separate parameters:

- **DIR**: FWD, REV, RND. RND chooses direction independently for each grain.
- **DRIFT**: independent per-grain pitch drift, up to ±1.5 semitones at 99.
- **SPRAY**: increasingly frequent harmonic interval choices, up to a 60% chance per grain at 99. Ratios are 1/2, 4/3, 3/2, 2.

SCAT now scatters position only. SIZE no longer secretly introduces reverse or harmonic shifts. Set DIR=FWD, DRIFT=0, SPRAY=0 for stable pitched grains, then add each kind of movement deliberately. These parameters support track edits, step locks and existing lock highlighting. No extra pages or navigation gestures.

SS/SE define the region available to new grains (SE is displayed as the absolute end; the existing underlying LEN parameter is unchanged). POS is relative to that region; SCAT stays inside it. Each grain latches its bounds at birth and wraps/interpolates within those bounds. Existing grains finish inside their original region when a lock changes it. The drawing now places the grain cloud inside the same selected region.

## Audio

- Granular-only clean +3 dB trim after the existing saturation/filter path. This does not normalize source recordings; quiet samples can still need more track volume.
- Overlap compensation uses grain-window energy, with a floor preserving sparse grain fades. Newborn or dying near-silent grains no longer turn down established grains just by being counted.
- Grain lifetime follows output sample count independently of pitch. SIZE spans approximately 2 ms to 1 s at every supported sample rate/pitch.
- Switching a held voice from Grain to Sample releases its grain pool. A Grain algorithm lock on a Sample track honors Granular sustain.
- The fixed 16-grain voice pool and global 128-grain cap remain. No allocation, locks, I/O or logging was added to processing.

FM, Dual, String, Perc, effects, audio initialization and clock source files were unchanged during this pass.

## Saving

PAT/PRJ version 6 appends the three new track parameters and step locks. Version 5 patterns/projects and older sound presets load with direction FWD and drift/spray off; their new step locks default to unset. Sound presets use an optional three-value tail. New saves require this updated build; older application builds cannot be expected to read v6 PAT/PRJ. Existing files are only rewritten when explicitly saved.

## Verification

`python3 tools/run_granular_test.py` builds the Mac target and runs device-free tests. The A/B comparison requires the saved pre-pass source at `build/grain-start/src/Sampler_Engine.cpp`.

Passed: four bit-identical Sample renders; looping and one-shot termination; grain timing at 32/44.1/48/96 kHz and ±24 semitones; SS/LEN step-lock containment including interpolation, reverse and scatter; empty/one-frame sources; independent direction/drift/spray locks; overlap behavior; 128-grain budget; choke/release; Sample/Grain algorithm locks; actual encoder handlers; all 134 UI controls and focused/unfocused lock markers; isolated v6 save round trips/clamps and v5/old-preset loads. Tests use temporary slots, not user projects.

WAVs and real OLED raster previews are under `build/grain-check/`. WAVs share a fixed -12 dB preview trim to allow headroom; they are not source-normalized or final-bus loudness measurements. Mac build and offline DSP checks do not certify Pi callback timing.

## Mac / Pi listening checks

On Mac, reopen the rebuilt `build/seq1` when ready. Compare a sustained textured sample with DIR=FWD/DRIFT=0/SPRAY=0, then introduce scatter, drift, reverse and spray separately. Try both sparse and dense grains and listen to region transitions with SS/SE locks. Check a quiet sample and a hot sample in the full mix, adjusting volume for the new gain.

On Pi after a separately authorized transfer: verify encoder focus, holding a step while editing all three new controls, 1S/LP toggling on Sample, save/reload, and dense multi-track playback without callback dropouts. Do not overwrite the previous Pi build or source backup before those listening checks.

## Navigation correction — 26 October

The redundant Sample/Grain engine toggle has been removed from this screen;
choose those engines through the existing engine picker. Its lower-left
navigation position now edits Sample 1S/LP or Grain FWD/REV/RND, matching where
the control is drawn. The old hidden upper-row target is skipped. DRIFT and
SPRAY are spelled out beneath the grain graphic, following SS/SE in the upper
navigation sequence. The shared movement helper used by the real arrow-key
path is tested in both directions across every selectable engine control;
P-lock checks cover all 134 remaining bindings. Audio and save formats were
unchanged by this correction. Close/reopen the running app to load the rebuilt
executable; rebuilding does not replace code in an already running process.
