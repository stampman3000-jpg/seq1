// Offline voice-level test and WAV renderer. Compile with AUDIO_ENGINE_SOURCE
// pointing at the current (or saved baseline) Audio_Engine.cpp; see
// tools/run_perc_dsp_test.py. Including that translation unit gives this test
// access to SynthVoice without adding test hooks to the audio callback.
#ifndef AUDIO_ENGINE_SOURCE
#error "Set AUDIO_ENGINE_SOURCE to an absolute Audio_Engine.cpp path"
#endif
#include AUDIO_ENGINE_SOURCE

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
constexpr int kRate = 48000;
constexpr int kFrames = kRate;

struct Render {
    std::vector<float> samples;
    float peak = 0.0f;
    double firstRms = 0.0;
    double lateRms = 0.0;
    uint64_t hash = 1469598103934665603ull;
};

static void Require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

static void WriteLE16(std::ostream& out, uint16_t v) {
    out.put(static_cast<char>(v & 255));
    out.put(static_cast<char>((v >> 8) & 255));
}
static void WriteLE32(std::ostream& out, uint32_t v) {
    WriteLE16(out, static_cast<uint16_t>(v));
    WriteLE16(out, static_cast<uint16_t>(v >> 16));
}
static void SaveWav(const fs::path& path, const std::vector<float>& samples) {
    std::ofstream out(path, std::ios::binary);
    Require(out.good(), "cannot write " + path.string());
    const uint32_t bytes = static_cast<uint32_t>(samples.size() * 2);
    out.write("RIFF", 4); WriteLE32(out, 36 + bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); WriteLE32(out, 16); WriteLE16(out, 1); WriteLE16(out, 1);
    WriteLE32(out, kRate); WriteLE32(out, kRate * 2); WriteLE16(out, 2); WriteLE16(out, 16);
    out.write("data", 4); WriteLE32(out, bytes);
    for (float x : samples) {
        const float clipped = std::clamp(x, -1.0f, 1.0f);
        WriteLE16(out, static_cast<uint16_t>(static_cast<int16_t>(std::lround(clipped * 32767.0f))));
    }
    Require(out.good(), "incomplete WAV " + path.string());
}

static void Common(int algorithm) {
    tracks[0] = Track{};
    Track& t = tracks[0];
    t.engineType = ENGINE_SYNTH;
    t.algorithm = algorithm;
    t.stepLength = 16;
    t.localTick = 0;
    t.steps[0].params.reset();
    g_trackVoiceMod[0] = TrackVoiceMod{};
    t.morph = 0; t.morph2 = 0;
    t.coarse = 0; t.fine = 0; t.coarse2 = 1; t.fine2 = 0;
    t.volume = 85; t.volume2 = 0;
    t.attack = 0; t.decay = 65; t.sustain = 0; t.release = 10;
    t.attack2 = 0; t.decay2 = 30; t.sustain2 = 0; t.release2 = 10;
    t.noiseVolume = 0; t.noiseAttack = 0; t.noiseHold = 0; t.noiseDecay = 30;
    t.filterType = 0; t.filterCutoff = 99; t.filterResonance = 0; t.filterEnvDepth = 0;
    t.fmFeedback = 0; t.masterVolume = 99; t.glideTime = 0;
}

static Render Run(float hz, int depth, int sweep, bool perc, int releaseAt = -1) {
    // Static because SynthVoice contains a 256 KB comb buffer. This assignment
    // and the WAV/vector work are outside the audio callback being tested.
    static SynthVoice voice;
    voice = SynthVoice{};
    voice.Trigger(hz, depth, sweep, 3, false, 0, 0, perc);
    Render result;
    result.samples.reserve(kFrames);
    double firstEnergy = 0.0, lateEnergy = 0.0;
    for (int i = 0; i < kFrames; ++i) {
        if (i == releaseAt) voice.Release();
        const float x = voice.Process(0);
        Require(std::isfinite(x), "nonfinite output at frame " + std::to_string(i));
        Require(!perc || std::fabs(x) <= 1.00001f, "Perc voice exceeded unity at frame " + std::to_string(i));
        result.samples.push_back(x);
        result.peak = std::max(result.peak, std::fabs(x));
        if (i < 2400) firstEnergy += static_cast<double>(x) * x;
        if (i >= 36000) lateEnergy += static_cast<double>(x) * x;
        uint32_t bits;
        std::memcpy(&bits, &x, sizeof(bits));
        result.hash ^= bits;
        result.hash *= 1099511628211ull;
    }
    result.firstRms = std::sqrt(firstEnergy / 2400.0);
    result.lateRms = std::sqrt(lateEnergy / 12000.0);
    return result;
}

static void Report(const char* name, const Render& r, bool guard = false) {
    std::cout << (guard ? "GUARD " : "PERC ") << name << " hash=" << r.hash
              << " peak=" << std::fixed << std::setprecision(5) << r.peak
              << " early_rms=" << r.firstRms << " late_rms=" << r.lateRms << '\n';
}

static void GuardRenders() {
    Common(ALGO_CARRIER_MOD); tracks[0].volume2 = 75;
    Report("FM", Run(220.0f, 25, 40, false), true);
    Common(ALGO_PARALLEL); tracks[0].volume2 = 75;
    Report("DUAL", Run(220.0f, 25, 40, false), true);
    Common(ALGO_COMB); tracks[0].volume2 = 75;
    Report("COMB", Run(220.0f, 25, 40, false), true);
}

