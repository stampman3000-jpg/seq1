#pragma once

#include <cmath>
#include <cstdint>

// Mono, per-track, tuned comb insert. Eight instances occupy about 385 KiB.
// Construct/initialize outside the audio callback. process() never allocates.
struct CombFilterFX {
    static constexpr uint32_t kBufferSize = 4096;

    // Prepare a fresh logical delay line. No buffer-sized work is done here.
    void initialize(float sampleRate = 48000.0f) {
        reset();
        rate_ = validRate(sampleRate);
        cachedRate_ = -1.0f;
    }

    // O(1) tail kill for completed type switches. Never use per sample.
    // A 64-bit generation makes reuse of an old tag unreachable in practice.
    void reset() {
        ++generation_;
        if (generation_ == 0) ++generation_;
        writeIndex_ = 0;
        lowpass_ = 0.0f;
        dcEstimate_ = 0.0f;
        delaySamples_ = 0.0f;
        feedback_ = 0.0f;
        dampAlpha_ = 1.0f;
        driveGain_ = 1.0f;
        driveAmount_ = 0.0f;
        mix_ = 0.0f;
        cachedTune_ = cachedFeedback_ = cachedDamp_ = -1;
        cachedDrive_ = cachedMix_ = -1;
        cachedRate_ = -1.0f;
    }

    // TUNE 0..99: logarithmic 35..8000 Hz. FDBK 0..49 negative, 50 zero,
    // 51..99 positive, with absolute loop gain <= .965. DAMP 0 bright,
    // 99 dark. DRIVE 0 clean, 99 saturated. MIX 0 exact dry, 99 wet.
    // Supports 32, 44.1, 48 and 96 kHz; invalid/out-of-range rates use 48 kHz.
    float process(float input, int tune, int feedback, int damp, int drive,
                  int mix, float sampleRate) {
        if (!std::isfinite(input)) input = 0.0f;
        updateTargets(tune, feedback, damp, drive, mix, sampleRate);

        if (delaySamples_ == 0.0f) {
            delaySamples_ = targetDelay_;
            feedback_ = targetFeedback_;
            dampAlpha_ = targetDampAlpha_;
            driveGain_ = targetDriveGain_;
            driveAmount_ = targetDriveAmount_;
            mix_ = targetMix_;
        } else {
            delaySamples_ += smoothing_ * (targetDelay_ - delaySamples_);
            feedback_ += smoothing_ * (targetFeedback_ - feedback_);
            dampAlpha_ += smoothing_ * (targetDampAlpha_ - dampAlpha_);
            driveGain_ += smoothing_ * (targetDriveGain_ - driveGain_);
            driveAmount_ += smoothing_ * (targetDriveAmount_ - driveAmount_);
            mix_ += smoothing_ * (targetMix_ - mix_);
        }

        float position = static_cast<float>(writeIndex_) - delaySamples_;
        if (position < 0.0f) position += static_cast<float>(kBufferSize);
        const uint32_t first = static_cast<uint32_t>(position);
        const uint32_t second = (first + 1u) & (kBufferSize - 1u);
        const float fraction = position - static_cast<float>(first);
        const float earlier = tags_[first] == generation_ ? delay_[first] : 0.0f;
        const float later = tags_[second] == generation_ ? delay_[second] : 0.0f;
        const float wet = earlier + fraction * (later - earlier);

        lowpass_ += dampAlpha_ * (wet - lowpass_);
        dcEstimate_ += dcAlpha_ * (lowpass_ - dcEstimate_);
        const float loop = lowpass_ - dcEstimate_;
        float toWrite = input + feedback_ * loop;
        // Crossfade the driven branch so even DRIVE=1 begins continuously.
        if (driveAmount_ > 0.0f) {
            const float driven = toWrite * driveGain_;
            const float saturated = driven / (1.0f + std::fabs(driven));
            toWrite += driveAmount_ * (saturated - toWrite);
        }
        // Safety knee is transparent below 1.25, and asymptotes to 1.8.
        // This bounds a hot sustained voice with maximum positive feedback.
        const float magnitude = std::fabs(toWrite);
        if (magnitude > 1.25f) {
            const float excess = magnitude - 1.25f;
            const float bounded = 1.25f + excess / (1.0f + excess / 0.55f);
            toWrite = std::copysign(bounded, toWrite);
        }
        delay_[writeIndex_] = std::isfinite(toWrite) ? toWrite : 0.0f;
        tags_[writeIndex_] = generation_;
        writeIndex_ = (writeIndex_ + 1u) & (kBufferSize - 1u);

        if (std::fabs(lowpass_) < 1.0e-20f) lowpass_ = 0.0f;
        if (std::fabs(dcEstimate_) < 1.0e-20f) dcEstimate_ = 0.0f;
        // Preserve the P-lock fade; finish at a truly exact dry endpoint.
        if (targetMix_ == 0.0f && mix_ < 1.0e-4f) mix_ = 0.0f;
        return input + mix_ * (wet - input);
    }

private:
    static int bounded(int value) { return value < 0 ? 0 : (value > 99 ? 99 : value); }
    static float validRate(float rate) {
        return std::isfinite(rate) && rate >= 32000.0f && rate <= 96000.0f
            ? rate : 48000.0f;
    }

