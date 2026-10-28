# String level and experimental Perc pass

## Changes

String has a fixed **+3 dB post-filter output trim**. Its resonator, excitation,
filter state and envelope shapes are unchanged. Velocity scaling is preserved.
The existing track summing and master limiter remain in place.

Perc keeps the established **FB 0–45** range. Above 45, FB smoothly adds an
independent sqrt(2)-related partial, stronger phase modulation, body-to-strike
feedback and wavefolding. The two sources are folded before their respective
envelopes. MIX still controls strike balance and how much PM/folding is audible;
MIX=0 isolates the body even at maximum FB. The new feedback amount is smoothed,
and the fold DC tracker stays warm during bypass to support live knob sweeps.
There are no new controls or serialized fields. Existing FB/MIX P-locks work.

Starting textures and knob recipes are in `PERC_SOUND_DESIGN.md`. The approved
engine UI is unchanged. FM, Dual Osc, Sampler and Granular are outside this pass.

## Validation

`python3 tools/run_audio_character_test.py` compares the current source with the
starting copy at `build/audio-character-start/Audio_Engine.cpp`:

- FM, Dual, a clean kick and a FB=45 Perc fixture match the starting samples exactly.
- Three String patches measure +3.000 dB, with sample-for-sample gain scaling.
- String velocity response and zero master volume pass.
- Four high-FB Perc examples have increased normalized derivative energy, showing
  a spectral change beyond level. This metric does not substitute for listening.
- Release, MIX=0 isolation and equivalence of FB track values and P-locks pass.
- Extreme high-feedback/noise/resonance cases stay finite and within the existing
  per-Perc-voice ceiling at 44.1, 48 and 96 kHz.
- The existing Perc regression suite passes.

The 32-sustained-voice benchmark costs roughly 13 ms for 171 ms of audio on this
Mac, versus roughly 7 ms before, for voice DSP only. It deliberately stresses the
new high-FB range; it excludes effects and is not a Pi deadline test. Check XR
and peak CPU with a busy pattern on the Pi before adopting the build there.

Source hashes confirm that only `src/Audio_Engine.cpp` changed in production.
Within that file the callback/sequencer/device/effects suffix is unchanged.
UI, input, save/load types, tape and master FX sources are byte-identical to the
start of the pass. New Perc state is fixed-size voice-local storage. No callback
allocation, logging, locking or I/O was added.

## Audition

Reopen Soundboy to load the rebuilt audio. Try FB around 75–99 and MIX around
60–99, then explore RAT/FINE, the two waves and their independent decays.
Lower FB back below 45 for the cleaner range.

Offline previews under `build/audio-character/`:

- `perc-level-matched-ab.wav`: rust clang, broken bell, wire snap, bass fracture;
  each pair is old then new, matched in full-render RMS with unclipped peaks.
- `perc-new-textures.wav`: just the four new textures.
- `string-gain-ab.wav`: three patches, each old then new, with common preview
  attenuation preserving the +3 dB change.

These are voice renders without tape/master FX. `before/` and `after/` contain
individual WAVs; the String float files preserve the exact gain comparison.
Regenerate the audition files using `python3 tools/make_audio_character_demo.py`.

The initial audio source and a patch for this pass are in
`build/audio-character-start/`. No running session was interrupted to reload it.

## Later

Optional tape and a more modular selection of effects are recorded in
`FEATURE_IDEAS.md` for a separate future pass.
