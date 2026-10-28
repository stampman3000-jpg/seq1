#include "../src/Comb_Filter_FX.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>

static float sample(CombFilterFX& fx, float input, int tune = 50,
                    int feedback = 50, int damp = 0, int drive = 0,
                    int mix = 99, float rate = 48000.0f) {
    const float output = fx.process(input, tune, feedback, damp, drive, mix, rate);
    assert(std::isfinite(output));
    return output;
}

static void testEndpoints() {
    CombFilterFX fx;
    fx.initialize();
    for (int i = 0; i < 12000; ++i) {
        const float input = i == 0 ? 1.0f : (i == 5000 ? -0.3f : 0.0f);
        assert(sample(fx, input, 47, 99, 0, 0, 0) == input);
    }
    fx.reset();
    const float first = sample(fx, 1.0f, 50, 50);
    assert(first == 0.0f);
    float peak = 0.0f;
    for (int i = 0; i < 500; ++i)
        peak = std::fmax(peak, std::fabs(sample(fx, 0.0f)));
    assert(peak > 0.4f && peak <= 1.0f);
    float late = 0.0f;
    for (int i = 0; i < 500; ++i)
        late = std::fmax(late, std::fabs(sample(fx, 0.0f)));
    assert(late < 1.0e-5f); // FDBK=50 adds no repeats.
}

static void testFrequencyTracking() {
    constexpr float rates[] = {32000.0f, 44100.0f, 48000.0f, 96000.0f};
    constexpr int tunes[] = {0, 30, 60, 99};
    for (float rate : rates) for (int tune : tunes) {
        CombFilterFX fx;
        fx.initialize(rate);
        sample(fx, 1.0f, tune, 50, 0, 0, 99, rate);
        int firstEcho = -1;
        float peak = 0.0f;
        for (int i = 1; i < 3100; ++i) {
            const float value = std::fabs(sample(fx, 0.0f, tune, 50, 0, 0, 99, rate));
            if (value > peak) { peak = value; firstEcho = i; }
        }
        const float desiredHz = 35.0f * std::exp(5.4317402f * tune / 99.0f);
        const float wantedDelay = rate / desiredHz;
        assert(peak > 0.4f);
        assert(std::fabs(static_cast<float>(firstEcho) - wantedDelay) <= 1.5f);
    }
}

static void testFeedbackAndTail() {
    CombFilterFX positive, negative;
    positive.initialize();
    negative.initialize();
    float difference = 0.0f;
    float earlyEnergy = 0.0f, lateEnergy = 0.0f;
    for (int i = 0; i < 20000; ++i) {
        const float in = i == 0 ? 1.0f : 0.0f;
        const float plus = sample(positive, in, 50, 99);
        const float minus = sample(negative, in, 50, 0);
        difference += std::fabs(plus - minus);
        if (i >= 100 && i < 500) earlyEnergy += plus * plus;
        if (i >= 15000) lateEnergy += plus * plus;
        assert(std::fabs(plus) < 2.0f && std::fabs(minus) < 2.0f);
    }
    assert(difference > 2.0f);
    assert(earlyEnergy > 0.2f);
    assert(lateEnergy > 0.0f && lateEnergy < earlyEnergy);
}

