#pragma once

#include "Prism_Tables.hpp"
#include <algorithm>
#include <cmath>

// PRISM's table reader is shared by the synth and its waveform preview.
// Parameters are normalized 0..1; phase is normalized 0..1.
namespace Prism {
inline float Wrap(float phase) {
    return phase - std::floor(phase);
}

inline float Cell(int bank, int frame, int mip, float phase) {
    const float position = Wrap(phase) * float(kTableSize);
    const int i = int(position); // position < 256
    const float t = position - float(i);
    const int16_t* const row = kWave[bank][frame][mip];
    return (float(row[i]) + (float(row[i + 1]) - float(row[i])) * t) * (1.0f / 32767.0f);
}

inline float Lookup(float phase, float scan, float bank, int mip) {
    const float s = std::clamp(scan, 0.0f, 1.0f) * float(kFrameCount - 1);
    const float b = std::clamp(bank, 0.0f, 1.0f) * float(kBankCount - 1);
    const int s0 = int(s), b0 = int(b);
    const int s1 = std::min(s0 + 1, kFrameCount - 1);
    const int b1 = std::min(b0 + 1, kBankCount - 1);
    const float st = s - float(s0), bt = b - float(b0);
    const float a0 = Cell(b0, s0, mip, phase);
    const float a1 = Cell(b0, s1, mip, phase);
    const float c0 = Cell(b1, s0, mip, phase);
    const float c1 = Cell(b1, s1, mip, phase);
    return (a0 + (a1 - a0) * st) * (1.0f - bt)
         + (c0 + (c1 - c0) * st) * bt;
}

inline float SafeMip(float hz, float sampleRate, float warp) {
    // Reserve Nyquist headroom for phase distortion and folding. The fold is
    // deliberately strongest at high warp, so high notes choose darker mips.
    const float effective = std::max(hz, 1.0f) * (1.0f + 5.0f * warp);
    const float harmonics = 0.42f * sampleRate / effective;
    for (int mip = 0; mip < kMipCount - 1; ++mip) {
        const float brightLimit = float(kMaxHarmonics[mip]);
        if (harmonics >= brightLimit) {
            // The brighter table never contributes until its highest partial
            // is inside the conservative harmonic budget. From there it fades
            // in over another half of that budget, avoiding hard mip edges.
            const float bright = std::clamp((harmonics / brightLimit - 1.0f) * 2.0f, 0.0f, 1.0f);
            return float(mip + 1) - bright;
        }
    }
    return float(kMipCount - 1);
}

inline float WarpPhase(float phase, float warp) {
    // Two linear half-cycles keep the period and root pitch exact while
    // sweeping a hard phase-distortion breakpoint across the cycle.
    const float pivot = 0.5f - 0.36f * warp;
    return phase < pivot ? phase * (0.5f / pivot)
                         : 0.5f + (phase - pivot) * (0.5f / (1.0f - pivot));
}

inline float Fold(float value, float warp) {
    // Continuous triangular fold, with exactly unity gain at warp zero.
    const float drive = 1.0f + 3.0f * warp * warp;
    const float x = value * drive;
    // |x| <= 4 because tables are peak-normalized and drive tops out at 4.
    const float a = std::fabs(x);
    const float foldedMagnitude = (a <= 1.0f) ? a : ((a <= 3.0f) ? (2.0f - a) : (a - 4.0f));
    const float folded = (x < 0.0f) ? -foldedMagnitude : foldedMagnitude;
    return value * (1.0f - warp * 0.8f) + folded * (warp * 0.8f);
}

inline float PreviewWave(float phase, float scanNormalized, float bankNormalized) {
    return Lookup(phase, scanNormalized, bankNormalized, 0);
}
} // namespace Prism
