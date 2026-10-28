# RUNG — feedback logic voice

Implemented 26 October 2026. Select **RUNG** with the existing **Shift+E engine picker**. Restart the Mac application to load the rebuilt executable. No Pi deployment was performed.

## The missing flavour

RUNG is a pitched, clocked feedback instrument: an oscillator feeds binary decisions into an eight-cell shift register, a second oscillator clocks those decisions, and three register taps feed a stepped voltage back into their pitch. It moves between a playable oscillator, crooked bass, burbling circuits and bright digital chatter. Memory lets you keep a repeating bit pattern instead of continually writing new decisions.

The conceptual reference is Rob Hordijk's Rungler topology, described in the [HetrickCV module documentation](https://github.com/mhetrick/hetrickcv/blob/master/docs/Modules/Rungler.md). Soundboy's implementation is original C++ using its existing oscillator/filter/envelope primitives; no third-party DSP source, sample content or new dependency was imported. It is an interpretation for a note-sequenced instrument, not an emulation of a particular analog module.

## Playing it

Start with the default patch and play a low note. Increase **RUNG** to make the register bend both oscillators. Lower **CLK** for audible stepping, or raise it for faster, glassier textures. Raise **MEM** toward 99 to recirculate the register; turn it down to invite new patterns. **LOG** controls how much of the register/clock layer is audible. With LOG=0 and RUNG=0, the main oscillator stays clean and tuned.

The default is installed only when entering RUNG from another engine. Selecting RUNG again preserves its current patch. Selecting it does not write any preset or project file.

## The 24 controls

The existing two-row backbone, envelopes, noise transient and filter/FX page are retained. There are no extra engine pages.

Upper navigation row, left to right:

- **EDGE**: main oscillator morph, from sine through triangle/saw to square.
- **CRS / FIN / LV**: main pitch offset, cents and oscillator level.
- **A / D / S / R**: main oscillator envelope.
- **D / T**: existing pitch-sweep depth and time.
- **RG** (edit readout: RUNG FEEDBACK): register feedback depth. Squared response makes the lower half easier to tune.
- **MV**: master voice level, including the noise layer.

Lower navigation row, left to right:

- **MEM**: amount of register recirculation. 0 continually accepts comparator/XOR data; intermediate values increasingly preserve the existing pattern; 99 rotates the same eight bits without new data.
- **CLK**: clock oscillator offset in semitones, -96 to +24 relative to the played note. -12 is half-speed; -48 is one sixteenth; -96 is one two-hundred-and-fifty-sixth. Feedback also bends the clock, so the resulting steps are deliberately free-running, not tempo divisions.
- **FIN**: clock fine tuning in cents.
- **LOG**: audible logic-layer level, a blend of the smoothed register DAC and clock pulse.
- **A / D / S / R**: logic-layer envelope.
- **A / H / D / NV**: the existing independent noise transient.

All controls support the existing step-lock gestures and highlighting. Existing LFO destinations for morph 1, morph 2, volume 1/2, pitch/fine, decay and filter remain useful: morph 2 now animates MEM. RUNG is a track-level identity, like Perc/String; leftover Dual/FM algorithm locks cannot switch it away. Individual parameter locks continue to work normally.

## OLED identity

The left schematic shows a curved oscillator, clock input, eight memory cells and stepped feedback ladder. EDGE and MEM are the selectable source controls. The right feedback symbol uses the same stepped ladder language. The schematic reflects parameters; its cells do not pretend to display live DSP register bits. Envelopes, values and lock markers retain the established engine layout and semantic palette.

Real 256×64 renders: `build/rung/ui/default-7.png`, `build/rung/ui/engine-7-focus-contact.png`, and `build/rung/ui/rung-engine-picker.png`.

## Audition recipes

The reel `build/rung/audio/RUNG_audition.wav` plays four four-second phrases, with a short tail/gap between them. Shared preview trim is -3 dB, not per-patch loudness normalization. These are real voice renders including the track filter; tape/master effects are omitted so the engine itself is audible.

1. **Wire bass**: EDGE 50, RUNG 18, MEM 50, CLK -12, LOG 35, cutoff 75. A mostly tuned foundation with gentle movement.
2. **Clockwork**: EDGE 30, RUNG 78, MEM 30, CLK -48, LOG 75, cutoff 90. Slow binary movement above a bass line.
3. **Glass bugs**: EDGE 80, RUNG 95, MEM 10, CLK +12, LOG 75, cutoff 80. Faster digital chatter, with occasional lower RUNG step locks.
4. **Locked register**: EDGE 55, RUNG 68, MEM 99, CLK -24, LOG 75, cutoff 85. Repeating register structure while pitches change. The bit pattern repeats every eight clock edges; the full oscillator waveform need not have an eight-step period.

## Validation and limits

Run `python3 tools/run_rung_test.py`. The comparison needs the local pre-pass source snapshot in `build/orbit-start/Audio_Engine.cpp`. The runner stages sources in temporary directories, opens no audio device and uses isolated temporary save slots.

Checked on Mac:

- App builds; all 158 controls across seven engines have visible selection/edit readouts and focused/unfocused P-lock markers.
- Actual navigation helper walks every control in both directions. RUNG clock edits reach -96; clock/memory step edits leave track values unchanged.
- Routing, stable previous enum IDs, reselection, RUNG preset/pattern/project round trips and algorithm-lock isolation.
- Existing FM/Dual/Perc/String float-render comparison hashes match the pre-pass source exactly. Sampler/Granular DSP source files were untouched during this pass.
- RUNG finite output at extreme settings, multiple filter types and 44.1/48/96 kHz; layer/master muting, velocity, release, choke, active retriggers, feedback/memory/clock locks, slow clocks and exact eight-clock register recurrence at MEM=99.
- A 32-voice RUNG-only benchmark, excluding tape, master effects and device I/O. Its timing is logged in `build/rung/after.log`; it is not a Pi callback deadline certification.

RUNG adds only fixed-size voice state. No heap allocation, logging, locks or I/O were added to per-sample processing. Slews follow sample rate. The existing per-voice peak protection also applies to RUNG; this does not prevent multiple tracks or effects from overloading the master mix.

No save layout/version change was needed: RUNG reuses existing parameter fields and appends algorithm 4 / logical engine 6 without renumbering old engines. Old projects continue to load. A build from before RUNG cannot reproduce RUNG sounds; use the updated build for those saves.

Pi play-test when a transfer is separately authorized: retain the prior build; select RUNG, walk both rows and hold steps while editing; check MEM=99 and slow clocks; save/reload; play chords, retriggers and multiple dense tracks with effects while watching callback diagnostics. Audio initialization, device selection, sequencer clock and effect routing were not changed by this pass.
