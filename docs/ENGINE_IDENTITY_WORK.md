# Soundboy engine identity pass — 25 October 2026

## Scope

Johnny authorized a local implementation with supervised Luna/Sol agents while resting. This pass builds on his existing uncommitted engine work. It changes `src/UI_Screens.cpp`, `src/main.cpp` and `src/Audio_Engine.cpp`, with supporting tools and notes. Other dirty files were already modified at the start.

FM, Dual Osc, Sample, Grain and String synthesis is preserved. Percussion receives the audio changes. The Pi has not been modified. No new engine was added: a metallic/ring-mod candidate overlapped the new percussion range without earning a separate identity.

## What changed

- Dual Osc: larger paired waveform lanes, with tuning and levels beside each source.
- FM: carrier/modulator waveform cells and an explicit modulation route.
- Sample: waveform/slice view, stable numeric start/end/loop markers, and a slice overview. SIZE/DENS/SCAT are removed from this page and its navigation.
- Grain: a grain field driven by position, size, density and scatter. Granular controls remain available, including on granular algorithm locks.
- String: a resonator view and a separate excitation spectrum. Its audio is unchanged.
- Perc: separate body and strike graphics. Its independently enveloped strike now sounds directly at the settled pitch while the body can pitch-drop. MIX balances them and adds phase-modulation bite; FB enriches the strike. The envelope time curve suits drum lengths; a per-voice soft ceiling tames extreme resonance.
- Engine controls provide explicit names and exact values while editing. Step inspection works with Shift+X as well as the encoder button. Loop markers remain selectable when looping is off.

Existing engine control coordinates are retained. Sample row two ends at POS; Grain skips the unused slice-divisions cell. Algorithm switching remains available for compatibility with existing per-step Sample/Grain locks. Fine tuning, envelopes, noise, feedback, pitch sweep, levels and the separate filter/LFO page remain available. FM ratio editing now follows the inspected step's effective algorithm.

## Review on the Mac

Build with `cmake --build build --parallel 3`, then run `./build/seq1` from the repository root. The app keeps using the existing project/sample folders.

True 256×64 CPU framebuffer previews are in `build/engine-previews/`. Start with `defaults-contact.png`; per-engine focus sheets show each selectable control. Graphics illustrate parameter structure, not measured audio scopes.

The four percussion examples are in `build/engine-previews/audio/`. `percussion-demo.wav` plays kick, tom, snare and metal individually, followed by a short combined pattern. These are offline voice renders, not recordings from the Pi or through the master effects.

See `PERC_SOUND_DESIGN.md` for knob recipes, and `../tools/README.md` for reproducible checks.

## Verification

- macOS CMake build succeeds.
- Offline Perc checks pass finite-output, per-voice bounds, decay, note-off release, noise-only output, master-zero silence and MIX isolation.
- Representative FM, Dual and String renders match the starting source exactly across 48,000 samples each. Sampler_Engine.cpp was not changed by this pass; its previous local changes remain intact.
- Actual input-handler tests pass Sample/Grain focus limits, algorithm-lock navigation, grain editing and FM ratio editing.
- UI raster review covers all valid focus states, edit readouts and Sample/Grain algorithm locks. Final QA details are recorded below.
- `git diff --check` passes.

These tests do not establish Pi CPU headroom or perceptual sound quality. The percussion ceiling is per voice, not a replacement for the existing master bus limiter.

## Five-minute Pi play-test before adopting

1. Select each engine and navigate both rows; turn and press the encoder. Confirm focus, labels and edit values read cleanly on the OLED.
2. On Sample, check SS/SE/LS/LE, slicing, tuning and POS. Switch to Grain and verify SIZE/DENS/SCAT. Inspect an opposite-algorithm step lock and release it; focus should remain visible.
3. Audition the four Perc recipes. Sweep MIX, RAT, FB, pitch depth/time and both decays. Check repeat hits and live note-off for unwanted clicks.
4. Play a busy pattern while watching diagnostics; listen for dropouts and check that XR does not climb.
5. Save/reload a disposable pattern containing locks. The serialization format was not changed.

## Recovery and continuation

The starting uncommitted patch and source copies are preserved in `build/engine-identity-baseline/` (also `/tmp/soundboy-start/`). `build/engine-identity-changes.patch` contains only this pass's production-source changes. These build-directory artifacts are local and ignored by Git; Johnny's separate backup remains the durable fallback. Do not reset the working tree: that would discard earlier work too.

A one-time continuation is scheduled in this chat for 13:34 Europe/London on 25 October 2026 (`resume-soundboy-engine-work`). It should do nothing if this pass is complete, and respect any newer user instructions. Physical play-testing remains Johnny's next step; it does not authorize an unattended Pi deployment.

## Final QA — completed after the 13:34 continuation

The final framebuffer harness runs without a graphics window, so it also works when the Mac display sleeps. All 136 valid engine focus positions have visible selections and numeric/named edit overlays. Default, signed-value, maximum-value and opposite Sample/Grain lock screenshots were generated from the final build; the default, Sample focus and lock contact sheets were visually inspected. Final navigation and audio tests pass, with logs in `build/engine-previews/`. The one-time continuation has completed and its automation was removed. All requested implementation work is ready for local audition; the documented physical Pi play-test remains pending.

## Mac startup freeze follow-up

A live launch reproduced a freeze after audio startup failed on the default Komplete Audio 6. A process sample located the main thread in `PollUsbAudioDevice` → `ma_device_start` → CoreAudio's `AudioOutputUnitStart`. The poll's request guard previously required a successfully initialized device, so failures were retried on the UI thread despite unchanged settings.

The request is now recorded even on failure, including the initial startup attempt. An unchanged failed request no longer reopens the device every frame; changing USB mode/capture still requests a new attempt. Device init/start failures now log their stage and error. A trial disabling hardware sample-rate changes did not fix the device error and was reverted.

Validation: final Mac launch advances through the normal drawing loop instead of blocking in audio; 10,000 simulated failed-start polls return without retry; percussion tests and protected-engine baseline hashes still pass. The current CoreAudio output still rejects both 44.1 and 48 kHz startup, so this launch is silent. Interface recovery/reconnection remains to be checked; no system audio settings or drivers were changed. This live startup problem was not covered by the original offline tests.

## Latest binding UI correction from Johnny

The banked/paged UI is rejected. All essential engine controls must be visible together on one 256×64 screen, using the established navigation. Basic parameter areas should be roughly 1/16 of the display, with waveform/envelope/ADSR areas roughly 1/8. Preserve the stronger distinctive graphics selectively, while giving each engine class and identity through composition and hierarchy, not extra pages. Sampler should retain its original layout and lose only the granular options. Do not add the slice-map graphic or redesign Sampler.

Immediate correction: the banked screen dispatch is disabled; its source is archived in build/rejected-ui-pass/. The original sampler branch is restored, with granular SIZE/DENS/SCAT drawn only for Grain. Existing single-screen controls and edit feedback are active again. This cleanup is not a claim that the requested visual redesign is finished.

Audio update: after Johnny reconnected the Komplete Audio 6, both the minimal device probe and the full app started successfully. Full app log: Core Audio 44100 Hz, 512 frames. No OS audio selection/settings changes were made. Saved starting-source A/B and raw device-error findings are in build/startup-investigation/.
