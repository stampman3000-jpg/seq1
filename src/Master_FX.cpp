#include "Master_FX.hpp"
#include <cmath>
#include <algorithm>

StereoDelay g_masterDelay;
GlueCompressor g_masterCompressor;
StereoReverb g_masterReverb;
TornadoEffect g_masterTornado;

// ==========================================
// 1. STEREO PING-PONG DELAY
// ==========================================
void StereoDelay::init(float sampleRate) {
    maxDelaySamples = (uint32_t)sampleRate; // 1.0 second
    bufferL.assign(maxDelaySamples, 0.0f);
    bufferR.assign(maxDelaySamples, 0.0f);
    writePtr = 0;
}

void StereoDelay::process(float inL, float inR, float& outL, float& outR, float timeNorm, float feedbackNorm, int pingPong, float mixNorm, float sampleRate) {
    // Buffers are owned by EnsureFxRate()/init() — never allocate here.
    if (maxDelaySamples == 0 || bufferL.empty() || bufferR.empty()) {
        outL = inL; outR = inR; return;
    }

    if (mixNorm <= 0.0f) {
        outL = inL; outR = inR; return;
    }

    float delayTimeSec = 0.010f + timeNorm * 0.990f;
    float delaySamplesFloat = delayTimeSec * sampleRate;
    if (delaySamplesFloat > maxDelaySamples - 2) {
        delaySamplesFloat = (float)(maxDelaySamples - 2);
    }

    float readPtrFloat = (float)writePtr - delaySamplesFloat;
    if (readPtrFloat < 0.0f) {
        readPtrFloat += maxDelaySamples;
    }

    uint32_t readPtr0 = (uint32_t)readPtrFloat % maxDelaySamples;
    uint32_t readPtr1 = (readPtr0 + 1) % maxDelaySamples;
    float frac = readPtrFloat - (float)((uint32_t)readPtrFloat);

    float delayOutL = bufferL[readPtr0] * (1.0f - frac) + bufferL[readPtr1] * frac;
    float delayOutR = bufferR[readPtr0] * (1.0f - frac) + bufferR[readPtr1] * frac;

    float feedbackGain = feedbackNorm * 0.92f;

    if (pingPong == 1) {
        bufferL[writePtr] = inL + delayOutR * feedbackGain;
        bufferR[writePtr] = inR + delayOutL * feedbackGain;
    } else {
        bufferL[writePtr] = inL + delayOutL * feedbackGain;
        bufferR[writePtr] = inR + delayOutR * feedbackGain;
    }

    writePtr = (writePtr + 1) % maxDelaySamples;

    outL = inL * (1.0f - mixNorm) + delayOutL * mixNorm;
    outR = inR * (1.0f - mixNorm) + delayOutR * mixNorm;
}

