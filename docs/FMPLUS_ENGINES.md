# FM+ and SuperWave SAW on Soundboy

Four synth choices are appended to Shift+E: FM+ STATIC, FM+ PARALLEL,
FM+ DYNAMIC and SUPERWAVE SAW. Each has eight 0–127 machine controls plus
Soundboy's amplitude ADSR. Hold a step while editing to create a parameter
lock; each of the eight machine controls is also an engine-specific LFO
destination. SAW's `DRIV` occupies the original unused slot. Zero is neutral;
raising it adds a smoothed Soundboy saturation after the reference machine.

The FM frequency readouts show the nominal operator/carrier ratios. Static and
Parallel use the reference's 24 exact ratio steps; their underlying controls
still retain the full 0–127 range. Dynamic's ratios are continuous and shown
approximately: operator 1 is linear, operator 2 follows a squared curve. The
Static 1FIN control and Dynamic 1FEN envelope can shift operator 1 away from
the nominal ratio shown; LFO modulation can also move the sounding frequency.

## Private tables

The machine code does not contain the extracted lookup tables. They are
packaged separately in `private/fmplus/tables.bin`, which is Git-ignored and
must stay private. From the Soundboy repository on the Mac, create the bundle
from the separately supplied local research directory with:

```sh
python3 tools/prepare_fmplus_tables.py
git check-ignore private/fmplus/tables.bin
```

The packager creates a new file exclusively: it will not overwrite an existing
bundle. The loader verifies each table's length and checksum before enabling
the new machines. If the bundle is absent or damaged, Soundboy keeps the other
engines available, says `FM+ TABLES MISSING` when selection is attempted, and
shows `PRIVATE TABLES MISSING` on a loaded FM+/SAW page.

Normal Git pushes and pulls do not transfer the bundle. After updating Soundboy
on the Pi, copy the bundle **separately** over your local network. First, on the
Pi, change into its actual Soundboy checkout, run `pwd` to note that absolute
path, then run `mkdir -p private/fmplus`. On the Mac, in this checkout, use that
path in the destination below:

```sh
scp private/fmplus/tables.bin soundboy1@192.168.2.3:/ABSOLUTE/PATH/TO/seq1/private/fmplus/tables.bin
```

For a transfer check, `shasum -a 256 private/fmplus/tables.bin` on the Mac and
`sha256sum private/fmplus/tables.bin` from the Pi checkout should agree. This
file is not needed to play the other engines. By default Soundboy looks for it
relative to the checkout or its `build` directory; `SOUNDBOY_FMPLUS_TABLES`
can explicitly name the file for a different launch directory.

## Accuracy and sample rates

The four C++ machine cores use the fixed-point operations and private tables
of the supplied reference models. The independent local comparison checks
1,164,800 pre-amplifier samples, the machine state and the 44.1 kHz playback
wrapper over held notes, parameter changes, note-off and retriggers. The
reference reports describe a particular Monomachine 1.32B **emulator and
modelled host**, not proof of physical-hardware identity. Other note/parameter
combinations, Soundboy voice stealing, event timing between 16-sample blocks,
and live LFO use are not exhaustively compared.

The native machine runs at 44.1 kHz. At that output rate it bypasses sample
rate conversion. At other device rates a fixed, precomputed 16-tap resampler
preserves pitch and time; its filtered output is not bit-identical to a 44.1 kHz
sample stream. Soundboy's requested amp envelope, filter, mixer, sends and
effects are downstream of the machine and also change the audible result.

## Saving and compatibility

Pattern and project files written by this version use format 10 and retain all
four machines' controls and per-step locks. This build still reads the older
formats; older Soundboy builds cannot read new format-10 patterns or projects.
Sound presets have an optional appended controls tail. Keep a backup before
opening a new preset on an older build. Private tables are never embedded in
patterns, projects, presets or the executable.

## Checks and Pi play-test

After building the app on the Mac, run:

```sh
python3 tools/check_fmplus_reference.py --blocks 2800
python3 tools/run_fmplus_tests.py
python3 tools/run_sample_browser_test.py
```

The reference check needs the local research workspace and its private source
tables. The integration checks use temporary save slots and do not open an
audio device. A separate short Mac startup probe opened Core Audio at 44.1 kHz
and 512 frames with the private tables loaded; it did not trigger a note.
An isolated native Pi build also matched 212,992 pre-amplifier samples and
machine state against the independent models using optimized Pi CPU flags, and
passed undefined-behaviour and bounds checks across four sample rates. Mac
stress measurements are not a Pi CPU measurement.

On the Pi, first keep a backup of projects and the previous working build.
After a separate Git update and private bundle transfer, start with one voice
and no insert effects; try all controls, envelopes, P-locks and LFOs. Check
save/reload and missing-table behaviour, then increase polyphony and effects
while watching Soundboy's CPU peak and deadline-miss diagnostics. Verify the
usual USB output and listen for clicks, pitch and timbre before using these in
a performance. A listening test on the Pi is still needed.
