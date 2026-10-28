# Reliability pass

## Changes

- Shift+Backspace clears only the visible 16-step page: trigs and locks on a sequencer screen, or locks on a parameter screen. Shift+X+Backspace clears only the selected step's locks. X+Left/Right follows all 32 steps and updates the page. Track 8 USB no longer moves focus on other screens when Shift is held.
- Replacing or clearing a sample buffer while audio is paused first retires sampler/granular voices using it and accounts for their active grains. Voices using other buffers continue. Loading a pattern, project or sound preset follows the same rule.
- Pattern/project version 9 and new sound presets store track-level pitch sweep depth/time, bit reduction and glide. Older pattern/project saves cannot restore those values because they were not written; old sound presets keep the destination track's previous values for them. Versions 2–8 remain readable. Older builds cannot read newly saved version 9 patterns/projects.
- Presets read full sample names, validate slots, and reject missing samples or incomplete required fields without changing the live track. Old unversioned presets can legitimately end at historical optional-field boundaries, so truncation exactly at one of those boundaries cannot be distinguished from an old file.
- On Mac and Linux, replacing the same save file uses an atomic rename without first deleting the existing file. This does not fsync the file or directory, so it is not a guarantee against sudden power loss. Keep independent backups.
- LFO phase advances by the actual callback chunk size, including short final chunks. The CPU breakdown samples one rotating frame per chunk; overall callback CPU and deadline counts remain full-callback measurements.
- Voices whose String/LATEX buffer was never written no longer clear its 256 KiB at each new note. Dirty String/LATEX buffers are still cleared in full when required to preserve their shared-buffer behaviour.

## Validation

`python3 tools/run_track_fx_test.py` checks the real callback, previous audio hashes, engine buffer reuse, unusual callback sizes, save compatibility, UI navigation and FX. It uses ignored local source snapshots under `build/` and temporary save slots. `python3 tools/run_sampler_lifetime_test.py` uses AddressSanitizer on sampler DSP and exercises real replacement/load paths in temporary directories. Granular, RUNG, PRISM and LATEX offline regression suites also run without opening an audio device.

## Pi play-test before deployment

No Pi deployment or audio-device test was performed in this pass. Preserve an independent backup and previous build. Once separately deployed, try a disposable two-page pattern and verify both clear gestures and P-lock targeting; save/reload a patch using sweep, bit reduction and glide; replace a sustained sampler/granular sample and load a project; then play dense chords and retriggers across String/LATEX and other engines with inserts and shared sends. Watch total CPU peak and `XR` and listen for clicks or dropouts over several minutes. Do not use the section breakdown as a worst-case peak meter.

Remaining architecture work includes measuring and possibly replacing the large String/LATEX clear, and removing unsynchronised UI/audio access through a real-time-safe handoff. These need focused design and hardware testing; this pass does not claim Pi timing certification.