// ==========================================
// 2. PARALLEL DRUM PUNCH BUS (SAT SEND)
// ==========================================
// SAT still drives into the clipper; SYM still tilts the harmonics. TGT=0
// leaves compression off. Above that, threshold is log-spaced from -8 to
// -30 dBFS so the knob works on the already-attenuated send, with ratio and
// a bounded wet makeup rising alongside. A 65 Hz detector HPF keeps sub
// energy from collapsing the envelope; the audible path stays full-range.
void GlueCompressor::process(float inL, float inR, float& outL, float& outR, float driveNorm, float symNorm, float tightNorm, float mixNorm, float sampleRate) {
    if (driveNorm != cachedDrive || symNorm != cachedSym ||
        tightNorm != cachedTight || sampleRate != cachedSampleRate) {
        cachedDrive = driveNorm;
        cachedSym = symNorm;
        cachedTight = tightNorm;
        cachedSampleRate = sampleRate;

        driveGain = 1.0f + driveNorm * 3.0f; // up to +12 dB
        dcOffset = symNorm * 0.35f;

        float safeRate = (sampleRate > 1000.0f) ? sampleRate : 48000.0f;
        attackCoef = expf(-1.0f / (0.008f * safeRate));   // 8 ms, lets the dry transient through
        releaseCoef = expf(-1.0f / (0.140f * safeRate));  // 140 ms body
        hpfAlpha = 1.0f - expf(-2.0f * 3.14159265f * 65.0f / safeRate);

        if (tightNorm <= 0.0f) {
            compressOn = false;
            threshold = 1.0f;
            ratio = 1.0f;
            makeup = 1.0f;
        } else {
            compressOn = true;
            // Log interpolation: -8 dBFS at the first tick, -30 dBFS at 99.
            constexpr float kLogHi = -0.921034037f;  // logf(10^(-8/20))
            constexpr float kLogLo = -3.453877639f;  // logf(10^(-30/20))
            threshold = expf(kLogHi + tightNorm * (kLogLo - kLogHi));
            ratio = 1.0f + tightNorm * 11.0f; // 1:1 -> 12:1

            float threshDb = -20.0f * log10f(threshold);
            float compAmount = 1.0f - (1.0f / ratio);
            float makeupDb = threshDb * compAmount * 0.28f;
            if (makeupDb < 0.0f) makeupDb = 0.0f;
            if (makeupDb > 8.0f) makeupDb = 8.0f;
            makeup = expf(makeupDb * 0.115129255f); // 10^(dB/20)
        }
    }

    float drivenL = inL * driveGain;
    float drivenR = inR * driveGain;

    // Detector-only HPF: audio is unchanged. Mid is enough — this send is mono.
    float mid = (drivenL + drivenR) * 0.5f;
    detectorLp += hpfAlpha * (mid - detectorLp);
    float det = mid - detectorLp;
    float inputLevel = fabsf(det);

    if (inputLevel > envelope) {
        envelope = envelope * attackCoef + inputLevel * (1.0f - attackCoef);
    } else {
        envelope = envelope * releaseCoef + inputLevel * (1.0f - releaseCoef);
    }

    float gainReduction = 1.0f;
    if (compressOn && envelope > threshold) {
        // Linear-domain ratio: out = thresh + (in - thresh) / ratio.
        float compressed = threshold + (envelope - threshold) / ratio;
        gainReduction = compressed / envelope;
        if (gainReduction > 1.0f) gainReduction = 1.0f;
        if (gainReduction < 0.02f) gainReduction = 0.02f;
    }

    float wetGain = gainReduction * makeup;
    float compressedL = drivenL * wetGain;
    float compressedR = drivenR * wetGain;

    auto SoftClip = [](float sample, float offset) {
        float x = sample + offset;
        if (x > 1.0f)  x = 1.0f;
        if (x < -1.0f) x = -1.0f;
        return (x - (x * x * x) / 3.0f) - offset;
    };

    float saturatedL = SoftClip(compressedL, dcOffset);
    float saturatedR = SoftClip(compressedR, dcOffset);

    if (!std::isfinite(saturatedL) || !std::isfinite(saturatedR) ||
        !std::isfinite(envelope) || !std::isfinite(detectorLp)) {
        envelope = 0.0f;
        detectorLp = 0.0f;
        saturatedL = inL;
        saturatedR = inR;
    }

    outL = inL * (1.0f - mixNorm) + saturatedL * mixNorm;
    outR = inR * (1.0f - mixNorm) + saturatedR * mixNorm;
}

// ==========================================
// 3. STEREO SCHROEDER REVERB
// ==========================================
void StereoReverb::init(float sampleRate) {
    uint32_t preDelaySize = (uint32_t)(0.200f * sampleRate); // 200ms pre-delay limit
    preDelayBufferL.assign(preDelaySize, 0.0f);
    preDelayBufferR.assign(preDelaySize, 0.0f);
    preDelayWritePtr = 0;

    // Initialize comb buffers with standard prime spacings scaled to room size
    for (int i = 0; i < 4; ++i) {
        float sizeScale = 1.0f + (float)i * 0.15f;
        uint32_t lLen = (uint32_t)(combLengths[i] * sizeScale);
        combBufferL[i].assign(lLen, 0.0f);
        combBufferR[i].assign(lLen + 23, 0.0f); // Prime offset to widen stereo image [2]
        combWritePtr[i] = 0;
        combWritePtrR[i] = 0;
    }

    // Initialize All-Pass diffusion buffers
    for (int i = 0; i < 2; ++i) {
        allPassBufferL[i].assign(allPassLengths[i], 0.0f);
        allPassBufferR[i].assign(allPassLengths[i] + 13, 0.0f); // Prime offset [2]
        allPassWritePtr[i] = 0;
        allPassWritePtrR[i] = 0;
    }
}

