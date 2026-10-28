// Offline synth voice fixture. AUDIO_ENGINE_SOURCE may point at the saved
// build/track-fx-start source; define ENGINE_LFO_BASELINE for that build.
#ifndef AUDIO_ENGINE_SOURCE
#error "Set AUDIO_ENGINE_SOURCE to an absolute Audio_Engine.cpp path"
#endif
#include AUDIO_ENGINE_SOURCE

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>

static void Setup(int algo) {
    tracks[0] = Track{};
    Track& t = tracks[0];
    t.engineType = ENGINE_SYNTH;
    t.algorithm = algo;
    t.stepLength = 16;
    t.localTick = 0;
    t.steps[0].params.reset();
    t.coarse = 0; t.fine = 0; t.coarse2 = (algo == ALGO_CARRIER_MOD || algo == ALGO_PERC) ? 3 : 4;
    t.fine2 = 0; t.fmFeedback = 43;
    t.morph = 41; t.morph2 = 37;
    t.volume = 81; t.volume2 = 72;
    t.attack = t.attack2 = 0;
    t.decay = t.decay2 = 72;
    t.sustain = t.sustain2 = 80;
    t.release = t.release2 = 30;
    t.filterCutoff = 99; t.filterResonance = 0; t.filterEnvDepth = 0;
    t.noiseVolume = 0; t.masterVolume = 99;
    g_trackVoiceMod[0] = TrackVoiceMod{};
}

static uint64_t Render(int algo, int rate, float shape, float motion,
                       int frames = 4096, int coarse2 = -1000) {
    Setup(algo);
    if (coarse2 != -1000) tracks[0].coarse2 = coarse2;
    g_sampleRate = rate;
#ifndef ENGINE_LFO_BASELINE
    g_trackVoiceMod[0].engineShape = shape;
    g_trackVoiceMod[0].engineMotion = motion;
#else
    (void)shape; (void)motion;
#endif
    static SynthVoice voice; // fixed comb memory; no stack overflow
    voice = SynthVoice{};
    voice.Trigger(220.0f, 0, 0, 3);
    uint64_t hash = 1469598103934665603ull;
    double energy = 0.0;
    for (int i = 0; i < frames; ++i) {
        const float x = voice.Process(0);
        assert(std::isfinite(x));
        energy += double(x) * x;
        uint32_t bits;
        std::memcpy(&bits, &x, sizeof bits);
        hash = (hash ^ bits) * 1099511628211ull;
    }
    assert(energy > 0.000001);
#ifndef ENGINE_LFO_BASELINE
    assert(voice.modEngineShapeOffset == shape);
    assert(voice.modEngineMotionOffset == motion);
#endif
    return hash;
}

#ifndef ENGINE_LFO_BASELINE
static void HighNoteMotion(int algo, int rate, bool zeroCrossing) {
    Setup(algo);
    tracks[0].coarse2 = (algo == ALGO_PARALLEL) ? 96 : 16;
    if (zeroCrossing) {
        ModSlot& slot = tracks[0].lfo1Slots[0];
        slot.destType = 1;
        slot.destTrack = 0;
        slot.destParam = DEST_ENGINE_MOTION;
        slot.depth = 99;
        g_globalLFOValues[0][0] = 0.0f;
        AccumulateTrackVoiceMods();
        assert(g_trackVoiceMod[0].engineMotionActive);
        assert(g_trackVoiceMod[0].engineMotion == 0.0f);
    } else {
        g_trackVoiceMod[0].engineMotion = 99.0f;
    }
    g_sampleRate = rate;
    static SynthVoice voice;
    voice = SynthVoice{};
    voice.Trigger(12543.85f, 0, 0, 3); // MIDI 127 vicinity
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 8192; ++i) {
        if (i == 128) voice.phase2 = 8.25f; // old high-ratio phase on route change
        const float x = voice.Process(0);
        assert(std::isfinite(x));
        if (i >= 128) assert(voice.phase2 >= 0.0f && voice.phase2 < 1.0f);
    }
    assert(voice.modEngineMotionOffset == (zeroCrossing ? 0.0f : 99.0f));
    assert(voice.modEngineMotionActive == zeroCrossing);
    assert(std::chrono::steady_clock::now() - start < std::chrono::seconds(10));
}
#endif

int main() {
    InitSineLut(); InitVolumeCurve();
    constexpr int algos[] = { ALGO_PARALLEL, ALGO_CARRIER_MOD, ALGO_PERC,
                              ALGO_COMB, ALGO_RUNG, ALGO_PRISM, ALGO_LATEX };
    constexpr const char* names[] = { "Dual", "FM", "Perc", "String", "RUNG", "PRISM", "LATEX" };
    for (int i = 0; i < 7; ++i) {
        const uint64_t base = Render(algos[i], 48000, 0, 0);
        std::cout << "BASE " << names[i] << ' ' << base << '\n';
#ifndef ENGINE_LFO_BASELINE
        assert(Render(algos[i], 48000, 0, 0) == base);
        assert(Render(algos[i], 48000, 37, 0) != base);
        if (algos[i] != ALGO_COMB) assert(Render(algos[i], 48000, 0, 37) != base);
        for (int rate : {32000, 44100, 48000, 96000}) {
            Render(algos[i], rate, 99, 99, 1024);
            Render(algos[i], rate, -99, -99, 1024);
        }
#endif
    }
#ifndef ENGINE_LFO_BASELINE
    // At RAT 0, both negative motion values cross the same 0.05 floor.
    // Identical hashes prove the lower bound is reached in both FM paths.
    for (int algo : {ALGO_CARRIER_MOD, ALGO_PERC})
        for (int rate : {32000, 44100, 48000, 96000}) {
            const uint64_t floorA = Render(algo, rate, 0, -99, 4096, 0);
            const uint64_t floorB = Render(algo, rate, 0, -50, 4096, 0);
            assert(floorA == floorB);
            assert(Render(algo, rate, 0, 99, 4096, 16) != floorA);
        }
    for (int algo : {ALGO_PARALLEL, ALGO_CARRIER_MOD})
        for (int rate : {32000, 44100, 48000, 96000}) {
            HighNoteMotion(algo, rate, false);
            HighNoteMotion(algo, rate, true);
        }
    std::cout << "Engine LFO DSP checks passed\n";
#endif
}
