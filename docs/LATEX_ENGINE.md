# LATEX — friction / material voice

27 October 2026. A first Soundboy friction instrument, authorized after PRISM passed its checks. Select LATEX in Shift+E after restarting the rebuilt Mac application. The existing picker scrolls to the ninth entry. No Pi deployment.

The physical idea is a moving contact driving a resonant surface through a nonlinear friction law: at low relative speed the contact grips; as it slips, friction falls. Reflected waves return to that contact and affect the next cycle. This is a digital waveguide interpretation of stick-slip/bowed excitation, rather than an emulation of a particular artist or module. The [Stanford STK bowed-model documentation](https://chuck.stanford.edu/doc/reference/ugens-stk.html) describes the broader synthesis family. Soundboy's implementation is original code; no third-party DSP dependency was imported.

## Controls

All 24 controls fit the existing two-row engine backbone and support normal edits and step locks.

- **GRIP**: contact pressure/friction. Zero injects no friction energy into a fresh, silent model.
- **CRS / FIN / LV**: nominal resonator pitch and output level. Like other physical models, losses and nonlinear motion can affect the perceived pitch.
- Upper **A / D / S / R**: output envelope.
- **D / T**: the shared pitch-sweep controls.
- **TS**: material tension / reflection loss.
- **MV**: master voice level.
- **SURF**: material reflection bandwidth, from damped to bright.
- **SPD**: rubbing speed, not a second oscillator's tuning.
- **POS**: contact point along the resonant structure.
- **PSH**: how strongly the lower envelope drives the contact.
- Lower **A / D / S / R**: contact motion envelope. Slow attacks and changing sustain reveal different contact behaviours; short decays make friction hits.
- **A / H / D / NV**: the existing optional independent noise transient.

Try a sustained note first. Compare GRIP, SPD and SURF separately. Then try a short lower decay and pitch sweep for elastic percussion, or a slow lower attack for a surface that starts to sing. This is a nonlinear system: pressure/speed combinations may settle, chatter or go quiet rather than behaving as a conventional oscillator morph.

Morph 1 modulation changes GRIP; morph 2 changes SURF; volume 2 changes PSH; fine 2 changes contact position. Pitch, decay and filter modulation remain. LATEX keeps a track-level identity and ignores leftover Dual/FM algorithm locks.

The display depicts a rubbing shoe on a stretched band and a material-response sketch. It is a parameter schematic, not live waveform telemetry. Existing envelope rendering, selection and lock markers remain.

## Integration

LATEX appends synth algorithm 6 and logical engine 8; earlier engine IDs and save field order remain unchanged. It reuses existing parameter fields. Preset, pattern and project tests use isolated temporary slots. LATEX sounds need a build that includes LATEX.

The model reuses the voice's preallocated comb memory while LATEX is selected, with separate state and indices. Existing Comb/String processing is preserved. Its processing path adds no allocation, locks, I/O or logging. Shared audio startup, device polling, sequencer timing and effects routing remain unchanged.

## Checks and Pi play-test

Run `python3 tools/run_latex_test.py`; its pre-pass baseline is `build/latex-start/Audio_Engine.cpp`. Outputs and logs are under `build/latex/`. This checks LATEX voice behaviour, compares existing synth renders, tests actual navigation and P-lock drawing for all engines, and round-trips LATEX sounds/patterns/projects in temporary slots. The Mac voice benchmark excludes master effects and device I/O.

Before any separately authorized Pi rollout, retain the previous build. Listen at low, middle and high notes; sweep pressure/speed/contact and sustain; exercise note release, retriggers, chords and P-locks; save/reload; run dense tracks with effects while watching callback diagnostics. Mac offline checks do not certify Pi callback timing or replace listening on the hardware.

## Audition and measured limits

`build/latex/audio/LATEX_material_tour.wav` plays the default, damped rubber,
bright glass and hard scrape fixtures, all at 220 Hz. It has a shared -6 dB
preview trim and short boundary fades, not per-patch normalization. The raw
fixtures are beside it. The default sustains around 0.236 RMS with a 0.504
sample peak at full test velocity; hard scrape is deliberately hotter. These
are voice outputs including the track filter, without tape/master effects.

At the default contact position and 48 kHz, the delay geometry permits about
0.86 Hz to 19.8 kHz before segment clamping; the practical tuned region is
narrower due to reflection-filter phase and nonlinear motion. Moving contact
toward either end lowers the highest unclamped note. Bounds, not exact tuning,
were checked at MIDI 0 through 127 and 32/44.1/48/96 kHz. The resonator's
perceived pitch and decay can change with pressure and material.

Final Mac checks pass: six existing synth guard hashes match the LATEX-start
snapshot; the default sustains with noise disabled; GRIP/PUSH zero inject no
friction; all main material controls have track/step-lock equivalence; output
and master mute, velocity, PD/PT, independent noise, release/choke/retrigger,
all five filter types and extreme settings remain finite and bounded. All 206
controls across nine engines pass selection/edit and lock-marker checks, and
real navigation walks their valid targets in both directions. Preset/pattern/
project round trips pass in isolated slots. The 32-voice-only Mac benchmark
is logged in `build/latex/after.log`; verify loaded Pi timing separately.