void StereoReverb::process(float inL, float inR, float& outL, float& outR, float decayNorm, float sizeNorm, float predelayNorm, float mixNorm, float sampleRate) {
    // Buffers are owned by EnsureFxRate()/init() — never allocate here.
    if (preDelayBufferL.empty()) {
        outL = inL; outR = inR; return;
    }

    if (mixNorm <= 0.0f) {
        outL = inL; outR = inR; return;
    }

    // 1. Process Pre-delay Line (up to 200ms)
    uint32_t preDelaySize = (uint32_t)preDelayBufferL.size();
    float preDelaySec = predelayNorm * 0.200f;
    uint32_t preDelaySamples = (uint32_t)(preDelaySec * sampleRate);
    if (preDelaySamples >= preDelaySize) preDelaySamples = preDelaySize - 1;

    preDelayBufferL[preDelayWritePtr] = inL;
    preDelayBufferR[preDelayWritePtr] = inR;

    int readPtr = (int)preDelayWritePtr - (int)preDelaySamples;
    if (readPtr < 0) readPtr += preDelaySize;

    float wetInL = preDelayBufferL[readPtr];
    float wetInR = preDelayBufferR[readPtr];

    preDelayWritePtr = (preDelayWritePtr + 1) % preDelaySize;

    // 2. Process 4 Parallel Comb Filters
    float combSumL = 0.0f;
    float combSumR = 0.0f;

    // Base feedback decay gain (RT60 decay time up to 5 seconds)
    float fbGain = 0.5f + decayNorm * 0.45f;

    for (int i = 0; i < 4; ++i) {
            uint32_t lenL = (uint32_t)combBufferL[i].size();
            uint32_t lenR = (uint32_t)combBufferR[i].size();

            float outCombL = combBufferL[i][combWritePtr[i]];
            float outCombR = combBufferR[i][combWritePtrR[i]]; // Use right pointer

            float combInputL = wetInL + outCombL * fbGain;
            float combInputR = wetInR + outCombR * fbGain;

            combBufferL[i][combWritePtr[i]] = combInputL;
            combBufferR[i][combWritePtrR[i]] = combInputR; // Use right pointer

            combSumL += outCombL;
            combSumR += outCombR;

            // Wrap using branch-predicted increments instead of slow modulo
            combWritePtr[i]++;
            if (combWritePtr[i] >= lenL) combWritePtr[i] = 0;

            combWritePtrR[i]++;
            if (combWritePtrR[i] >= lenR) combWritePtrR[i] = 0;
        }

    // Scale down parallel comb sum
    float diffuseInL = combSumL * 0.25f;
    float diffuseInR = combSumR * 0.25f;

    
    // 3. Diffuse reflections using 2 Cascaded All-Pass filters
        for (int i = 0; i < 2; ++i) {
            uint32_t lenL = (uint32_t)allPassBufferL[i].size();
            uint32_t lenR = (uint32_t)allPassBufferR[i].size();

            float apOutL = allPassBufferL[i][allPassWritePtr[i]];
            float apOutR = allPassBufferR[i][allPassWritePtrR[i]]; // Use right pointer

            // Standard All-pass equations (0.5 feedback gain)
            float apInputL = diffuseInL + apOutL * 0.5f;
            float apInputR = diffuseInR + apOutR * 0.5f;

            allPassBufferL[i][allPassWritePtr[i]] = apInputL;
            allPassBufferR[i][allPassWritePtrR[i]] = apInputR; // Use right pointer

            diffuseInL = -0.5f * apInputL + apOutL;
            diffuseInR = -0.5f * apInputR + apOutR;

            // Wrap using branch-predicted increments instead of slow modulo
            allPassWritePtr[i]++;
            if (allPassWritePtr[i] >= lenL) allPassWritePtr[i] = 0;

            allPassWritePtrR[i]++;
            if (allPassWritePtrR[i] >= lenR) allPassWritePtrR[i] = 0;
        }

    // Parallel Wet/Dry Reverb Mix
    outL = inL * (1.0f - mixNorm) + diffuseInL * mixNorm;
    outR = inR * (1.0f - mixNorm) + diffuseInR * mixNorm;
}