static void PercRenders(const fs::path& outputDir) {
    fs::create_directories(outputDir);
    auto render = [&](const char* name, float hz, int depth, int sweep) {
        Render r = Run(hz, depth, sweep, true);
        Require(r.peak > 0.03f, std::string(name) + " is unexpectedly quiet");
        Require(r.lateRms < 0.001, std::string(name) + " failed to decay");
        SaveWav(outputDir / (std::string(name) + ".wav"), r.samples);
        Report(name, r);
    };

    Common(ALGO_PERC);
    render("kick", 55.0f, 53, 30);

    Common(ALGO_PERC);
    tracks[0].volume2 = 25; tracks[0].coarse2 = 3; tracks[0].morph2 = 33;
    tracks[0].decay = 75;
    render("tom", 110.0f, 29, 45);

    Common(ALGO_PERC);
    tracks[0].volume2 = 60; tracks[0].morph2 = 66; tracks[0].coarse2 = 4;
    tracks[0].fine2 = 27; tracks[0].noiseVolume = 45;
    render("snare", 180.0f, 12, 20);

    Common(ALGO_PERC);
    tracks[0].volume2 = 94; tracks[0].morph2 = 90; tracks[0].coarse2 = 9;
    tracks[0].fine2 = 35; tracks[0].fmFeedback = 70;
    tracks[0].decay2 = 70; tracks[0].decay = 75;
    render("metal", 220.0f, 0, 0);

    // All controls at their aggressive ends, including noise, resonance,
    // high note, pitch drop and master volume. The ceiling is per voice after
    // the filter and before master volume; it is not a multi-voice bus limiter.
    Common(ALGO_PERC);
    Track& t = tracks[0];
    t.volume = 99; t.volume2 = 99; t.morph = 99; t.morph2 = 99;
    t.coarse2 = 16; t.fine2 = 99; t.fmFeedback = 99;
    t.noiseVolume = 99; t.noiseDecay = 99; t.decay = 99; t.decay2 = 99;
    t.filterResonance = 99; t.filterType = 4;
    Render extreme = Run(8000.0f, 99, 0, true);
    Require(extreme.peak < 1.0f, "Perc resonance ceiling failed");
    Require(extreme.lateRms < 0.001, "extreme Perc tail failed to decay");
    Report("extreme", extreme);

    // Noise joins the body and strike before the filter, so it must pass
    // through the same ceiling. Master volume is downstream and 0 is silence.
    Common(ALGO_PERC);
    t.volume = 0; t.volume2 = 0; t.noiseVolume = 99;
    t.filterResonance = 99; t.filterType = 4;
    Render noise = Run(200.0f, 0, 0, true);
    Require(noise.peak > 0.03f && noise.peak < 1.0f, "noise-only Perc failed bounds");
    Require(noise.lateRms < 0.001, "noise-only Perc failed to decay");
    Report("noise_only", noise);
    t.masterVolume = 0;
    Render muted = Run(200.0f, 0, 0, true);
    Require(muted.peak == 0.0f, "master volume zero leaked Perc output");
    Report("master_zero", muted);

    // Held body and strike must release after a live note-off.
    Common(ALGO_PERC);
    tracks[0].volume2 = 80; tracks[0].sustain = 99; tracks[0].sustain2 = 99;
    tracks[0].release = 65; tracks[0].release2 = 65;
    Render held = Run(140.0f, 0, 0, true, 9600);
    Require(held.firstRms > 0.03, "held Perc did not sound");
    Require(held.lateRms < 0.001, "held Perc did not release");
    Report("note_off", held);

    // MIX=0 must leave the body alone when strike timbre changes; MIX=99
    // must make those same controls audible.
    Common(ALGO_PERC);
    Render dryA = Run(130.0f, 0, 0, true);
    tracks[0].morph2 = 99; tracks[0].coarse2 = 11; tracks[0].fine2 = 43;
    Render dryB = Run(130.0f, 0, 0, true);
    Require(dryA.hash == dryB.hash, "strike leaked through MIX=0");
    tracks[0].volume2 = 99;
    Render wet = Run(130.0f, 0, 0, true);
    Require(wet.hash != dryA.hash, "MIX did not reveal strike");
    Report("mix_min", dryA);
    Report("mix_max", wet);
}

int main(int argc, char** argv) {
    try {
        const bool guardOnly = argc > 1 && std::string(argv[1]) == "--guard-only";
        const fs::path outputDir = !guardOnly && argc > 1 ? fs::path(argv[1]) : fs::path("build/engine-previews/audio");
        g_sampleRate = kRate;
        InitSineLut();
        InitVolumeCurve();
        if (!guardOnly) {
#if defined(SEQ1_TEST_STARTUP_POLL)
            // Model startup after a failed open. Polling the same request must
            // never attempt to open an audio device from the UI loop.
            tracks[7].engineType = ENGINE_SYNTH;
            g_audioInitialized = false;
            g_audioRequestApplied = true;
            g_audioRequestedDuplex = false;
            g_audioRequestedCapture = g_usbCaptureRequested;
            g_audioRequestedListCount = (int)g_usbCaptures.size();
            const auto pollStart = std::chrono::steady_clock::now();
            for (int i = 0; i < 10000; ++i) PollUsbAudioDevice();
            Require(!g_audioInitialized, "failed-device poll reopened audio");
            Require(std::chrono::steady_clock::now() - pollStart < std::chrono::seconds(1),
                    "failed-device polling blocked the UI");
            std::cout << "PASS failed audio open: 10000 polls return without retry\n";
#endif
            PercRenders(outputDir);
        }
        GuardRenders();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Perc DSP test failed: " << e.what() << '\n';
        return 1;
    }
}
