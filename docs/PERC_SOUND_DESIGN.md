# Perc sound design

Perc uses the existing synth controls and save fields. BODY is the pitched oscillator: its wave control moves sine → triangle → saw → square; CRS and FINE tune it, VOL sets the common body/strike level, and the top ADSR shapes its length. PD raises its pitch at the start of a hit (up to four octaves), and PT sets how quickly that pitch falls (about 3–300 ms). PD=0 disables the sweep. Fresh hits start at a repeatable phase so low kicks land consistently.

STRK is a separately enveloped partial. Its wave control chooses the transient shape, RAT sets a ratio to the body's settled pitch (0 means 0.5×; 1–16 are integer ratios), and FINE shifts that ratio by hundredths. The bottom ADSR shapes the strike independently. FB 0–45 retains the established self-feedback range. Above 45 it smoothly introduces stronger phase modulation, body-to-strike feedback, an independent √2-related partial and wavefolding. MIX=0 gives body alone; MIX=99 gives roughly 25% body and 75% strike, plus the modulation/folding selected by FB. Folding happens before the separate body/strike envelopes, so distortion follows their decay instead of amplifying their quiet tails. The body pitch drop does not drag the strike pitch. Noise has its own level and A/H/D controls and can add snare wire or hat texture. All three sources pass through the filter; an extreme resonant Perc voice is softened after the filter, then scaled by master volume.

For short hits, begin with top and bottom **S=0**, **A=0**, filter **CUT=99**, **RES=0**, and **DPT=0**. Perc decay/release controls reach roughly −60 dB in 3 ms at 20, 65 ms at 65, and 600 ms at 99. Raise sustain only when you want the sound to follow a held key or step gate.

| Sound | Note and body | PD / PT | Top D | Strike | MIX | Noise |
|---|---|---|---:|---|---:|---|
| Kick | A1 (55 Hz), sine | 53 / 30 | 65 | sine, RAT 1, bottom D 30 | 0 | 0 |
| Tom | A2 (110 Hz), sine | 29 / 45 | 75 | triangle, RAT 3, bottom D 30 | 25 | 0 |
| Snare | near F♯3 (180 Hz), sine | 12 / 20 | 65 | saw, RAT 4, FINE +27, bottom D 30 | 60 | level 45; tune A/H/D for snap or rattle |
| Metal | A3 (220 Hz), sine | 0 / 0 | 75 | near square, RAT 9, FINE +35, FB 70, bottom D 70 | 94 | 0 |

These are starting points mirrored in the offline WAV fixtures. For deeper kicks, lower the note and lengthen top D; for wood or tom sounds, lower MIX and RAT; for inharmonic clang, raise RAT, fractional FINE, FB and bottom D. On hardware, play repeated steps and live note-off, then sweep MIX, both decays, and filter resonance while listening for punch, tail and unwanted clicks.

## Experimental range — audio-character pass

Begin with FB around 75–99 and MIX around 60–99. FB sets how far the engine
moves from a drum into unstable metallic textures; MIX still decides how much
of that interaction is audible. The phase/fold addition is absent at FB 0–45,
and MIX=0 isolates the body even with FB at 99. A step-locked FB value can move
an individual hit into the experimental range. Existing wave, ratio, fine,
pitch-sweep, noise and envelope controls retain their roles.

Starting recipes (top and bottom A=0/S=0, master 99, filter open, RES=0):

- **Rust clang:** A3/220 Hz, body sine, STRK 90, RAT 9, FINE +35, MIX 94,
  FB 95, top D 75, bottom D 70, PD 0, noise 0.
- **Broken bell:** E4/330 Hz, both waves sine, RAT 3, FINE −37, MIX 75,
  FB 85, top/bottom D 90, PD 0, noise 0.
- **Wire snap:** near D3/150 Hz, body saw, STRK 80, RAT 16, FINE −29,
  MIX/FB 99, top D 65, bottom D 35, PD/PT 20/22, noise 25.
- **Bass fracture:** near C2/65 Hz, body sine, STRK 50, RAT 0 (0.5×),
  FINE +13, MIX 65, FB 94, top D 80, bottom D 65, PD/PT 65/60, noise 0.

The source-level A/B fixtures use VOL 85. The examples in
`build/audio-character/before` and `after` are rendered from the actual voice
code with a common 6 dB preview attenuation to preserve PCM headroom.
`perc-level-matched-ab.wav` compares the four textures at matched RMS per pair
(old then new). These are offline previews without tape or master effects.

String receives a fixed +3 dB output trim after its filter. The resonator,
exciter, filter, velocity response and envelope dynamics are unchanged; the
existing track summing/headroom and master limiter still apply.