// ==========================================
// 4. DUAL-VOICE STEREO CHORUS (TORNADO)
// ==========================================
// Wet-only send chorus: slow rate, shallow delay modulation, no feedback,
// no amplitude autopan. Designed for the mono send bus in Audio_Engine.
void TornadoEffect::init(float sampleRate) {
    (void)sampleRate;
    maxDelaySamples = 2048;
    delayBufferL.assign(maxDelaySamples, 0.0f);
    delayBufferR.assign(maxDelaySamples, 0.0f);
    writePtr = 0;
    lfoPhase = 0.0f;
}

void TornadoEffect::process(float inL, float inR, float& outL, float& outR,
                            float rateNorm, float voiceNorm, float depthNorm, float mixNorm,
                            float sampleRate) {
    // Buffers are owned by EnsureFxRate()/init() — never allocate here.
    if (delayBufferL.empty() || delayBufferR.empty() || maxDelaySamples == 0) {
        outL = inL; outR = inR; return;
    }

    if (mixNorm <= 0.0f) {
        outL = inL; outR = inR; return;
    }

    constexpr float kTwoPi = 6.28318530718f;

    // Squared rate curve: more encoder travel at the slow end (0.05–1.2 Hz).
    float rateShaped = rateNorm * rateNorm;
    float lfoHz = 0.05f + rateShaped * 1.15f;
    lfoPhase += (kTwoPi * lfoHz) / sampleRate;
    if (lfoPhase >= kTwoPi) {
        lfoPhase -= kTwoPi;
    }

    // VOI: LFO phase offset + slight fixed delay skew between L/R voices.
    float phaseOffset = voiceNorm * (kTwoPi * 0.33333334f); // up to ~120 deg
    float lfoL = sinf(lfoPhase);
    float lfoR = sinf(lfoPhase + phaseOffset);

    // Fixed ~12 ms base; DEP modulates up to ~4.5 ms; VOI adds up to ~3 ms on R.
    constexpr float kBaseDelaySec = 0.012f;
    float modDepthSec = depthNorm * 0.0045f;
    float voiceOffsetSec = voiceNorm * 0.003f;

    float delaySecL = kBaseDelaySec + lfoL * modDepthSec;
    float delaySecR = kBaseDelaySec + voiceOffsetSec + lfoR * modDepthSec;

    // Keep taps inside the buffer with headroom for linear interpolation.
    float maxDelaySec = (float)(maxDelaySamples - 2) / sampleRate;
    if (delaySecL < 0.001f) delaySecL = 0.001f;
    if (delaySecR < 0.001f) delaySecR = 0.001f;
    if (delaySecL > maxDelaySec) delaySecL = maxDelaySec;
    if (delaySecR > maxDelaySec) delaySecR = maxDelaySec;

    float delaySamplesL = delaySecL * sampleRate;
    float delaySamplesR = delaySecR * sampleRate;

    float readPtrL = (float)writePtr - delaySamplesL;
    if (readPtrL < 0.0f) readPtrL += (float)maxDelaySamples;
    uint32_t rL0 = (uint32_t)readPtrL % maxDelaySamples;
    uint32_t rL1 = (rL0 + 1) % maxDelaySamples;
    float fracL = readPtrL - (float)((uint32_t)readPtrL);
    float wetL = delayBufferL[rL0] * (1.0f - fracL) + delayBufferL[rL1] * fracL;

    float readPtrR = (float)writePtr - delaySamplesR;
    if (readPtrR < 0.0f) readPtrR += (float)maxDelaySamples;
    uint32_t rR0 = (uint32_t)readPtrR % maxDelaySamples;
    uint32_t rR1 = (rR0 + 1) % maxDelaySamples;
    float fracR = readPtrR - (float)((uint32_t)readPtrR);
    float wetR = delayBufferR[rR0] * (1.0f - fracR) + delayBufferR[rR1] * fracR;

    // Mono send → both delay lines; no regeneration (feedback removed).
    float monoIn = 0.5f * (inL + inR);
    delayBufferL[writePtr] = monoIn;
    delayBufferR[writePtr] = monoIn;
    writePtr = (writePtr + 1) % maxDelaySamples;

    outL = inL * (1.0f - mixNorm) + wetL * mixNorm;
    outR = inR * (1.0f - mixNorm) + wetR * mixNorm;
}