static void testDriveAndControlChanges() {
    CombFilterFX clean, driven, barelyDriven, lowClean, lowDrive, animated;
    clean.initialize(); driven.initialize(); barelyDriven.initialize();
    lowClean.initialize(); lowDrive.initialize(); animated.initialize();
    sample(clean, 4.0f, 50, 50);
    sample(driven, 4.0f, 50, 50, 0, 99);
    sample(barelyDriven, 4.0f, 50, 50, 0, 1);
    sample(lowClean, 0.5f, 50, 50, 0, 0);
    sample(lowDrive, 0.5f, 50, 50, 0, 1);
    float cleanPeak = 0.0f, drivePeak = 0.0f;
    float barelyDrivenPeak = 0.0f, lowCleanPeak = 0.0f, lowDrivePeak = 0.0f;
    for (int i = 0; i < 500; ++i) {
        cleanPeak = std::fmax(cleanPeak, std::fabs(sample(clean, 0.0f)));
        drivePeak = std::fmax(drivePeak, std::fabs(sample(driven, 0.0f, 50, 50, 0, 99)));
        barelyDrivenPeak = std::fmax(barelyDrivenPeak,
            std::fabs(sample(barelyDriven, 0.0f, 50, 50, 0, 1)));
        lowCleanPeak = std::fmax(lowCleanPeak,
            std::fabs(sample(lowClean, 0.0f, 50, 50, 0, 0)));
        lowDrivePeak = std::fmax(lowDrivePeak,
            std::fabs(sample(lowDrive, 0.0f, 50, 50, 0, 1)));
    }
    assert(cleanPeak > 1.2f && cleanPeak <= 1.8f);
    assert(drivePeak < 1.0f);
    assert(cleanPeak - barelyDrivenPeak < 0.03f);
    assert(barelyDrivenPeak > drivePeak);
    assert(lowCleanPeak > 0.3f && lowCleanPeak <= 0.5f);
    assert(lowDrivePeak < lowCleanPeak && lowCleanPeak - lowDrivePeak < 0.01f);
    for (int i = 0; i < 100000; ++i) {
        const int tune = (i / 191) % 2 ? 99 : 0;
        const int fb = (i / 307) % 2 ? 99 : 0;
        const int damp = (i / 401) % 2 ? 99 : 0;
        const int drive = (i / 503) % 2 ? 99 : 0;
        const int mix = (i / 607) % 2 ? 99 : 0;
        const float in = 0.8f * std::sin(0.017f * i);
        const float out = sample(animated, in, tune, fb, damp, drive, mix);
        assert(std::fabs(out) < 5.0f);
    }
}

static void testMixFade() {
    CombFilterFX fx;
    fx.initialize();
    sample(fx, 0.0f, 0, 50, 0, 0, 99);
    float previous = -1.0f;
    for (int i = 0; i < 100; ++i) {
        const float out = sample(fx, 0.5f, 0, 50, 0, 0, 0);
        assert(out >= previous && out < 0.5f);
        previous = out;
    }
    // Once the 3 ms fade has settled, MIX=0 is exactly dry.
    for (int i = 0; i < 5000; ++i)
        sample(fx, 0.5f, 0, 50, 0, 0, 0);
    assert(sample(fx, -0.345f, 0, 50, 0, 0, 0) == -0.345f);
}

static void testHotSustainedInputBound() {
    CombFilterFX positive, negative;
    positive.initialize(); negative.initialize();
    for (int i = 0; i < 200000; ++i) {
        const float plus = sample(positive, 1.0f, 50, 99, 0, 0);
        const float minus = sample(negative, -1.0f, 50, 99, 0, 0);
        assert(std::fabs(plus) <= 1.81f);
        assert(std::fabs(minus) <= 1.81f);
    }
}

static void testLogicalResetAndWrap() {
    CombFilterFX fx;
    fx.initialize();
    sample(fx, 1.0f, 50, 99);
    bool heardTail = false;
    for (int i = 0; i < 500; ++i)
        heardTail |= std::fabs(sample(fx, 0.0f, 50, 99)) > 0.01f;
    assert(heardTail);

    fx.reset(); // Must invalidate old delay slots without clearing the array.
    for (int i = 0; i < 3 * static_cast<int>(CombFilterFX::kBufferSize); ++i)
        assert(sample(fx, 0.0f, 50, 99) == 0.0f);

    // A new impulse can still build a fresh tail after the write head wrapped.
    sample(fx, 1.0f, 50, 99);
    bool heardNewTail = false;
    for (int i = 0; i < 500; ++i)
        heardNewTail |= std::fabs(sample(fx, 0.0f, 50, 99)) > 0.01f;
    assert(heardNewTail);
}

static void benchmark() {
    static CombFilterFX tracks[8];
    for (auto& track : tracks) track.initialize();
    volatile float sink = 0.0f;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 48000; ++i)
        for (auto& track : tracks)
            sink = sink + sample(track, i % 4000 == 0 ? 0.25f : 0.0f,
                                 47, 90, 30, 40, 75);
    const auto elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - start).count();
    std::printf("comb: sizeof=%zu bytes/track, eight-track 1 s audio=%.4f s, sink=%g\n",
                sizeof(CombFilterFX), elapsed, static_cast<double>(sink));
    assert(sizeof(CombFilterFX) <= 50000);
}

int main() {
    testEndpoints();
    testFrequencyTracking();
    testFeedbackAndTail();
    testDriveAndControlChanges();
    testMixFade();
    testHotSustainedInputBound();
    testLogicalResetAndWrap();
    benchmark();
    std::puts("comb: all tests passed");
}