    void updateTargets(int tune, int feedback, int damp, int drive, int mix,
                       float sampleRate) {
        tune = bounded(tune);
        feedback = bounded(feedback);
        damp = bounded(damp);
        drive = bounded(drive);
        mix = bounded(mix);
        const float newRate = validRate(sampleRate);
        const bool rateChanged = cachedRate_ != newRate;
        if (rateChanged) {
            rate_ = cachedRate_ = newRate;
            smoothing_ = 1.0f / (0.003f * rate_);
            dcAlpha_ = 1.0f - std::exp(-75.3982237f / rate_); // 12 Hz DC blocker
        }
        if (rateChanged || tune != cachedTune_) {
            cachedTune_ = tune;
            const float hz = 35.0f * std::exp(5.4317402f * (static_cast<float>(tune) / 99.0f));
            targetDelay_ = rate_ / hz;
            if (targetDelay_ < 4.0f) targetDelay_ = 4.0f;
            if (targetDelay_ > static_cast<float>(kBufferSize - 2u))
                targetDelay_ = static_cast<float>(kBufferSize - 2u);
        }
        if (feedback != cachedFeedback_) {
            cachedFeedback_ = feedback;
            const float bipolar = feedback < 50
                ? (static_cast<float>(feedback) - 50.0f) / 50.0f
                : (static_cast<float>(feedback) - 50.0f) / 49.0f;
            targetFeedback_ = 0.965f * bipolar;
        }
        if (rateChanged || damp != cachedDamp_) {
            cachedDamp_ = damp;
            const float dark = static_cast<float>(damp) / 99.0f;
            const float cutoff = 16000.0f * std::exp(-3.5710964f * dark); // 450 Hz at 99
            targetDampAlpha_ = dark == 0.0f ? 1.0f
                : 1.0f - std::exp(-6.2831853f * cutoff / rate_);
        }
        if (drive != cachedDrive_) {
            cachedDrive_ = drive;
            const float amount = static_cast<float>(drive) / 99.0f;
            targetDriveAmount_ = amount;
            targetDriveGain_ = 1.0f + 11.0f * amount * amount;
        }
        if (mix != cachedMix_) {
            cachedMix_ = mix;
            targetMix_ = static_cast<float>(mix) / 99.0f;
        }
    }

    float delay_[kBufferSize] = {};
    uint64_t tags_[kBufferSize] = {};
    uint64_t generation_ = 1;
    uint32_t writeIndex_ = 0;
    float rate_ = 48000.0f;
    float cachedRate_ = -1.0f;
    int cachedTune_ = -1, cachedFeedback_ = -1, cachedDamp_ = -1;
    int cachedDrive_ = -1, cachedMix_ = -1;
    float smoothing_ = 1.0f / 144.0f;
    float dcAlpha_ = 0.00157f;
    float targetDelay_ = 100.0f, delaySamples_ = 0.0f;
    float targetFeedback_ = 0.0f, feedback_ = 0.0f;
    float targetDampAlpha_ = 1.0f, dampAlpha_ = 1.0f;
    float targetDriveGain_ = 1.0f, driveGain_ = 1.0f;
    float targetDriveAmount_ = 0.0f, driveAmount_ = 0.0f;
    float targetMix_ = 0.0f, mix_ = 0.0f;
    float lowpass_ = 0.0f, dcEstimate_ = 0.0f;
};
