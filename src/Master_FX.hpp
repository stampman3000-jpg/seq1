#pragma once
#include "Common.hpp"
#include <vector>

// High-quality Stereo Delay with feedback and cross-channel Ping-Pong routing
struct StereoDelay {
    std::vector<float> bufferL;
    std::vector<float> bufferR;
    uint32_t writePtr = 0;
    uint32_t maxDelaySamples = 44100; // 1.0 second maximum delay

    void init(float sampleRate);
    void process(float inL, float inR, float& outL, float& outR, float timeNorm, float feedbackNorm, int pingPong, float mixNorm, float sampleRate);
};

// Parallel drum-punch bus: slow-attack compression + saturation on the SAT send.
// Detector HPF, threshold, ratio and wet makeup are cached when controls change.
struct GlueCompressor {
    float envelope = 0.0f;
    float detectorLp = 0.0f;

    float cachedDrive = -1.0f;
    float cachedSym = -1.0f;
    float cachedTight = -1.0f;
    float cachedSampleRate = 0.0f;

    float driveGain = 1.0f;
    float dcOffset = 0.0f;
    float threshold = 1.0f;
    float ratio = 1.0f;
    float makeup = 1.0f;
    float attackCoef = 0.0f;
    float releaseCoef = 0.0f;
    float hpfAlpha = 0.0f;
    bool compressOn = false;

    void process(float inL, float inR, float& outL, float& outR, float driveNorm, float symNorm, float tightNorm, float mixNorm, float sampleRate);
};

// Lightweight, lush Stereo Schroeder Reverb with prime-number comb diffusion
struct StereoReverb {
    // Pre-delay buffer
    std::vector<float> preDelayBufferL;
    std::vector<float> preDelayBufferR;
    uint32_t preDelayWritePtr = 0;

    // 4 Parallel Comb Filters per channel
    std::vector<float> combBufferL[4];
    std::vector<float> combBufferR[4];
    uint32_t combWritePtr[4] = {0};
    uint32_t combWritePtrR[4] = {0};
    uint32_t combLengths[4] = {1117, 1373, 1409, 1601}; // Prime sample spacing

    // 2 Cascaded All-Pass Filters per channel to diffuse reflections
    std::vector<float> allPassBufferL[2];
    std::vector<float> allPassBufferR[2];
    uint32_t allPassWritePtr[2] = {0};
    uint32_t allPassWritePtrR[2] = {0};
    uint32_t allPassLengths[2] = {223, 443};

    void init(float sampleRate);
    void process(float inL, float inR, float& outL, float& outR, float decayNorm, float sizeNorm, float predelayNorm, float mixNorm, float sampleRate);
};

// Restrained dual-voice stereo chorus (Tornado send).
// Params: rateNorm, voiceNorm (stereo spread), depthNorm, mixNorm.
struct TornadoEffect {
    float lfoPhase = 0.0f;
    std::vector<float> delayBufferL;
    std::vector<float> delayBufferR;
    uint32_t writePtr = 0;
    uint32_t maxDelaySamples = 2048;

    void init(float sampleRate);
    void process(float inL, float inR, float& outL, float& outR,
                 float rateNorm, float voiceNorm, float depthNorm, float mixNorm,
                 float sampleRate);
};

extern StereoDelay g_masterDelay;
extern GlueCompressor g_masterCompressor;
extern StereoReverb g_masterReverb;
extern TornadoEffect g_masterTornado;
