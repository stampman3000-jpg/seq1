# Selected engine UI — drawing-only implementation

Implemented from Johnny's approved pixel studies:

- Dual Osc: Signal — waveform rotors and mixer.
- FM: Signal — carrier/modulator housings and phase coupling.
- String: Tension — pinned string, pluck and excitation pulse.
- Perc: Assembly — striker, membrane and separate transient.
- Sampler and Granular: approved refined-original composition.

All graphics resolve live track parameters. Step inspection resolves the matching
step overrides, including signed negative tuning. Sample waveform data comes
from the existing sample cache; illustrations of the synth sources are parameter
schematics, not measured audio scopes.

## Scope

Production changes are confined to `src/UI_Screens.cpp` and its new private
helper `src/UI_EngineScreen.hpp`. The implementation replaces the engine draw
function and removes the unused banked prototype. The existing USB screen is
retained. No audio, navigation, timing, parameter definitions, persistence,
filter/LFO pages or other source files were changed during this implementation.
Earlier uncommitted work remains intact.

Each engine keeps its existing control grid and one screen: 24 controls for each
synth engine, 19 for Sample, 21 for Grain. Sample excludes the grain controls;
Grain excludes the inert slice-divisions cell. The existing Sample/Grain selector
is visible as SAM/GRN beside the 1S/LP control. SS, SE, LS and LE retain distinct
selection targets; SE edits the existing sample-length parameter and the edit
readout names it LENGTH.

## Selection and P-locks

- The focused label is inverted; source controls use side brackets.
- Hold X or the encoder button using the existing gesture to inspect a step.
- Every overridden control has a bright 2×2 marker, including when focus moves
  to another parameter. An override equal to the track value is still marked.
- The header shows the inspected step and its count of engine-page locks.
- The existing transient full-name/value readout is retained while editing;
  it explicitly says LOCK when editing an override.
- Releasing inspection returns to track values; clearing a lock removes its marker.
- Sample/Grain and Dual/FM algorithm locks show the effective engine identity.

## Verification

- macOS CMake build passes.
- Real CPU-framebuffer previews cover all 136 selected controls and edit readouts.
- `tools/test_engine_screen.cpp` checks all 136 bindings for effective locked
  values, signed tuning, focused and unfocused lock markers, clearing locks,
  and opposite Sample/Grain algorithm inspection.
- Existing navigation checks pass.
- Source hashes captured before implementation confirm that every pre-existing
  source file except `UI_Screens.cpp` is byte-for-byte unchanged. This includes
  Audio_Engine.cpp, Sampler_Engine.cpp, Common.hpp, Globals.cpp and main.cpp.
- Live Mac startup reports Core Audio 44100 Hz / 512 frames and reaches the UI loop.

Previews: `build/selected-engine-ui/`. These use an in-memory sample fixture and
never alter sample files or projects. Starting source/hash snapshot:
`build/selected-ui-start/`. The physical OLED still needs normal on-device visual
review; no Pi deployment was performed.

Build/run from the repository root:

```sh
cmake --build build --parallel 3
./build/seq1
```

The offline screen test links against the same objects as the preview harness;
see `tools/README.md` for the compile pattern.
