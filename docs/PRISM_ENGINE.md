# PRISM — spectral wavetable voice

27 October 2026. Select PRISM in Shift+E after restarting the rebuilt Mac application. The engine picker scrolls to show the eighth entry. No Pi deployment.

PRISM fills the wavetable/spectral gap: four original banks, eight frames each, continuous frame and bank interpolation, envelope travel, phase distortion/folding, digital quantization and an octave sub. The design reference is the two-axis wavetable model described in the [Mutable Instruments Plaits manual](https://pichenettes.github.io/mutable-instruments-documentation/modules/plaits/manual/). All table spectra and DSP here are original Soundboy code; this is not a port of Plaits or its factory waveform collection.

## Controls

The familiar 24-control, two-row layout remains, including all envelope, noise, pitch-sweep and master controls and P-lock highlighting.

- **SCAN**: position within eight wave frames.
- **BANK**: crossfade through GLASS, VOWEL, WIRE and ALIEN. The edit readout names the nearest bank. GLASS emphasizes shifting sparse harmonic clusters; VOWEL moves formant peaks; WIRE supplies cutting odd/pulse spectra; ALIEN uses digital comb structures.
- **TRV**: signed scan travel driven by the lower envelope. Positive moves forward, negative backward; zero leaves scanning static. Maximum excursion is 70% of the full scan range, clipped at the ends. Choose a suitable starting SCAN to leave room for motion.
- **GRT**: digital grit; 0 bypasses quantization and 99 produces coarse amplitude steps.
- **SUB**: octave-below sine level, shaped by the lower envelope.
- **WP**: phase warp/folding. Period remains tied to the played note, while the cycle shape changes.
- Upper ADSR shapes the main wavetable voice. Lower ADSR shapes scan travel and sub. CRS/FIN tune the main voice; the lower TRV/GRT controls shape timbre rather than tuning a second wave.

Morph 1 LFO modulation scans frames, morph 2 traverses banks, and fine 2 modulation moves grit. Volume 2 controls sub; normal pitch/filter/decay modulation remains. The fixed track identity ignores leftover Dual/FM algorithm locks while retaining individual parameter locks.

The starting patch uses VOWEL, SCAN 25, TRV 55, GRT 0, SUB 25 and WP 20. Reselecting PRISM preserves the current patch. Entering it from another engine installs this starting point without writing a file.

## Display and implementation

The left side shows stacked wave slices drawn from the actual table reader and a frame/bank map with a base-position marker and travel-direction arrow. It shows parameter positions, not live envelope telemetry. The established envelopes, focus, lock markers and navigation stay in place.

Tables are generated deterministically by `tools/generate_prism_tables.py` from analytic harmonic coefficients. They occupy about 115 KB as shared read-only int16 data. Seven harmonic ceilings and continuous mip fades reduce high-note aliasing; nonlinear warp and intentional grit can still introduce additional high-frequency content. Warp/travel/grit are smoothed, and DC rejection follows nonlinear shaping. No allocation, table generation, locks or I/O occurs in per-sample processing.

No save layout changed: PRISM appends algorithm 5 / logical engine 7 and reuses existing fields. Older saves retain their engine IDs. PRISM saves require a build that supports PRISM. Existing reserved -1 step-lock sentinel semantics also apply to the reused signed travel field.

## Checks and audition

`python3 tools/run_prism_test.py` builds the Mac target, runs the new DSP fixtures, compares existing FM/Dual/Perc/String/RUNG renders with the saved starting source, exercises actual navigation and all engine controls/P-lock markers, and checks preset/pattern/project round trips in temporary slots. The local source baseline is `build/prism-start/Audio_Engine.cpp`.

Tests include fixed-pitch shape comparisons for SCAN/BANK/WARP/GRIT, travel/sub isolation, DC rejection, mip continuity, mute/velocity/release/choke/retrigger, step-lock equivalence, high/low-note extremes at 44.1/48/96 kHz and all filter types, and a 32-voice Mac benchmark. Mac voice-only performance excludes device I/O and effects and does not certify Pi callback deadlines. Outputs are under `build/prism/`.

Pi play-test after a separately authorized transfer: retain the old build; walk both rows and hold steps to edit; sweep SCAN/BANK/WP at low and high notes; compare positive/negative TRV and GRT extremes; test chords, long release, dense patterns, save/reload and effects while watching callback diagnostics. Existing device startup, transport timing and effect routing were not changed.

The final starting patch uses master level 99 to avoid an unnecessary second
attenuation after the oscillator fader. The fixed-pitch audition
`build/prism/audio/PRISM_fixed_pitch_tour.wav` scans each bank at 220 Hz, then
sweeps warp/grit. A shared +6 dB preview gain preserves the relative bank
levels; it does not change the engine. Wave generation reproduces the baked
header byte for byte. Device startup/polling and sampler/granular source were
also checked unchanged during this pass.
