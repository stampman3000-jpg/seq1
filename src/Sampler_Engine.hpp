#pragma once
#include "Common.hpp"
#include <vector>

// Global budget limits to keep CPU load safe on Raspberry Pi
extern int g_globalActiveGrains;
constexpr int MAX_GLOBAL_GRAINS = 128;

// Representing a single active playing grain inside the granular engine
struct Grain {
    uint32_t startSample = 0;
    float currentOffset = 0.0f;     // CHANGED: From uint32_t to float to prevent pitch truncation
    uint32_t durationSamples = 0;
    uint32_t ageSamples = 0;        // Output time, independent of pitch/read offset
    uint32_t regionStart = 0;
    uint32_t regionEnd = 0;         // Exclusive; latched when the grain is spawned
    float regionInvLength = 0.0f;
    float playbackSpeed = 1.0f;
    bool active = false;
};

// Unified Voice designed for standard sample playback, slicing, and granular synthesis
struct SamplerVoice {
    // Pointer to the shared crunched sample buffer in memory
    const int16_t* sampleBuffer = nullptr;
    uint32_t sampleLengthSamples = 0;
    uint32_t cachedSpawnIntervalSamples = 500;
    // Standard / Slice Playback state
    float playheadPosition = 0.0f;
    bool active = false;

    // Smooth parameter states to eliminate transition clicks
    float smoothCutoff = -1.0f;
    float smoothVol = -1.0f;

    // Virtual Auto-Gate States
        uint32_t gateTimerSamples = 0;
        bool useGateTimer = false;
    
    // Running modulation offsets evaluated at block-rate
    float modCutoffOffset = 0.0f;
    float modResOffset = 0.0f;
    float modVolOffset = 0.0f;
    float modPitchOffset = 0.0f;
    float modMorphOffset = 0.0f; // Maps to grain position / slice selection offset (MORPH1 + SAMP_POS)
    float modFineOffset = 0.0f;  // Sampler fine2 cents LFO offset
    float modDecayOffset = 0.0f;
    float modSampStartOffset = 0.0f; // ADDED [1]
        float modGranSizeOffset = 0.0f;  // ADDED [1]
        float modGranDensOffset = 0.0f;  // ADDED [1]
        float modGranScatOffset = 0.0f;  // ADDED [1]

    // Voice-local thread-safe random seed state
    uint32_t randomSeed = 0x12345678;
    
    // Cached envelope increment rates and levels calculated at block rate
         float envAtkRate = 0.0f;
         float envDecCoeff = 1.0f; // New multiplier
         float envRelCoeff = 1.0f; // New multiplier
         float envSusLevel = 0.0f;

         float filterAtkRate = 0.0f;
         float filterDecCoeff = 1.0f; // New multiplier
         float filterRelCoeff = 1.0f; // New multiplier
         float filterSusLevel = 0.0f;
    
    // Envelope 1 (Volume Envelope matching Page 3)
    float envLevel = 0.0f;
    enum EnvStage { ENV_IDLE, ENV_ATTACK, ENV_DECAY, ENV_SUSTAIN, ENV_RELEASE } stage = ENV_IDLE;

    // Pitch Sweep Modulation States
    float pitchModFactor = 1.0f;
    float pitchDecayRate = 1.0f;

    // Standard Keyboard Pitch Tracking State
    float notePitchOffset = 0.0f;
    // Latched at trigger: >= 0 means slice mode, ignore note pitch, POS is in-slice start.
    int sliceIndex = -1;

    // Velocity Gain Scaling State
    float velocityScale = 1.0f;

    // Filter & Filter Envelope States
    SvfFilter filter;
    SvfFilter filter2; // Second 12 dB stage for opt-in 24 dB LP/HP
    float filterEnvLevel = 0.0f;
    enum FilterEnvStage { FLT_IDLE, FLT_ATTACK, FLT_DECAY, FLT_SUSTAIN, FLT_RELEASE } filterStage = FLT_IDLE;
    uint32_t filterUpdateCounter = 0;

    // Coarse/fine interval ratio, refreshed at block rate so ProcessStandard
    // is free of powf per sample.
    float pitchRatio = 1.0f;

    // Voice Origin Tracker (Isolates live play from sequencer gate choking)
    bool triggeredBySequencer = false;

    // Choke state variables
    bool choking = false;
    float chokeVolume = 1.0f;

    // Granular Engine State
    static constexpr int MAX_GRAINS = 16; // Pre-allocated pool to prevent real-time heap allocation
    Grain grainPool[MAX_GRAINS];
    uint32_t samplesSinceLastGrain = 0;
    int lastAlgorithm = -1; // Clear the bounded grain pool when leaving Grain

    // Interface Functions
    void Trigger(const int16_t* buffer, uint32_t length, float pitchCoarse, float pitchFine, int depth, int time, int velocity, bool isSeq = false, int noteLength = 0, int sliceIdx = -1);
    void Release();
    void Choke(); // Click-free fadeout Choke
    float Process(int trackIdx);

private:
    float ProcessStandard(const Track& trk, const StepParams& sp);
    float ProcessGranular(const Track& trk, const StepParams& sp);
    void SpawnGrain(const Track& trk, const StepParams& sp);
};

// Global polyphonic array of Sampler voices expanded to 4-voice polyphony
extern SamplerVoice g_samplerVoices[8][4];
extern int g_samplerVoiceIndex[8];

// Call only while audio is paused and before replacing or clearing the asset.
// Voices retain a pointer to the asset at trigger time, independently of the
// currently selected track/slot, so match the old buffer itself.
inline void InvalidateSamplerVoicesUsingBuffer(const int16_t* buffer) {
    if (!buffer) return;
    for (auto& trackVoices : g_samplerVoices) {
        for (SamplerVoice& voice : trackVoices) {
            if (voice.sampleBuffer != buffer) continue;
            for (const Grain& grain : voice.grainPool) {
                if (grain.active) --g_globalActiveGrains;
            }
            voice = SamplerVoice{};
        }
    }
}

// Public look-up helper for the diagnostics page
bool IsSamplerVoiceActive(int trackIdx, int voiceIdx);
