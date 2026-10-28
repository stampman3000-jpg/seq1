#pragma once

#include <algorithm>
#include <cmath>

// Mono, three-resonance vocal filter. All coefficient math is cached on
// parameter changes; the sample path has no allocation or transcendental work.
struct FormantFilterFX {
    void reset() {
        for (Band& b : bands_) { b.s1 = 0.0f; b.s2 = 0.0f; }
        initialized_ = false;
        cachedVowel_ = cachedShift_ = cachedReso_ = cachedDrive_ = cachedMix_ = -1;
        cachedRate_ = -1.0f;
        driveAmount_ = 0.0f;
        driveGain_ = 1.0f;
        mix_ = 0.0f;
    }

    // VOWEL A-E-I-O-U, interpolated across 0..99. SHIFT 50 = centre,
    // 0..99 spans +/- one octave. RESO increases formant Q. DRIVE 0 clean.
    // MIX 0 dry, 99 wet. Valid rates: 32..96 kHz; otherwise 48 kHz.
    float process(float input, int vowel, int shift, int reso, int drive,
                  int mix, float sampleRate) {
        if (!std::isfinite(input)) input = 0.0f;
        update(vowel, shift, reso, drive, mix, sampleRate);
        if (!initialized_) {
            for (Band& b : bands_) { b.g = b.targetG; b.k = b.targetK; b.weight = b.targetWeight; }
            driveAmount_ = targetDriveAmount_;
            driveGain_ = targetDriveGain_;
            mix_ = targetMix_;
            initialized_ = true;
        } else {
            for (Band& b : bands_) {
                b.g += smooth_ * (b.targetG - b.g);
                b.k += smooth_ * (b.targetK - b.k);
                b.weight += smooth_ * (b.targetWeight - b.weight);
            }
            driveAmount_ += smooth_ * (targetDriveAmount_ - driveAmount_);
            driveGain_ += smooth_ * (targetDriveGain_ - driveGain_);
            mix_ += smooth_ * (targetMix_ - mix_);
        }

        float excitation = input;
        if (driveAmount_ > 0.0f) {
            const float driven = input * driveGain_;
            const float soft = driven / (1.0f + std::fabs(driven));
            excitation += driveAmount_ * (soft - excitation);
        }
        float wet = 0.0f;
        for (Band& b : bands_) {
            // Topology-preserving state-variable bandpass. k-normalization
            // keeps the resonant peak controlled across RESO settings.
            const float a1 = 1.0f / (1.0f + b.g * (b.g + b.k));
            const float a2 = b.g * a1;
            const float a3 = b.g * a2;
            const float v3 = excitation - b.s2;
            const float bp = a1 * b.s1 + a2 * v3;
            const float lp = b.s2 + a2 * b.s1 + a3 * v3;
            b.s1 = 2.0f * bp - b.s1;
            b.s2 = 2.0f * lp - b.s2;
            if (std::fabs(b.s1) < 1.0e-20f) b.s1 = 0.0f;
            if (std::fabs(b.s2) < 1.0e-20f) b.s2 = 0.0f;
            wet += b.weight * (bp * b.k);
        }
        wet *= 2.2f;
        if (targetMix_ == 0.0f && mix_ < 1.0e-4f) mix_ = 0.0f;
        return input + mix_ * (wet - input);
    }

private:
    struct Band {
        float s1=0.0f, s2=0.0f;
        float g=0.0f, k=0.5f, weight=0.0f;
        float targetG=0.0f, targetK=0.5f, targetWeight=0.0f;
    };
    static int bound(int x) { return std::clamp(x, 0, 99); }
    static float validRate(float r) {
        return std::isfinite(r) && r >= 32000.0f && r <= 96000.0f ? r : 48000.0f;
    }
    void update(int vowel, int shift, int reso, int drive, int mix, float rate) {
        vowel=bound(vowel); shift=bound(shift); reso=bound(reso);
        drive=bound(drive); mix=bound(mix);
        rate=validRate(rate);
        if (vowel!=cachedVowel_ || shift!=cachedShift_ || reso!=cachedReso_ || rate!=cachedRate_) {
            cachedVowel_=vowel; cachedShift_=shift; cachedReso_=reso; cachedRate_=rate;
            smooth_=1.0f/(0.004f*rate);
            // Approximate sung-vowel resonances in Hz; original voicing curve.
            static constexpr float hz[5][3] = {
                {800.0f, 1200.0f, 2800.0f}, // A
                {500.0f, 1900.0f, 2650.0f}, // E
                {300.0f, 2300.0f, 3000.0f}, // I
                {500.0f, 900.0f, 2550.0f},  // O
                {350.0f, 800.0f, 2200.0f}   // U
            };
            static constexpr float weights[5][3] = {
                {1.00f, 0.68f, 0.43f}, {0.85f, 1.00f, 0.38f},
                {0.65f, 1.00f, 0.50f}, {1.00f, 0.60f, 0.35f},
                {0.86f, 0.54f, 0.30f}
            };
            const float position=4.0f*static_cast<float>(vowel)/99.0f;
            const int lo=std::min(3,static_cast<int>(position));
            const int hi=lo+1;
            const float fraction=position-static_cast<float>(lo);
            const float octaves=shift<50 ? (shift-50)/50.0f : (shift-50)/49.0f;
            const float multiplier=std::exp(0.69314718f*octaves);
            const float q=2.5f+10.0f*static_cast<float>(reso)/99.0f;
            for (int i=0;i<3;++i) {
                const float frequency=std::clamp(
                    (hz[lo][i]+fraction*(hz[hi][i]-hz[lo][i]))*multiplier,
                    80.0f, 0.43f*rate);
                bands_[i].targetG=std::tan(3.14159265f*frequency/rate);
                bands_[i].targetK=1.0f/q;
                bands_[i].targetWeight=weights[lo][i]+fraction*(weights[hi][i]-weights[lo][i]);
            }
        }
        if (drive!=cachedDrive_) {
            cachedDrive_=drive;
            const float d=static_cast<float>(drive)/99.0f;
            targetDriveAmount_=d;
            targetDriveGain_=1.0f+9.0f*d*d;
        }
        if (mix!=cachedMix_) { cachedMix_=mix; targetMix_=static_cast<float>(mix)/99.0f; }
    }

    Band bands_[3]{};
    int cachedVowel_=-1, cachedShift_=-1, cachedReso_=-1;
    int cachedDrive_=-1, cachedMix_=-1;
    float cachedRate_=-1.0f;
    float smooth_=1.0f/192.0f;
    float targetDriveAmount_=0.0f, driveAmount_=0.0f;
    float targetDriveGain_=1.0f, driveGain_=1.0f;
    float targetMix_=0.0f, mix_=0.0f;
    bool initialized_=false;
};
