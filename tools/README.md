# Offline engine checks

`test_perc_dsp.cpp` renders the real `SynthVoice` code from `Audio_Engine.cpp` at 48 kHz without starting an audio device. Run it from the repository root:

```sh
python3 tools/run_perc_dsp_test.py
```

The runner builds the existing CMake target, compiles the test against its object files, checks each sample for finiteness, checks the Perc per-voice ceiling and one-second decay/release, and writes four 16-bit mono WAVs to `build/engine-previews/audio/`: `kick.wav`, `tom.wav`, `snare.wav`, and `metal.wav`. It also checks that MIX=0 isolates the body and MIX=99 makes strike controls audible. These WAVs are local preview artifacts under the ignored `build/` directory.

To compare protected FM and Dual audio exactly with the saved starting source:

```sh
python3 tools/run_perc_dsp_test.py --baseline /tmp/soundboy-start/Audio_Engine.cpp
```

The runner prints hashes of 48,000 floating-point samples and compares FM/Dual. String now intentionally has a +3 dB trim; the character test below checks that its waveform is otherwise preserved. The baseline option stages the saved source in a temporary directory and leaves it unchanged. Sampler and Grain run in `Sampler_Engine.cpp`; this voice-level test does not render them. This runner uses CMake's Unix Makefiles object and link files, so configure a Unix Makefiles build directory if needed and pass `--build-dir PATH`.

The extreme Perc fixture sets body, strike, feedback, noise, filter resonance and master volume to maximum at a high pitch. The ceiling is on each Perc voice after the filter and before master volume. Multiple voices can still sum above unity in the mixer; the test does not validate the final master bus or replace listening on the Pi.

## OLED and input checks on macOS

These checks require no audio device or visible window and do not load/save user projects. Build the app first, then compile against its objects (zsh):

```sh
cmake --build build --parallel 3
objs=()
for f in build/CMakeFiles/seq1.dir/src/*.o; do
  [[ "$f" == *main.cpp.o ]] || objs+=("$f")
done
c++ -std=c++17 -O2 -I. -Isrc -I/opt/homebrew/include tools/render_synth_previews.cpp "${objs[@]}" -o build/render-synth-previews -framework CoreMIDI -framework CoreAudio -framework CoreFoundation -L/opt/homebrew/lib -lraylib
./build/render-synth-previews build/engine-previews
c++ -std=c++17 -O2 -I. -Isrc -I/opt/homebrew/include tools/test_engine_navigation.cpp "${objs[@]}" -o build/test-engine-navigation -framework CoreMIDI -framework CoreAudio -framework CoreFoundation -L/opt/homebrew/lib -lraylib
./build/test-engine-navigation
```

The renderer exports real CPU-framebuffer pixels with a synthetic sample fixture. It checks that valid controls visibly select and produce an edit readout, and creates contact sheets for visual review. These pixel comparisons detect missing selection/readout rendering, not semantic correctness or every possible overlap. The navigation check calls the actual input handlers for Sample/Grain algorithm locks, focus clamping and FM ratio edits. The commands above use Apple Silicon Homebrew paths; adjust include/library paths for another installation.

## Selected engine UI / P-lock regression check

After building the app and setting `objs` as in the OLED commands above:

```sh
c++ -std=c++17 -O2 -I. -Isrc -I/opt/homebrew/include tools/test_engine_screen.cpp "${objs[@]}" -o build/test-engine-screen -framework CoreMIDI -framework CoreAudio -framework CoreFoundation -L/opt/homebrew/lib -lraylib
./build/test-engine-screen
```

This check exercises the real draw function and all engine bindings. It
checks signed overrides, focused and unfocused lock markers, removal of stale
markers, and Sample/Grain algorithm inspection. It uses in-memory fixtures and
never opens an audio device or a window.

## String/Perc audio character A/B

```sh
python3 tools/run_audio_character_test.py --baseline build/audio-character-start/Audio_Engine.cpp
```

This requires a saved source from before the audio-character pass. It renders
both sources, confirms identical FM/Dual and clean-Perc samples, checks the
String +3 dB trim sample-for-sample, and exercises release, velocity, zero
master, MIX isolation, FB step locks and extreme Perc settings at 44.1/48/96
kHz. Four high-feedback fixtures must change with increased normalized sample
derivative energy (a simple high-frequency-content proxy, not a listening
score). The sustained 32-voice timing is a relative Mac voice-DSP benchmark,
excluding effects and hardware I/O; it is not a Pi deadline certification.

A/B WAVs, raw String float samples and metrics are written under
`build/audio-character/`. No audio device or user project is opened.

## Granular and Sampler-loop regression checks

```sh
python3 tools/run_granular_test.py
```

Builds the Mac target, runs public-voice grain/boundary/lifetime/budget tests,
actual encoder handler and OLED lock checks, and isolated save compatibility
checks. The ordinary Sampler A/B comparison needs the pre-pass source at
`build/grain-start/src/Sampler_Engine.cpp`. That snapshot is a local ignored
artifact. Preview WAVs and logs go to `build/grain-check/`; no device or user
project is opened. See `docs/GRANULAR_REFINEMENT.md` for controls and play-tests.

## RUNG engine

```sh
python3 tools/run_rung_test.py
```

Builds the app, compares existing synth outputs to the pre-pass source at
`build/orbit-start/Audio_Engine.cpp`, exercises the new feedback-logic voice,
checks navigation/OLED/P-locks across seven engines and uses temporary save
slots for RUNG round trips. Writes demos, logs and real OLED previews under
`build/rung/`. No audio device or user project is opened. Control descriptions,
audition recipes and Pi play-tests are in `docs/RUNG_ENGINE.md`.

## PRISM and LATEX

```sh
python3 tools/run_prism_test.py
python3 tools/run_latex_test.py
```

The runners use `build/prism-start/` and `build/latex-start/` local snapshots
for existing-engine comparisons, and temporary slots for save checks. New
engine DSP, actual navigation and all OLED/P-lock bindings are exercised.
PRISM's runner also renders its fixed-pitch audition tour. No audio device or
user project is opened. See `docs/PRISM_ENGINE.md` and `docs/LATEX_ENGINE.md`.

## Track inserts and contextual LFOs

```sh
python3 tools/run_track_fx_test.py
```

Uses temporary slots and compares real audio callback output to the saved
pre-pass source in `build/track-fx-start/Audio_Engine.cpp`. It exercises Tape
compatibility, Comb DSP, insert switches, LFO routing, engine navigation and
OLED/P-lock previews. It also checks LFO timing for short and irregular
callback sizes. See `docs/TRACK_FX_AND_LFO.md`. No device is opened.

## Sample asset lifetime

```sh
python3 tools/run_sampler_lifetime_test.py
```

AddressSanitizer checks sample-buffer replacement while sampler and granular
voices are active, including pattern, project and sound-preset loads. Tests run
with temporary data and do not open an audio device or the user's slots.

## Sample-browser search

```sh
python3 tools/run_sample_browser_test.py
```

Tests filtering, hardware-style character editing, exact sample selection and
import in a temporary library, plus the real OLED framebuffer. No audio device
or user's sample library is opened.
