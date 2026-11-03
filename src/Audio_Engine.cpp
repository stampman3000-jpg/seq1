#include "Audio_Engine.hpp"
#include "Sampler_Engine.hpp"
#include "Master_FX.hpp"
#include "Common.hpp"
#include "Globals.hpp"
#include "Chaos.hpp"
#include "Prism_Engine.hpp"
#include "Track_Insert_FX.hpp"
#include "Latex_Engine.hpp"
#include "FMPlus_Player.hpp"
#include "FMPlus_Tables.hpp"
#include <algorithm>
#include <cmath>
#include <chrono>
#include <filesystem>
#include <cstdlib> // std::abs, rand
#include <vector>
#include <string>
#include <cstring>
#include <cstdio>
#include <atomic>
#if defined(__SSE2__) || defined(_M_X64)
#include <pmmintrin.h>
#endif

// Denormals are the numbers that appear when a feedback tail decays past the
// smallest normal float. Nothing here ever fully reaches zero on its own, so
// the reverb, delay and tape buffers all settle into that range and stay
// there, and on some CPUs every operation on one costs orders of magnitude
// more than on a normal float. Flushing them to zero is inaudible.
// The mode is a per-thread register setting, so it has to be armed from inside
// the audio thread rather than at startup.
static inline void EnableFlushToZero() {
    static thread_local bool s_armed = false;
    if (s_armed) return;
    s_armed = true;
#if defined(__SSE2__) || defined(_M_X64)
    _mm_setcsr(_mm_getcsr() | 0x8040u); // FTZ | DAZ
#elif defined(__aarch64__)
    uint64_t fpcr;
    __asm__ __volatile__("mrs %0, fpcr" : "=r"(fpcr));
    __asm__ __volatile__("msr fpcr, %0" : : "r"(fpcr | (1ULL << 24))); // FZ
#elif defined(__arm__)
    uint32_t fpscr;
    __asm__ __volatile__("vmrs %0, fpscr" : "=r"(fpscr));
    __asm__ __volatile__("vmsr fpscr, %0" : : "r"(fpscr | (1u << 24))); // FZ
#endif
}

#define MINIAUDIO_IMPLEMENTATION
#include "../miniaudio.h"

// Real-time Audio Device state
static ma_device g_audioDevice;
static ma_context g_maContext;
static bool g_audioInitialized = false;
static bool g_maContextInit = false;
// Remember attempted requests even when opening fails. Failure must not turn
// the 60 Hz UI poll into a blocking audio-device retry loop.
static bool g_audioRequestApplied = false;
static bool g_audioRequestedDuplex = false;
static int g_audioRequestedCapture = -1;
static int g_audioRequestedListCount = -1;

struct UsbCaptureDev {
    ma_device_id id;
    std::string name;
};
static std::vector<UsbCaptureDev> g_usbCaptures;
static int g_usbCaptureIndex = 0;       // last successfully opened capture
static int g_usbCaptureRequested = 0;   // UI-thread pending SRC
static bool g_usbDuplexActive = false;  // current device is duplex
static bool g_usbCaptureLive = false;   // duplex opened with a real capture device
static EngineType g_usbPreviousEngine = ENGINE_SYNTH;
static int g_usbPreviousAlgo = ALGO_PARALLEL;
static ma_uint32 g_audioPeriodFrames = 256;

double g_sampleRate = 48000.0;
static FMPlus::Tables g_fmPlusTables;
static FMPlus::ResamplerKernel g_fmPlusKernel;
static bool g_fmPlusTablesReady = false;
bool FMPlusTablesReady() { return g_fmPlusTablesReady; }

// --- MASTER PERFORMANCE FX DSP STATES ---
#define STUTTER_BUF_SIZE 176400 // 4 seconds of stereo buffer at 44.1kHz
static float g_stutterBufferL[STUTTER_BUF_SIZE] = { 0.0f };
static float g_stutterBufferR[STUTTER_BUF_SIZE] = { 0.0f };
static uint32_t g_stutterWritePtr = 0;

static bool g_lastStutterActive = false;
static int g_lastStutterKey = -1;
static uint32_t g_stutterCapturePtr = 0;
static float g_stutterPlayhead = 0.0f;

static SvfFilter g_masterPerfFilterL;
static SvfFilter g_masterPerfFilterR;

// Stutter rhythmic subdivisions mapping to divFactors
static const float stutterDivFactors[8] = {
    1.0f,       // 1/1 beat
    0.5f,       // 1/2 beat
    0.25f,      // 1/4 beat
    0.125f,     // 1/8 beat
    0.166667f,  // 1/12 beat (eighth triplet)
    0.0625f,    // 1/16 beat
    0.083333f,  // 1/24 beat (sixteenth triplet)
    0.03125f    // 1/32 beat
};

// Global thread-safe modulated output buffer populated at block rate
float g_globalLFOValues[8][2] = { 0.0f };

// Fast, thread-safe, lock-free LCG pseudo-random number generator
static uint32_t FastRand(uint32_t& seed) {
    seed = seed * 1664525u + 1013904223u;
    return seed;
}

static float FastRandFloat(uint32_t& seed) {
    return (float)FastRand(seed) / 4294967295.0f;
}

// Fast, inline parameter-lock resolver
static inline int GetParam(int stepVal, int trackVal) {
    return (stepVal == -1) ? trackVal : stepVal;
}

static int SamplerSliceForNote(int trackIdx, int midiNote, const StepParams* sp) {
    const Track& trk = tracks[trackIdx];
    int algo = sp ? SanitizeAlgorithm(ENGINE_SAMPLER, GetParam(sp->algorithm, trk.algorithm))
                 : SanitizeAlgorithm(ENGINE_SAMPLER, trk.algorithm);
    int sdiv = sp ? GetParam(sp->sliceDivisions, trk.sliceDivisions) : trk.sliceDivisions;
    if (trk.engineType == ENGINE_SAMPLER && algo == ALGO_SAMPLE && sdiv > 1)
        return SliceIndexFromMidi(midiNote, sdiv);
    return -1;
}

// Track-8 USB: always-on mixer channel. Envelope is stuck at 1; gated notes later.
static SvfFilter g_usbFilter;
static float g_usbSmoothCutoff = -1.0f;
static float g_usbSmoothVol = -1.0f;
static int g_usbFilterCounter = 0;
static float g_usbModCutoff = 0.0f;
static float g_usbModRes = 0.0f;
static float g_usbModVol = 0.0f;

static void ResetUsbFilter() {
    g_usbFilter.reset();
    g_usbSmoothCutoff = -1.0f;
    g_usbSmoothVol = -1.0f;
    g_usbFilterCounter = 0;
}

static float UsbProcess(int trackIdx, float inL, float inR) {
    Track& trk = tracks[trackIdx];
    int currentStepIdx = (trk.localTick / 6) % trk.stepLength;
    if (currentStepIdx < 0) currentStepIdx = 0;
    const StepParams& sp = trk.steps[currentStepIdx].params;

    g_usbFilterCounter++;
    if (g_usbFilterCounter >= 64) {
        g_usbFilterCounter = 0;
        g_usbModCutoff = 0.0f;
        g_usbModRes = 0.0f;
        g_usbModVol = 0.0f;
        for (int srcTrkIdx = 0; srcTrkIdx < 8; ++srcTrkIdx) {
            const Track& srcTrk = tracks[srcTrkIdx];
            for (int s = 0; s < 3; ++s) {
                const ModSlot& m1 = srcTrk.lfo1Slots[s];
                if (m1.destType == 1 && m1.destTrack == trackIdx) {
                    float modVal = g_globalLFOValues[srcTrkIdx][0] * (m1.depth / 99.0f);
                    if (m1.destParam == DEST_CUTOFF)         g_usbModCutoff += modVal * 99.0f;
                    else if (m1.destParam == DEST_RESONANCE) g_usbModRes += modVal * 99.0f;
                    else if (m1.destParam == DEST_VOLUME)    g_usbModVol += modVal * 99.0f;
                }
                const ModSlot& m2 = srcTrk.lfo2Slots[s];
                if (m2.destType == 1 && m2.destTrack == trackIdx) {
                    float modVal = g_globalLFOValues[srcTrkIdx][1] * (m2.depth / 99.0f);
                    if (m2.destParam == DEST_CUTOFF)         g_usbModCutoff += modVal * 99.0f;
                    else if (m2.destParam == DEST_RESONANCE) g_usbModRes += modVal * 99.0f;
                    else if (m2.destParam == DEST_VOLUME)    g_usbModVol += modVal * 99.0f;
                }
            }
        }

        float targetCutoff = std::clamp(GetParam(sp.filterCutoff, trk.filterCutoff) + g_usbModCutoff, 0.0f, 99.0f);
        if (g_usbSmoothCutoff < 0.0f) g_usbSmoothCutoff = targetCutoff;
        else g_usbSmoothCutoff += (targetCutoff - g_usbSmoothCutoff) * 0.25f; // block-rate slew

        float normCut = std::clamp(g_usbSmoothCutoff / 99.0f, 0.0f, 1.0f);
        float finalCutoffHz = 15.0f + (normCut * normCut * normCut * normCut) * 15985.0f;
        float resNorm = std::clamp(GetParam(sp.filterResonance, trk.filterResonance) + g_usbModRes, 0.0f, 99.0f) / 99.0f;
        g_usbFilter.calculateCoefficients(finalCutoffHz, resNorm, (float)g_sampleRate);
    }

    float mono = 0.5f * (inL + inR);
    int fType = GetParam(sp.filterType, trk.filterType);
    float filtered = g_usbFilter.process(mono, fType);

    float rawVol = std::clamp(GetParam(sp.masterVolume, trk.masterVolume) + g_usbModVol, 0.0f, 99.0f);
    float targetVol = VolumeCurve(rawVol);
    if (g_usbSmoothVol < 0.0f) g_usbSmoothVol = targetVol;
    else g_usbSmoothVol += (targetVol - g_usbSmoothVol) * 0.005f;

    return filtered * g_usbSmoothVol;
}
// Block-rate Global LFO phase generator engine
static void UpdateGlobalLFOs(ma_uint32 chunkSize) {
    static uint32_t lfoRandSeed = 0x87654321u;
    static int lastStepIdx[8] = {-1, -1, -1, -1, -1, -1, -1, -1};

    for (int t = 0; t < 8; ++t) {
        Track& trk = tracks[t];
        if (trk.muted) {
            g_globalLFOValues[t][0] = 0.0f;
            g_globalLFOValues[t][1] = 0.0f;
            continue;
        }

        // Resolve LFO locks from this track's local playing step (not selected-track playhead)
        int stepIdx = (trk.localTick / 6) % trk.stepLength;
        if (stepIdx < 0) stepIdx = 0;
        const StepParams& sp = trk.steps[stepIdx].params;

        int lfo1Speed = GetParam(sp.lfo1Speed, trk.lfo1Speed);
        int lfo1Wave  = GetParam(sp.lfo1Wave,  trk.lfo1Wave);
        int lfo1Depth = GetParam(sp.lfo1Depth, trk.lfo1Depth);
        int lfo1Trig  = GetParam(sp.lfo1Trigger, trk.lfo1Trigger);
        // int lfo1Sync = GetParam(sp.lfo1Sync, trk.lfo1Sync); // reserved: no DSP yet (track-level also unused)

        int lfo2Speed = GetParam(sp.lfo2Speed, trk.lfo2Speed);
        int lfo2Wave  = GetParam(sp.lfo2Wave,  trk.lfo2Wave);
        int lfo2Depth = GetParam(sp.lfo2Depth, trk.lfo2Depth);
        int lfo2Trig  = GetParam(sp.lfo2Trigger, trk.lfo2Trigger);

        // TRG: re-arm phase when the track advances to a new step
        if (stepIdx != lastStepIdx[t]) {
            if (lfo1Trig) trk.lfo1Phase = 0.0f;
            if (lfo2Trig) trk.lfo2Phase = 0.0f;
            lastStepIdx[t] = stepIdx;
        }

        // --- 1. EVALUATE LFO 1 ---
        {
            float normSpeed = lfo1Speed / 99.0f;
            float lfoHz = 0.05f * powf(400.0f, normSpeed); // Exponential mapping: 0.05Hz to 20Hz
            float phaseInc = (2.0f * 3.14159265f * lfoHz * (float)chunkSize) / (float)g_sampleRate;

            trk.lfo1Phase += phaseInc;
            bool wrapped = false;
            if (trk.lfo1Phase >= 2.0f * 3.14159265f) {
                trk.lfo1Phase -= 2.0f * 3.14159265f;
                wrapped = true;
            }

            float val = 0.0f;
            if (lfo1Wave == 0) { // Sine
                val = sinf(trk.lfo1Phase);
            } else if (lfo1Wave == 1) { // Triangle
                float norm = trk.lfo1Phase / (2.0f * 3.14159265f);
                val = (norm < 0.25f) ? (norm * 4.0f) : ((norm < 0.75f) ? (2.0f - (norm * 4.0f)) : ((norm * 4.0f) - 4.0f));
            } else if (lfo1Wave == 2) { // Saw
                float norm = trk.lfo1Phase / (2.0f * 3.14159265f);
                val = 1.0f - (norm * 2.0f);
            } else if (lfo1Wave == 3) { // Square
                float norm = trk.lfo1Phase / (2.0f * 3.14159265f);
                val = (norm < 0.5f) ? 1.0f : -1.0f;
            } else if (lfo1Wave == 4) { // Sample & Hold
                                            if (wrapped || trk.lfo1LastVal == 0.0f) {
                                                trk.lfo1LastVal = FastRandFloat(lfoRandSeed) * 2.0f - 1.0f;
                                            }
                                            val = trk.lfo1LastVal;
            } else { // SEQ: Track Note Pitch Sequencer Follower [1]
                const Step& step = trk.steps[stepIdx];
                
                if (step.note >= 0) { // Read the integer sentinel directly (-1 means empty)
                    int midiVal = step.note; // Read direct integer (No NoteToMidi lookup!)
                    // Scale pitch symmetrically around C4 (MIDI 60) over a 2-octave range
                    val = (float)(midiVal - 60) / 24.0f;
                    val = std::clamp(val, -1.0f, 1.0f);
                } else {
                    val = 0.0f;
                }
            }
            // Scale and output value relative to depth
            g_globalLFOValues[t][0] = val * (lfo1Depth / 99.0f);
        }

        // --- 2. EVALUATE LFO 2 ---
        {
            float normSpeed = lfo2Speed / 99.0f;
            float lfoHz = 0.05f * powf(400.0f, normSpeed); // Exponential mapping: 0.05Hz to 20Hz
            float phaseInc = (2.0f * 3.14159265f * lfoHz * (float)chunkSize) / (float)g_sampleRate;

            trk.lfo2Phase += phaseInc;
            bool wrapped = false;
            if (trk.lfo2Phase >= 2.0f * 3.14159265f) {
                trk.lfo2Phase -= 2.0f * 3.14159265f;
                wrapped = true;
            }

            float val = 0.0f;
            if (lfo2Wave == 0) { // Sine
                val = sinf(trk.lfo2Phase);
            } else if (lfo2Wave == 1) { // Triangle
                float norm = trk.lfo2Phase / (2.0f * 3.14159265f);
                val = (norm < 0.25f) ? (norm * 4.0f) : ((norm < 0.75f) ? (2.0f - (norm * 4.0f)) : ((norm * 4.0f) - 4.0f));
            } else if (lfo2Wave == 2) { // Saw
                float norm = trk.lfo2Phase / (2.0f * 3.14159265f);
                val = 1.0f - (norm * 2.0f);
            } else if (lfo2Wave == 3) { // Square
                float norm = trk.lfo2Phase / (2.0f * 3.14159265f);
                val = (norm < 0.5f) ? 1.0f : -1.0f;
            } else if (lfo2Wave == 4) { // Sample & Hold
                                            if (wrapped || trk.lfo2LastVal == 0.0f) {
                                                trk.lfo2LastVal = FastRandFloat(lfoRandSeed) * 2.0f - 1.0f;
                                            }
                                            val = trk.lfo2LastVal;
            } else { // SEQ: Track Note Pitch Sequencer Follower [1]
                const Step& step = trk.steps[stepIdx];
                
                if (step.note >= 0) { // Read the integer sentinel directly (-1 means empty)
                    int midiVal = step.note; // Read direct integer (No NoteToMidi lookup!)
                    val = (float)(midiVal - 60) / 24.0f;
                    val = std::clamp(val, -1.0f, 1.0f);
                } else {
                    val = 0.0f;
                }
            }
            // Scale and output value relative to depth
            g_globalLFOValues[t][1] = val * (lfo2Depth / 99.0f);
        }
    }
}
// Maps linear 0..99 volume parameters to a cubic gain curve
static inline float MapVolumeToGain(float volVal) {
    if (volVal <= 0.01f) return 0.0f;
    float norm = volVal / 99.0f;
    return norm * norm * norm; // Cubic curve mimics decibel projection
}

// Converts a 0..99 value to an exponential time duration in seconds.
// 1ms..15s, exponent 1.5: snappy 0-40 for perc, usable mid, pads from ~80 up
static float GetEnvTime(float val) {
    float norm = std::clamp(val, 0.0f, 99.0f) / 99.0f;
    return 0.0010f * powf(15000.0f, powf(norm, 1.5f));
}

// Perc uses the same 0..99 knobs on a drum-sized curve: about 3 ms at 20,
// 65 ms at 65 and 600 ms at 99 (times to -60 dB for decay/release).
static float GetPercEnvTime(float val) {
    float norm = std::clamp(val, 0.0f, 99.0f) / 99.0f;
    return 0.0005f * powf(1200.0f, powf(norm, 0.9f));
}

// Cubic soft-clipper shaper to create warm, sweltering saturated waveforms
static float ApplySaturation(float input, float drive) {
    float driven = input * drive;
    if (driven > 1.0f)  driven = 1.0f;
    if (driven < -1.0f) driven = -1.0f;
    return driven - (driven * driven * driven) / 3.0f;
}
// --- PERCEPTUAL VOLUME LOOKUP TABLE (LUT) ---
constexpr int kVolCurveSize = 128;
float g_volCurveLUT[kVolCurveSize]; // Shared global array

// Populate the exponential dB fader curve once at startup
constexpr int kSineLutSize = 2048;
static float g_sineLUT[kSineLutSize + 1];

static void InitSineLut() {
    for (int i = 0; i <= kSineLutSize; ++i)
        g_sineLUT[i] = sinf((float)i * 6.2831853f / (float)kSineLutSize);
}

static inline float FastSine(float normPhase) {
    float x = normPhase * (float)kSineLutSize;
    int i = (int)x;
    float frac = x - (float)i;
    return g_sineLUT[i] + frac * (g_sineLUT[i + 1] - g_sineLUT[i]);
}

TrackVoiceMod g_trackVoiceMod[8];

static void AccumulateTrackVoiceMods() {
    for (int t = 0; t < 8; ++t)
        g_trackVoiceMod[t] = TrackVoiceMod{};

    for (int src = 0; src < 8; ++src) {
        const Track& srcTrk = tracks[src];
        for (int s = 0; s < 3; ++s) {
            const ModSlot* slots[2] = { &srcTrk.lfo1Slots[s], &srcTrk.lfo2Slots[s] };
            const float lfoVal[2] = { g_globalLFOValues[src][0], g_globalLFOValues[src][1] };
            for (int L = 0; L < 2; ++L) {
                const ModSlot& m = *slots[L];
                if (m.destType != 1) continue;
                if (m.destTrack < 0 || m.destTrack > 7) continue;
                TrackVoiceMod& d = g_trackVoiceMod[m.destTrack];
                float modVal = lfoVal[L] * (m.depth / 99.0f);
                float scaled99 = modVal * 99.0f;
                if (m.destParam >= DEST_FMPLUS_1 && m.destParam <= DEST_FMPLUS_8) {
                    d.fmPlus[m.destParam - DEST_FMPLUS_1] += modVal * 127.0f;
                    continue;
                }
                switch (m.destParam) {
                    case DEST_CUTOFF:     d.cutoff += scaled99; break;
                    case DEST_RESONANCE:  d.res += scaled99; break;
                    case DEST_VOLUME:     d.vol += scaled99; break;
                    case DEST_MORPH1:     d.morph1 += scaled99; break;
                    case DEST_MORPH2:     d.morph2 += scaled99; break;
                    case DEST_PITCH:      d.pitch += modVal * 12.0f; break;
                    case DEST_DECAY:      d.decay += scaled99; break;
                    case DEST_VOLUME2:    d.vol2 += scaled99; break;
                    case DEST_FINE1:      d.fine1 += scaled99; break;
                    case DEST_FINE2:      d.fine2 += scaled99; break;
                    case DEST_ENGINE_SHAPE:  d.engineShape += scaled99; break;
                    case DEST_ENGINE_MOTION:
                        d.engineMotion += scaled99;
                        if (m.depth != 0) d.engineMotionActive = true;
                        break;
                    case DEST_SAMP_POS:   d.morph1 += scaled99; break;
                    case DEST_SAMP_START: d.sampStart += scaled99; break;
                    case DEST_GRAN_SIZE:  d.granSize += scaled99; break;
                    case DEST_GRAN_DENS:  d.granDens += scaled99; break;
                    case DEST_GRAN_SCAT:  d.granScat += scaled99; break;
                    default: break;
                }
            }
        }
    }
}

void InitVolumeCurve() {
    constexpr float kMinDb = -40.0f; // Lower to -50.0f or -60.0f for more attenuation
    for (int i = 0; i < kVolCurveSize; ++i) {
        float norm = (float)i / (kVolCurveSize - 1);
        float db = kMinDb * (1.0f - norm);
        g_volCurveLUT[i] = powf(10.0f, db / 20.0f);
    }
}

// Cheap, sample-rate safe lookup with linear interpolation
float VolumeCurve(float value0to99) {
    if (value0to99 <= 0.0f) return 0.0f; // Hard zero at fader 0 prevents bleed
    
    float norm = std::clamp(value0to99, 0.0f, 99.0f) / 99.0f;
    float pos = norm * (kVolCurveSize - 1);
    int idx = (int)pos;
    float frac = pos - (float)idx;
    int idxNext = std::min(idx + 1, kVolCurveSize - 1);
    
    return g_volCurveLUT[idx] + frac * (g_volCurveLUT[idxNext] - g_volCurveLUT[idx]);
}
struct SynthVoice {
    FMPlus::Player fmPlus;
    float fmPlusDrive = 0.0f;
    bool choking = false;
    float chokeVolume = 1.0f;
    
    float phase1 = 0.0f;
    float phase2 = 0.0f;
    
    float baseFreq = 0.0f;
    float currentFreq = 0.0f;
    bool active = false;

    // Smooth parameter states to eliminate transition clicks
    float smoothCutoff = -1.0f;
    float smoothMorph1 = -1.0f;
    float smoothMorph2 = -1.0f;
    float smoothVol1 = -1.0f;
    float smoothVol1Raw = -1.0f; // Track-normalized 0..1 for drive coupling
    float smoothVol2 = -1.0f;

    // Virtual Auto-Gate States
    uint32_t gateTimerSamples = 0;
    bool useGateTimer = false;
    
    // Voice-local thread-safe random seed state
    uint32_t randomSeed = 0x12345678u;
    // Warm Analog Emulation States
    float osc1Drift = 0.0f;
    float osc2Drift = 0.0f;
    float osc1LPState = 0.0f;
    float osc2LPState = 0.0f;

    // Running modulation offsets evaluated at block-rate
    float modCutoffOffset = 0.0f;
    float modResOffset = 0.0f;
    float modVol1Offset = 0.0f;
    float modVol2Offset = 0.0f;
    float modMorph1Offset = 0.0f;
    float modMorph2Offset = 0.0f;
    float modPitchOffset = 0.0f;
    float modDecayOffset = 0.0f;
    float modFine1Offset = 0.0f;
    float modFine2Offset = 0.0f;
    float modEngineShapeOffset = 0.0f;
    float modEngineMotionOffset = 0.0f;
    bool modEngineMotionActive = false;

    // Pitch Sweep Modulation States
    float pitchModFactor = 1.0f;
    float pitchDecayRate = 1.0f;

    // Velocity Gain Scaling State
    float velocityScale = 1.0f;

    // Noise Generator AHD Envelope States
    float noiseEnvLevel = 0.0f;
    enum NoiseEnvStage { NOISE_IDLE, NOISE_ATTACK, NOISE_HOLD, NOISE_DECAY } noiseStage = NOISE_IDLE;
    uint32_t noiseHoldCounter = 0;

    // --- Filter & Filter Envelope States ---
    SvfFilter filter;
    SvfFilter filter2; // Second 12 dB stage for opt-in 24 dB LP/HP
    float filterEnvLevel = 0.0f;
    enum FilterEnvStage { FLT_IDLE, FLT_ATTACK, FLT_DECAY, FLT_SUSTAIN, FLT_RELEASE } filterStage = FLT_IDLE;
    uint32_t filterUpdateCounter = 0;

    // Coarse/fine interval ratios, refreshed with the rest of the block-rate
    // parameters so the per-sample path is free of powf.
    float pitchRatio1 = 1.0f;
    float pitchRatio2 = 1.0f;
    // Keyboard tracking error for analog drift; baseFreq only changes on
    // trigger, so this is exact at block rate and free per sample.
    float trackingOctaves = 0.0f;

    // Voice Origin Tracker (Isolates live play from sequencer gate choking)
    bool triggeredBySequencer = false;

    // Feedback buffer for Operator 2 (Modulator self-feedback)
    float lastModOutput = 0.0f;
    float modFbHpState = 0.0f; // One-pole DC block on FM feedback

    // Perc-only extension: independent inharmonic partial, cross-feedback and
    // fold DC state. Fixed voice-local storage; other algorithms never read it.
    float percMetalPhase = 0.0f;
    float percBodyHistory = 0.0f;
    float percFoldDc = 0.0f;
    float percEdge = -1.0f;

    // RUNG-only clocked logic. The independent seed does not consume draws
    // from randomSeed, which protects the sound of all existing algorithms.
    uint8_t rungBits = 0x96u;
    uint32_t rungSeed = 0x6d2b79f5u;
    float rungDac = 0.0f;
    float rungFeedback = -1.0f;
    float rungMemory = -1.0f;
    float rungLogicDc = 0.0f;
    float rungParamSlew = 0.004f;
    float rungDacSlew = 0.012f;
    float rungDcSlew = 0.001f;

    // PRISM-only dezipper. Wave and bank share the existing morph slews.
    float prismWarp = -1.0f;
    float prismTravel = 2.0f;
    float prismGrit = -1.0f;
    float prismDc = 0.0f;

    // LATEX borrows combBuf while selected; no other algorithm reads this.
    Latex::State latex;

    // One pitch-tracked comb, the Digitone Comb+ topology:
    // y[n] = exciter + FDBK * lowpass(y[n - D]). Up to 1.36 s at 48 kHz.
    static constexpr int kCombDelayMax = 65536;
    float combBuf[kCombDelayMax] = {};
    bool combBufferDirty = false;
    int combWrite = 0;
    float combLpState = 0.0f;
    float combDc = 0.0f;
    float combApState = 0.0f; // 1st-order Thiran fractional-delay state
    int combDelayInt = 2;
    float combThiranA = 0.0f;
    float combExciteLp = 0.0f;
    float combExciteLp2 = 0.0f;  // 2nd pole of pre-comb LP (warmth)
    float combExciteHp = 0.0f;
    float combExciteLpCoeff = 0.2f; // live coeff = lerp(floor, peak) * hammerFiltEnv
    float combExciteLpFloor = 0.05f;
    float combExciteLpPeak = 0.2f;
    float combExciteHpCoeff = 0.01f;
    float combLoopLpCoeff = 0.25f;
    int combExciteCoeffCounter = 64;
    int combSrrHoldLen = 1;
    float combExciteGain = 1.0f;
    float combFb = 0.9f;
    float combHammerFiltEnv = 0.0f;  // 1→0 brightness sweep on the hammer LP
    float combHammerFiltDec = 1.0f;  // per-sample multiply, from bottom DEC
    float combDptAmt = 0.0f;         // cached DPT 0..1 (sweep depth + thump weight)
    float combThumpEnv = 0.0f;       // short felt-thump envelope
    float combThumpDec = 1.0f;
    float combThumpLp = 0.0f;        // dark LP on the thump
    float combThumpLpCoeff = 0.02f;
    float srrHold = 0.0f;
    int srrCount = 0;

    void ResetComb() {
        // Most engines never write this buffer. Avoid clearing 256 KiB at
        // every fresh note for those voices, while retaining the same reset
        // semantics for String/LATEX and engine switches.
        if (combBufferDirty) {
            memset(combBuf, 0, sizeof(combBuf));
            combBufferDirty = false;
        }
        latex.Reset();
        combWrite = 0;
        combLpState = 0.0f;
        combDc = 0.0f;
        combApState = 0.0f;
        combDelayInt = 2;
        combThiranA = 0.0f;
        combExciteLp = 0.0f;
        combExciteLp2 = 0.0f;
        combExciteHp = 0.0f;
        combExciteCoeffCounter = 64;
        combSrrHoldLen = 1;
        combExciteGain = 1.0f;
        combFb = 0.9f;
        combHammerFiltEnv = 0.0f;
        combHammerFiltDec = 1.0f;
        combDptAmt = 0.0f;
        combThumpEnv = 0.0f;
        combThumpDec = 1.0f;
        combThumpLp = 0.0f;
        srrHold = 0.0f;
        srrCount = 0;
    }
    
    // Envelope 1 (Carrier / Osc 1)
    float envLevel1 = 0.0f;
    enum EnvStage1 { ENV1_IDLE, ENV1_ATTACK, ENV1_DECAY, ENV1_SUSTAIN, ENV1_RELEASE } stage1 = ENV1_IDLE;

    // Envelope 2 (Modulator / Osc 2)
    float envLevel2 = 0.0f;
    enum EnvStage2 { ENV2_IDLE, ENV2_ATTACK, ENV2_DECAY, ENV2_SUSTAIN, ENV2_RELEASE } stage2 = ENV2_IDLE;
    
    // Cached envelope increment rates and levels calculated at block rate
    float envAtkRate1 = 0.0f;
    float envDecCoeff1 = 1.0f;
    float envRelCoeff1 = 1.0f;
    float envSusLevel1 = 0.0f;

    float envAtkRate2 = 0.0f;
    float envDecCoeff2 = 1.0f;
    float envRelCoeff2 = 1.0f;
    float envSusLevel2 = 0.0f;

    float noiseAtkRate = 0.0f;
    float noiseDecRate = 0.0f;
    uint32_t noiseHoldSamples = 0;

    float filterAtkRate = 0.0f;
    float filterDecCoeff = 1.0f;
    float filterRelCoeff = 1.0f;
    float filterSusLevel = 0.0f;
    
    void Choke() {
        choking = true;
        chokeVolume = 1.0f;
    }
    
    void Trigger(float targetFreq, int depth, int time, int velocity, bool isSeq = false, int noteLength = 0, int glideTimeVal = 0, bool percPitchSweep = false) {
            // --- FIXED ACID LEGATO GLIDE CHECK ---
            // A note is only legato if the voice is active AND currently making sound (not idle/silent)
            bool isLegato = active && (stage1 != ENV1_IDLE) && (glideTimeVal > 0);

            if (isLegato) {
                baseFreq = targetFreq; // Set the new pitch destination
                choking = false;      // Cancel any voice choking
                chokeVolume = 1.0f;   // Reset choke gain to full
                
                // Re-trigger velocity scaling and auto-gate timers for the new note
                velocityScale = (velocity == 1) ? 0.33f : ((velocity == 2) ? 0.66f : 1.0f);

                if (isSeq) {
                    double tickLengthSeconds = 2.5 / tempo;
                    uint32_t samplesPerTick = (uint32_t)(tickLengthSeconds * g_sampleRate);
                    uint32_t samplesPerStep = samplesPerTick * 6;
                    
                    float holdStepsCount = (noteLength == 0) ? 0.85f : ((float)noteLength - 0.15f);
                    gateTimerSamples = (uint32_t)(samplesPerStep * holdStepsCount);
                    useGateTimer = true;
                }
                return; // Exit early to prevent envelope re-triggering!
            }

            // --- NORMAL DETACHED TRIGGER ---
            fmPlus.trigger();
            // Retriggering a voice that is still sounding must not slam its
            // state to zero. Every zeroed variable below is a step change in
            // the output, and ratchets and voice stealing hit this path
            // constantly, so the clicks pile up into a continuous crunch.
            // Re-enter attack from wherever the envelope already is instead.
            bool wasSounding = active && (stage1 != ENV1_IDLE);

            if (stage1 == ENV1_IDLE || !active) {
                currentFreq = targetFreq; // Start glide from target pitch if triggering from silence
            }
            baseFreq = targetFreq;
            active = true;
            stage1 = ENV1_ATTACK;
            stage2 = ENV2_ATTACK;
            if (!wasSounding) {
                fmPlusDrive = 0.0f;
                lastModOutput = 0.0f; // Flush feedback buffer on note trigger
                percMetalPhase = 0.0f;
                percBodyHistory = 0.0f;
                percFoldDc = 0.0f;
                percEdge = -1.0f;
                rungBits = 0x96u;
                rungSeed = 0x6d2b79f5u;
                rungDac = 0.0f;
                rungFeedback = -1.0f;
                rungMemory = -1.0f;
                rungLogicDc = 0.0f;
                prismWarp = -1.0f;
                prismTravel = 2.0f;
                prismGrit = -1.0f;
                prismDc = 0.0f;
                envLevel1 = 0.0f;
                envLevel2 = 0.0f;
            }
            choking = false;     // Reset choke flags so note plays cleanly
            chokeVolume = 1.0f;

        // Map velocity steps (1..3) to linear scaling (0.33 to 1.0)
        velocityScale = (velocity == 1) ? 0.33f : ((velocity == 2) ? 0.66f : 1.0f);

        // Store voice trigger origin
        triggeredBySequencer = isSeq;

        // Initialize the pitch drop once per trigger. Perc keeps the same PD
        // depth (up to four octaves) but maps PT to a drum range: 3..300 ms.
        if (depth > 0) {
            float semitones = (depth / 99.0f) * 48.0f; // Clamps to up to +4 octaves
            pitchModFactor = powf(2.0f, semitones / 12.0f);
            
            // Ordinary synth voices retain the existing 1 ms..1.5 s sweep.
            float timeNorm = percPitchSweep
                ? (std::clamp(time, 0, 99) / 99.0f)
                : (time / 99.0f);
            float durationSec = percPitchSweep
                ? (0.003f + timeNorm * timeNorm * 0.297f)
                : (0.001f + timeNorm * 1.5f);
            pitchDecayRate = expf(-6.9078f / (g_sampleRate * durationSec)); // Standard 60dB decay coefficient
        } else {
            pitchModFactor = 1.0f;
            pitchDecayRate = 1.0f;
        }

        // Initialize Noise Generator AHD Envelope
        noiseStage = NOISE_ATTACK;
        noiseHoldCounter = 0;
        if (!wasSounding) noiseEnvLevel = 0.0f;

        // Initialize Filter State and Envelope
        filterStage = FLT_ATTACK;
        filterEnvLevel = 0.0f;
        filterUpdateCounter = 9999; // Force instant coefficient calculation
        // s1 and s2 hold the filter's stored energy. Clearing them on a voice
        // that is still ringing is the loudest click of the lot, especially
        // with resonance up.
        if (!wasSounding) {
            filter.reset();
            filter2.reset();
            osc1LPState = 0.0f;
            osc2LPState = 0.0f;
            modFbHpState = 0.0f;
            ResetComb();
        }
        // Force the Comb branch to refresh its cached filter coefficients.
        combExciteCoeffCounter = 64;
        // New hammer every note: bright→warm filter sweep + felt thump.
        combHammerFiltEnv = 1.0f;
        combThumpEnv = 1.0f;
        combThumpLp = 0.0f;

        // Reset smooth state flags to trigger instant snapping on first process
        // frame. A sounding voice already has valid smoothed values, so let it
        // glide to the new ones rather than jumping.
        if (!wasSounding) {
            smoothCutoff = -1.0f;
            smoothMorph1 = -1.0f;
            smoothMorph2 = -1.0f;
            smoothVol1 = -1.0f;
            smoothVol1Raw = -1.0f;
            smoothVol2 = -1.0f;
        }

        // A drum body's low-frequency first cycle is part of its attack.
        // Start fresh Perc hits at the same zero crossing so repeated kicks
        // keep their weight; leave sounding retriggers and other engines alone.
        if (percPitchSweep && !wasSounding) {
            phase1 = 0.0f;
            phase2 = 0.0f;
        } else {
            // Drift walks while the box is on — do not re-seed from pitch.
            phase1 = FastRandFloat(randomSeed);
            phase2 = FastRandFloat(randomSeed);
        }

        // Reset mod offsets
        modCutoffOffset = 0.0f;
        modResOffset = 0.0f;
        modVol1Offset = 0.0f;
        modVol2Offset = 0.0f;
        modMorph1Offset = 0.0f;
        modMorph2Offset = 0.0f;
        modPitchOffset = 0.0f;
        modDecayOffset = 0.0f;
        modFine1Offset = 0.0f;
        modFine2Offset = 0.0f;
        modEngineShapeOffset = 0.0f;
        modEngineMotionOffset = 0.0f;
        modEngineMotionActive = false;

        // Auto-Gate Timer Initialization
        if (isSeq) {
            double tickLengthSeconds = 2.5 / tempo;
            uint32_t samplesPerTick = (uint32_t)(tickLengthSeconds * g_sampleRate);
            uint32_t samplesPerStep = samplesPerTick * 6;
            
            // Hold for noteLength steps (subtracting 15% step decay interval for release spacing)
            float holdStepsCount = (noteLength == 0) ? 0.85f : ((float)noteLength - 0.15f);
            gateTimerSamples = (uint32_t)(samplesPerStep * holdStepsCount);
            useGateTimer = true;
        } else {
            useGateTimer = false;
            gateTimerSamples = 0;
        }
    }

    void Release() {
        if (stage1 != ENV1_IDLE) stage1 = ENV1_RELEASE;
        if (stage2 != ENV2_IDLE) stage2 = ENV2_RELEASE;
        
        // Quiet noise immediately on release
        if (noiseStage != NOISE_IDLE) noiseStage = NOISE_DECAY;

        // Release Filter Envelope
        if (filterStage != FLT_IDLE) filterStage = FLT_RELEASE;
    }
    // Polynomial band-limited step correction helper
        static inline float blep(float t, float dt) {
            if (t < dt) {
                float x = t / dt - 1.0f;
                return -x * x;
            } else if (t > 1.0f - dt) {
                float x = (t - 1.0f) / dt + 1.0f;
                return x * x;
            }
            return 0.0f;
        }    static inline float WaveTri(float normPhase) {
        if (normPhase < 0.25f)      return normPhase * 4.0f;
        else if (normPhase < 0.75f) return 2.0f - (normPhase * 4.0f);
        else                        return (normPhase * 4.0f) - 4.0f;
    }

    // Band-limit the Saw wave (step of +2.0 at wrap point)
    static inline float WaveSaw(float normPhase, float dt) {
        return (1.0f - (normPhase * 2.0f)) + blep(normPhase, dt);
    }

    // Band-limit the Square wave (step of +1.0 at 0.0, and -1.0 at 0.5)
    static inline float WaveSqr(float normPhase, float dt) {
        float naiveSqr = (normPhase < 0.5f) ? 0.5f : -0.5f;
        float phaseSquare2 = normPhase + 0.5f;
        if (phaseSquare2 >= 1.0f) phaseSquare2 -= 1.0f; // Symmetrical wrap
        return naiveSqr + 0.5f * blep(normPhase, dt) - 0.5f * blep(phaseSquare2, dt);
    }

    static inline float WaveSawNaive(float normPhase) {
        return 1.0f - (normPhase * 2.0f);
    }

    static inline float WaveSqrNaive(float normPhase) {
        return (normPhase < 0.5f) ? 0.5f : -0.5f;
    }

    // Process a single wave slice dynamically (expects normalized phase in [0, 1))
    // Only the two waveforms either side of the morph position are evaluated.
    // This runs twice per voice per sample, so computing all four and discarding
    // half of them was the largest avoidable cost in the engine: a sinf and up to
    // four blep calls thrown away on every single sample.
    // naive=true skips BLEP (FM modulator): cheaper and less metallic under PM.
    float ProcessWave(float normPhase, float dt, int morph, bool naive = false) {
        // Wrap normalized phase to [0.0, 1.0)
        while (normPhase >= 1.0f) normPhase -= 1.0f;
        while (normPhase < 0.0f)  normPhase += 1.0f;

        if (morph < 33) {
            float t = morph / 33.0f;
            float sineSample = FastSine(normPhase);
            if (t <= 0.0f) return sineSample;
            return (1.0f - t) * sineSample + t * WaveTri(normPhase);
        } else if (morph < 66) {
            float t = (morph - 33) / 33.0f;
            float triSample = WaveTri(normPhase);
            if (t <= 0.0f) return triSample;
            float saw = naive ? WaveSawNaive(normPhase) : WaveSaw(normPhase, dt);
            return (1.0f - t) * triSample + t * saw;
        } else {
            float t = (morph - 66) / 33.0f;
            float saw = naive ? WaveSawNaive(normPhase) : WaveSaw(normPhase, dt);
            if (t <= 0.0f) return saw;
            float sqr = naive ? WaveSqrNaive(normPhase) : WaveSqr(normPhase, dt);
            return (1.0f - t) * saw + t * sqr;
        }
    }

    float Process(int trackIdx) {
        if (stage1 == ENV1_IDLE && stage2 == ENV2_IDLE && noiseStage == NOISE_IDLE && filterStage == FLT_IDLE) return 0.0f;

        // 1. Process the Auto-Gate Timer (Tells the ADSR to release)
        if (useGateTimer) {
            if (gateTimerSamples > 0) {
                gateTimerSamples--;
                if (gateTimerSamples == 0) {
                    Release();
                    useGateTimer = false;
                }
            }
        }

        // 2. Fast crossfade choke ramp (Prevents clicks on sudden overlaps)
        if (choking) {
            chokeVolume -= 1.0f / 256.0f;
            if (chokeVolume <= 0.0f) {
                chokeVolume = 0.0f;
                active = false;
                choking = false;
                stage1 = ENV1_IDLE;
                stage2 = ENV2_IDLE;
                noiseStage = NOISE_IDLE;
                filterStage = FLT_IDLE;
                ResetComb();
                return 0.0f;
            }
        }

        const Track& trk = tracks[trackIdx];
        // Per-track playhead — not the selected-track global (polymeter-safe)
        int stepIdx = (trk.localTick / 6) % trk.stepLength;
        if (stepIdx < 0) stepIdx = 0;
        const StepParams& sp = trk.steps[stepIdx].params;

        // Reusable fallback helper: if a step parameter is unlocked (-1), use the global track default
        auto GetParam = [](int stepVal, int trackVal) {
            return (stepVal == -1) ? trackVal : stepVal;
        };

        int algo = ResolveTrackAlgorithm(trk, sp);
        const bool isPerc = (algo == ALGO_PERC);
        const bool isComb = (algo == ALGO_COMB);
        const bool isRung = (algo == ALGO_RUNG);
        const bool isPrism = (algo == ALGO_PRISM);
        const bool isLatex = (algo == ALGO_LATEX);
        const bool isFMPlus = IsFMPlusAlgorithm(algo);
        const bool isFmFamily = (algo == ALGO_CARRIER_MOD || isPerc);
        if (isFMPlus) {
            // These machines use only the visible amp envelope. Do not keep
            // an inaudible voice running because of a previous engine's
            // hidden second-envelope or noise settings.
            stage2 = ENV2_IDLE;
            noiseStage = NOISE_IDLE;
        }

        // Dual-osc AN from fmFeedback; FM keeps only a whisper of grit so FB
        // stays feedback and the core stays DX/TX-clean rather than crushed.
        int analogVal = GetParam(sp.fmFeedback, trk.fmFeedback);
        float analogAmount = 0.0f;
        if (algo == ALGO_PARALLEL) analogAmount = analogVal / 99.0f;
        else if (!isComb && !isRung && !isPrism && !isLatex && !isFMPlus) analogAmount = 0.08f;
        if (algo == ALGO_PARALLEL && modEngineShapeOffset != 0.0f)
            analogAmount = std::clamp(float(analogVal) + modEngineShapeOffset, 0.0f, 99.0f) / 99.0f;
        const bool applyPitchSlop = (algo == ALGO_PARALLEL && analogAmount > 0.0f);
        
        // --- 0. PARAMETER SMOOTHING / GLIDE CALCULATIONS (Per-Sample) ---
        // Combine base parameters with LFO modulation offsets (clamped to safe ranges)
        float targetMorph1 = std::clamp(GetParam(sp.morph, trk.morph) + modMorph1Offset, 0.0f, 99.0f);
        float targetMorph2 = std::clamp(GetParam(sp.morph2, trk.morph2) + modMorph2Offset, 0.0f, 99.0f);
        
        // Resolve Oscillator 1 targets
        float targetVol1Val = std::clamp((isFMPlus ? 99 : GetParam(sp.volume, trk.volume)) + modVol1Offset, 0.0f, 99.0f);
        float targetVol1Gain = VolumeCurve(targetVol1Val); // Perceptual volume LUT lookup
        float targetVol1Raw  = targetVol1Val / 99.0f;       // Raw normalized 0..1 for drive coupling

        // Resolve Oscillator 2 targets contextually
        float targetVol2Val = std::clamp(GetParam(sp.volume2, trk.volume2) + modVol2Offset, 0.0f, 99.0f);
        float targetVol2Gain = (isFmFamily || isLatex)
            ? (targetVol2Val / 99.0f)                      // Raw 0..1 in FM/Perc to protect sweet spot
            : VolumeCurve(targetVol2Val);                  // Perceptual volume LUT in Parallel mode

        if (smoothMorph1 < 0.0f) {
            smoothMorph1 = targetMorph1;
            smoothMorph2 = targetMorph2;
            smoothVol1 = targetVol1Gain;
            smoothVol1Raw = targetVol1Raw;
            smoothVol2 = targetVol2Gain;
        } else {
            smoothMorph1 += (targetMorph1 - smoothMorph1) * 0.005f;
            smoothMorph2 += (targetMorph2 - smoothMorph2) * 0.005f;
            smoothVol1 += (targetVol1Gain - smoothVol1) * 0.005f;
            smoothVol1Raw += (targetVol1Raw - smoothVol1Raw) * 0.005f;
            smoothVol2 += (targetVol2Gain - smoothVol2) * 0.005f;
        }

        // Slew cutoff parameter per-sample to eliminate block-rate zipper noise and step-lock clicks
        float targetCutoff = std::clamp(GetParam(sp.filterCutoff, trk.filterCutoff) + modCutoffOffset, 0.0f, 99.0f);
        if (smoothCutoff < 0.0f) {
            smoothCutoff = targetCutoff;
        } else {
            smoothCutoff += (targetCutoff - smoothCutoff) * 0.004f; // Smooth 5-10ms slew
        }
        
        // --- 1. PROCESS ENVELOPE 1 (Carrier) ---
        switch (stage1) {
            case ENV1_ATTACK:
                envLevel1 += envAtkRate1;
                if (envLevel1 >= 1.0f) { envLevel1 = 1.0f; stage1 = ENV1_DECAY; }
                break;
            case ENV1_DECAY:
                envLevel1 = envSusLevel1 + (envLevel1 - envSusLevel1) * envDecCoeff1;
                if (envLevel1 - envSusLevel1 <= 0.0001f) { envLevel1 = envSusLevel1; stage1 = ENV1_SUSTAIN; }
                break;
            case ENV1_SUSTAIN:
                envLevel1 = envSusLevel1;
                break;
            case ENV1_RELEASE:
                envLevel1 *= envRelCoeff1;
                if (envLevel1 <= 0.0001f) { envLevel1 = 0.0f; stage1 = ENV1_IDLE; }
                break;
            default: break;
        }

        // --- 2. PROCESS ENVELOPE 2 (Modulator) ---
        switch (stage2) {
            case ENV2_ATTACK:
                envLevel2 += envAtkRate2;
                if (envLevel2 >= 1.0f) { envLevel2 = 1.0f; stage2 = ENV2_DECAY; }
                break;
            case ENV2_DECAY:
                envLevel2 = envSusLevel2 + (envLevel2 - envSusLevel2) * envDecCoeff2;
                if (envLevel2 - envSusLevel2 <= 0.0001f) { envLevel2 = envSusLevel2; stage2 = ENV2_SUSTAIN; }
                break;
            case ENV2_SUSTAIN:
                envLevel2 = envSusLevel2;
                break;
            case ENV2_RELEASE:
                envLevel2 *= envRelCoeff2;
                if (envLevel2 <= 0.0001f) { envLevel2 = 0.0f; stage2 = ENV2_IDLE; }
                break;
            default: break;
        }

        // --- 3. PROCESS NOISE GENERATOR AHD ENVELOPE ---
        switch (noiseStage) {
            case NOISE_ATTACK:
                noiseEnvLevel += noiseAtkRate;
                if (noiseEnvLevel >= 1.0f) {
                    noiseEnvLevel = 1.0f;
                    noiseStage = NOISE_HOLD;
                    noiseHoldCounter = 0;
                }
                break;
            case NOISE_HOLD:
                noiseHoldCounter++;
                if (noiseHoldCounter >= noiseHoldSamples) {
                    noiseStage = NOISE_DECAY;
                }
                break;
            case NOISE_DECAY:
                noiseEnvLevel -= noiseDecRate;
                if (noiseEnvLevel <= 0.0f) {
                    noiseEnvLevel = 0.0f;
                    noiseStage = NOISE_IDLE;
                }
                break;
            default:
                break;
        }

        // --- 4. PROCESS FILTER ENVELOPE (ADSR) ---
        switch (filterStage) {
            case FLT_ATTACK:
                filterEnvLevel += filterAtkRate;
                if (filterEnvLevel >= 1.0f) { filterEnvLevel = 1.0f; filterStage = FLT_DECAY; }
                break;
            case FLT_DECAY:
                filterEnvLevel = filterSusLevel + (filterEnvLevel - filterSusLevel) * filterDecCoeff;
                if (filterEnvLevel - filterSusLevel <= 0.0001f) { filterEnvLevel = filterSusLevel; filterStage = FLT_SUSTAIN; }
                break;
            case FLT_SUSTAIN:
                filterEnvLevel = filterSusLevel;
                break;
            case FLT_RELEASE:
                filterEnvLevel *= filterRelCoeff;
                if (filterEnvLevel <= 0.0001f) { filterEnvLevel = 0.0f; filterStage = FLT_IDLE; }
                break;
            default: break;
        }

        // Below ~-60 dB the oscillators are inaudible; stop running them.
        constexpr float kSilentAmp = 0.001f;
        if (isComb) {
            if (stage1 == ENV1_IDLE && noiseStage == NOISE_IDLE && !choking) {
                ResetComb();
                envLevel1 = 0.0f;
                envLevel2 = 0.0f;
                noiseEnvLevel = 0.0f;
                filterEnvLevel = 0.0f;
                stage2 = ENV2_IDLE;
                filterStage = FLT_IDLE;
                active = false;
                return 0.0f;
            }
        } else if (stage1 != ENV1_ATTACK && envLevel1 <= kSilentAmp
            && stage2 != ENV2_ATTACK && envLevel2 <= kSilentAmp
            && (noiseStage == NOISE_IDLE || noiseEnvLevel <= kSilentAmp)
            && !choking) {
            envLevel1 = 0.0f;
            envLevel2 = 0.0f;
            noiseEnvLevel = 0.0f;
            filterEnvLevel = 0.0f;
            stage1 = ENV1_IDLE;
            stage2 = ENV2_IDLE;
            noiseStage = NOISE_IDLE;
            filterStage = FLT_IDLE;
            active = false;
            return 0.0f;
        }

        // --- 5. PROCESS REAL-TIME PITCH DECAY SWEEP ---
        if (pitchModFactor > 1.0f) {
            pitchModFactor = 1.0f + (pitchModFactor - 1.0f) * pitchDecayRate;
        } else {
            pitchModFactor = 1.0f;
        }

        // --- 6. BLOCK-RATE SVF COEFFICIENTS UPDATE (Every 64 Samples) ---
        filterUpdateCounter++;
        if (filterUpdateCounter >= 64) {
            filterUpdateCounter = 0;
            // Update slow-moving pitch drift (slop) — dual-osc Analog only
            if (applyPitchSlop) {
                float rawNoise1 = FastRandFloat(randomSeed) * 2.0f - 1.0f;
                float rawNoise2 = FastRandFloat(randomSeed) * 2.0f - 1.0f;
                osc1Drift = osc1Drift * 0.92f + rawNoise1 * 0.08f;
                osc2Drift = osc2Drift * 0.92f + rawNoise2 * 0.08f;
            } else if (algo == ALGO_PARALLEL) {
                osc1Drift = 0.0f;
                osc2Drift = 0.0f;
            }
            // Recalculate envelope parameters at block rate instead of per sample
            float invSampleRate = 1.0f / (float)g_sampleRate;
            if (isRung) {
                // Preserve the 48 kHz time constants across device rates.
                const float rateScale = 48000.0f * invSampleRate;
                rungParamSlew = std::min(0.004f * rateScale, 1.0f);
                rungDacSlew = std::min(0.012f * rateScale, 1.0f);
                rungDcSlew = std::min(0.001f * rateScale, 1.0f);
            }

            // LFO offsets are track-rate (filled once per chunk).
            const TrackVoiceMod& tm = g_trackVoiceMod[trackIdx];
            modCutoffOffset = tm.cutoff;
            modResOffset = tm.res;
            modVol1Offset = tm.vol;
            modVol2Offset = tm.vol2;
            modMorph1Offset = tm.morph1;
            modMorph2Offset = tm.morph2;
            modPitchOffset = tm.pitch;
            modDecayOffset = tm.decay;
            modFine1Offset = tm.fine1;
            modFine2Offset = tm.fine2;
            modEngineShapeOffset = tm.engineShape;
            modEngineMotionOffset = tm.engineMotion;
            modEngineMotionActive = tm.engineMotionActive;

            auto AmpTime = [&](float val) {
                return isPerc ? GetPercEnvTime(val) : GetEnvTime(val);
            };
            // Comb's bottom envelope is the hammer. The normal curve makes
            // a decay of 99 last 15 seconds of noise, which is the hiss.
            auto HammerTime = [](float val) {
                float norm = std::clamp(val, 0.0f, 99.0f) / 99.0f;
                return 0.0004f * powf(500.0f, powf(norm, 1.15f));
            };
            auto Env2Time = [&](float val) {
                return isComb ? HammerTime(val) : AmpTime(val);
            };

            envAtkRate1 = invSampleRate / AmpTime((float)GetParam(sp.attack, trk.attack));
            float decTime1 = AmpTime((float)GetParam(sp.decay, trk.decay) + modDecayOffset);
            envDecCoeff1 = expf(-6.9078f / ((float)g_sampleRate * decTime1));
            float relTime1 = AmpTime((float)GetParam(sp.release, trk.release));
            envRelCoeff1 = expf(-6.9078f / ((float)g_sampleRate * relTime1));
            envSusLevel1 = GetParam(sp.sustain, trk.sustain) / 99.0f;

            envAtkRate2 = invSampleRate / Env2Time((float)GetParam(sp.attack2, trk.attack2));
            float decTime2 = Env2Time((float)GetParam(sp.decay2, trk.decay2));
            envDecCoeff2 = expf(-6.9078f / ((float)g_sampleRate * decTime2));
            float relTime2 = Env2Time((float)GetParam(sp.release2, trk.release2));
            envRelCoeff2 = expf(-6.9078f / ((float)g_sampleRate * relTime2));
            envSusLevel2 = GetParam(sp.sustain2, trk.sustain2) / 99.0f;

            noiseAtkRate = invSampleRate / AmpTime((float)GetParam(sp.noiseAttack, trk.noiseAttack));
            noiseDecRate = invSampleRate / AmpTime((float)GetParam(sp.noiseDecay, trk.noiseDecay));
            noiseHoldSamples = (uint32_t)(AmpTime((float)GetParam(sp.noiseHold, trk.noiseHold)) * g_sampleRate);

            filterAtkRate = invSampleRate / GetEnvTime((float)GetParam(sp.filterAttack, trk.filterAttack));
            float fDecTime = GetEnvTime((float)GetParam(sp.filterDecay, trk.filterDecay));
            filterDecCoeff = expf(-6.9078f / ((float)g_sampleRate * fDecTime));
            float fRelTime = GetEnvTime((float)GetParam(sp.filterRelease, trk.filterRelease));
            filterRelCoeff = expf(-6.9078f / ((float)g_sampleRate * fRelTime));
            filterSusLevel = GetParam(sp.filterSustain, trk.filterSustain) / 99.0f;

            // Modulate the normalized control position (0.0 to 1.0) logarithmically before mapping to Hz
            float normCut = smoothCutoff / 99.0f;
            int dptVal = GetParam(sp.filterEnvDepth, trk.filterEnvDepth);
            float envMod = filterEnvLevel * (dptVal / 99.0f);

            // Blend base cutoff and envelope modulation in the normalized control domain
            float finalNormCut = std::clamp(normCut + envMod, 0.0f, 1.0f);

            // Quartic mapping of modulated cutoff (15Hz to 16000Hz)
            float finalCutoffHz = 15.0f + (finalNormCut * finalNormCut * finalNormCut * finalNormCut) * 15985.0f;
            float resNorm = std::clamp(GetParam(sp.filterResonance, trk.filterResonance) + modResOffset, 0.0f, 99.0f) / 99.0f;

            // Recalculate SVF coefficients (both stages share cutoff/Q; stage 2
            // only runs when TYPE is 24 dB).
            filter.calculateCoefficients(finalCutoffHz, resNorm, (float)g_sampleRate);
            filter2.calculateCoefficients(finalCutoffHz, resNorm, (float)g_sampleRate);

            // --- BLOCK-RATE PITCH RATIOS ---
            // These are pure interval ratios: coarse, fine and the pitch mod
            // offset are all resolved in this same block, so nothing about them
            // changes between samples. Running powf per sample per oscillator
            // was buying no extra accuracy, only cost.
            float bFine1 = (isComb || isFMPlus) ? 0.0f : std::clamp(GetParam(sp.fine, trk.fine) + modFine1Offset, -99.0f, 99.0f);
            float bSemi1 = isFMPlus ? 0.0f : GetParam(sp.coarse, trk.coarse) + (bFine1 / 100.0f);
            pitchRatio1 = powf(2.0f, (bSemi1 + modPitchOffset) / 12.0f);

            float bFine2 = std::clamp(GetParam(sp.fine2, trk.fine2) + modFine2Offset, -99.0f, 99.0f);
            float bSemi2 = GetParam(sp.coarse2, trk.coarse2) + (bFine2 / 100.0f);
            if ((algo == ALGO_PARALLEL || isRung) && modEngineMotionOffset != 0.0f)
                bSemi2 += std::clamp(modEngineMotionOffset, -99.0f, 99.0f) * (24.0f / 99.0f);
            pitchRatio2 = powf(2.0f, bSemi2 / 12.0f);

            trackingOctaves = log2f(std::max(baseFreq, 1.0f) / 261.63f);
        }

        // --- 7. FREQUENCY CALCULATIONS & PORTAMENTO ---
                int glideVal = GetParam(sp.glideTime, trk.glideTime);
                if (glideVal > 0) {
                    // Cubic scaling maps 1..99 control to a highly musical 1ms to 2.5s curve
                    float normGlide = glideVal / 99.0f;
                    float glideTimeSec = 0.001f + (normGlide * normGlide * normGlide) * 2.5f;
                    float glideCoeff = 1.0f / (glideTimeSec * g_sampleRate);
                    
                    if (glideCoeff > 1.0f) glideCoeff = 1.0f;
                    
                    currentFreq += glideCoeff * (baseFreq - currentFreq);
                } else {
                    currentFreq = baseFreq; // Snap instantly if glide is off
                }

                // currentFreq glides and pitchModFactor decays per sample; the
                // interval ratio is block-rate and cached above.
                float freq1 = currentFreq * pitchModFactor * pitchRatio1;

        float finalSample = 0.0f;

        if (isFMPlus) {
            if (g_fmPlusTablesReady) {
                const int machine=FMPlusIndex(algo);
                float sample=fmPlus.sample(machine,currentFreq*pitchRatio1,
                    trk.fmPlus[machine],sp.fmPlus[machine],g_trackVoiceMod[trackIdx].fmPlus,
                    g_fmPlusTables,g_sampleRate,g_fmPlusKernel);
                if (machine==3) {
                    const int drive=std::clamp(GetParam(sp.fmPlus[machine][3],trk.fmPlus[machine][3])+
                        int(g_trackVoiceMod[trackIdx].fmPlus[3]),0,127);
                    const float targetDrive=3.0f*drive/127.0f;
                    fmPlusDrive+=(targetDrive-fmPlusDrive)*std::min(1.0f,250.0f/float(g_sampleRate));
                    if(drive==0 && fmPlusDrive<0.00001f) fmPlusDrive=0.0f;
                    if (fmPlusDrive>0.0f) {
                        sample=sample*(1.0f+fmPlusDrive)/(1.0f+fmPlusDrive*std::abs(sample));
                    }
                }
                finalSample=sample*envLevel1*smoothVol1;
            }
        }
        else if (isLatex) {
            // Top ADSR shapes pickup level; bottom ADSR moves the bow. Both
            // must be nonzero to inject energy. Existing filter/noise/PD/PT,
            // velocity, choke and master paths follow below unchanged.
            const float grip = std::clamp(smoothMorph1 / 99.0f, 0.0f, 1.0f);
            const float surface = std::clamp(smoothMorph2 / 99.0f, 0.0f, 1.0f);
            float tensionParam = float(GetParam(sp.fmFeedback, trk.fmFeedback));
            if (modEngineShapeOffset != 0.0f) tensionParam += modEngineShapeOffset;
            const float tension = std::clamp(tensionParam / 99.0f, 0.0f, 1.0f);
            float speedParam = float(GetParam(sp.coarse2, trk.coarse2));
            if (modEngineMotionOffset != 0.0f) speedParam += modEngineMotionOffset;
            const float speed = std::clamp(speedParam / 99.0f, 0.0f, 1.0f);
            const float position = std::clamp((float(GetParam(sp.fine2, trk.fine2)) + modFine2Offset) / 99.0f, 0.0f, 1.0f);
            const float push = std::clamp(smoothVol2, 0.0f, 1.0f);
            combBufferDirty = true;
            finalSample = latex.Process(combBuf, freq1, float(g_sampleRate), grip,
                tension, surface, speed, position, push, envLevel1, envLevel2) * smoothVol1;
        }
        else if (isPrism) {
            // SCAN and BANK travel continuously through the baked family;
            // env2 can push SCAN in either direction while also shaping SUB.
            float warpParam = float(GetParam(sp.fmFeedback, trk.fmFeedback));
            if (modEngineShapeOffset != 0.0f) warpParam += modEngineShapeOffset;
            const float targetWarp = std::clamp(warpParam, 0.0f, 99.0f) / 99.0f;
            const float smoothCoeff = std::min(1.0f, 240.0f / float(g_sampleRate)); // ~5 ms at 48 kHz
            if (prismWarp < 0.0f) prismWarp = targetWarp;
            else prismWarp += smoothCoeff * (targetWarp - prismWarp);
            float travelParam = float(GetParam(sp.coarse2, trk.coarse2));
            if (modEngineMotionOffset != 0.0f) travelParam += modEngineMotionOffset;
            const float targetTravel = std::clamp(travelParam, -99.0f, 99.0f) / 99.0f;
            if (prismTravel > 1.0f) prismTravel = targetTravel;
            else prismTravel += smoothCoeff * (targetTravel - prismTravel);
            const float scan = std::clamp(smoothMorph1 / 99.0f + prismTravel * envLevel2 * 0.70f, 0.0f, 1.0f);
            const float bank = std::clamp(smoothMorph2 / 99.0f, 0.0f, 1.0f);
            const float dt = std::clamp(freq1 / float(g_sampleRate), 0.0f, 0.45f);
            const float warped = Prism::WarpPhase(phase1, prismWarp);
            const float mipPosition = Prism::SafeMip(freq1, float(g_sampleRate), prismWarp);
            const int mip0 = int(mipPosition);
            const float mipBlend = mipPosition - float(mip0);
            float wave = Prism::Lookup(warped, scan, bank, mip0);
            if (mipBlend > 0.0f)
                wave += (Prism::Lookup(warped, scan, bank, std::min(mip0 + 1, Prism::kMipCount - 1)) - wave) * mipBlend;
            wave = Prism::Fold(wave, prismWarp);

            const float targetGrit = std::clamp(float(GetParam(sp.fine2, trk.fine2)) + modFine2Offset, 0.0f, 99.0f) / 99.0f;
            if (prismGrit < 0.0f) prismGrit = targetGrit;
            else prismGrit += smoothCoeff * (targetGrit - prismGrit);
            if (prismGrit > 0.0f) {
                // Fine to coarse amplitude quantization; exactly off at GRIT 0.
                const float steps = 255.0f - 248.0f * prismGrit;
                const float crushed = std::round(wave * steps) / steps;
                wave += (crushed - wave) * prismGrit;
            }
            // Asymmetric phase distortion and quantization can create DC even
            // though each baked cycle is zero-mean. A ~5 Hz HP follows them.
            prismDc += std::min(1.0f, 31.4159f / float(g_sampleRate)) * (wave - prismDc);
            wave -= prismDc;
            const float sub = FastSine(phase2) * envLevel2 * smoothVol2 * 0.35f;
            finalSample = wave * envLevel1 * smoothVol1 * 0.72f + sub;
            phase1 += dt;
            phase2 += dt * 0.5f;
        }
        else if (isRung) {
            // A clocked 8-bit ring: OSC2 clocks the register; OSC1's half-cycle
            // comparator XORs its outgoing bit. MEMORY chooses new data versus
            // recirculation. At 99 the register rotates exactly, with no new data.
            float feedbackParam = float(GetParam(sp.fmFeedback, trk.fmFeedback));
            if (modEngineShapeOffset != 0.0f) feedbackParam += modEngineShapeOffset;
            const float targetFeedback = std::clamp(feedbackParam, 0.0f, 99.0f) / 99.0f;
            const float targetMemory = std::clamp((float)GetParam(sp.morph2, trk.morph2) + modMorph2Offset, 0.0f, 99.0f) / 99.0f;
            if (rungFeedback < 0.0f) rungFeedback = targetFeedback;
            else rungFeedback += rungParamSlew * (targetFeedback - rungFeedback);
            if (rungMemory < 0.0f) rungMemory = targetMemory;
            else rungMemory += rungParamSlew * (targetMemory - rungMemory);
            if (targetMemory >= 1.0f && rungMemory > 0.99999f) rungMemory = 1.0f;

            // Three nonadjacent bits make a 3-bit unipolar DAC. Center before
            // slewing and remove remaining DC from the audible logic layer.
            const int tapCode = ((rungBits >> 7) & 1) * 4
                              + ((rungBits >> 4) & 1) * 2
                              + ((rungBits >> 1) & 1);
            const float dacTarget = (tapCode * (2.0f / 7.0f)) - 1.0f;
            rungDac += rungDacSlew * (dacTarget - rungDac);

            const float depth = rungFeedback * rungFeedback;
            const float pitchBend = std::clamp(1.0f + rungDac * depth * 1.65f, 0.18f, 2.65f);
            const float sr = (float)g_sampleRate;
            const float dt1 = std::clamp(freq1 * pitchBend / sr, 0.0f, 0.45f);
            const float clockHz = currentFreq * pitchModFactor * pitchRatio2;
            const float clockBend = std::clamp(1.0f - rungDac * depth * 0.32f, 0.68f, 1.32f);
            const float dt2 = std::clamp(clockHz * clockBend / sr, 0.0f, 0.45f);

            const float edge = std::clamp(smoothMorph1 / 99.0f, 0.0f, 1.0f);
            // The existing band-limited oscillator gives sine/triangle at the
            // low end and increasingly sharp saw/square colour at the high end.
            const float tone = ProcessWave(phase1, dt1, (int)(edge * 99.0f));
            const float clock = WaveSqr(phase2, std::max(dt2, 0.00001f));
            const float logicRaw = 0.74f * rungDac + 0.26f * clock;
            rungLogicDc += rungDcSlew * (logicRaw - rungLogicDc);
            const float logic = logicRaw - rungLogicDc;
            finalSample = 0.65f * tone * envLevel1 * smoothVol1
                        + 0.45f * logic * envLevel2 * smoothVol2;

            phase1 += dt1;
            if (phase1 >= 1.0f) phase1 -= 1.0f;
            phase2 += dt2;
            if (phase2 >= 1.0f) {
                phase2 -= 1.0f;
                // xorshift32: fixed per-voice state, one draw per clock edge.
                rungSeed ^= rungSeed << 13;
                rungSeed ^= rungSeed >> 17;
                rungSeed ^= rungSeed << 5;
                const bool replace = rungMemory < 1.0f
                    && (rungSeed & 0x00ffffffu) < (uint32_t)((1.0f - rungMemory) * 16777216.0f);
                const unsigned outgoing = (rungBits >> 7) & 1u;
                const unsigned comparator = (phase1 < 0.5f) ? 1u : 0u;
                const unsigned incoming = replace ? (comparator ^ outgoing) : outgoing;
                rungBits = (uint8_t)((rungBits << 1) | incoming);
            }
        }
        else if (algo == ALGO_COMB) {
            // Test routing: noise+thump -> SRR -> keytracked comb -> TONE/WID.
            // Bottom ADSR = noise/thump level into
            // the comb; top ADSR shapes the note after it.
            float sr = (float)g_sampleRate;

            if (++combExciteCoeffCounter >= 64) {
                combExciteCoeffCounter = 0;
                // The buffer sets the minimum frequency: about 0.73 Hz at 48 kHz.
                float combHz = std::clamp(freq1, sr / (kCombDelayMax - 2.0f), sr * 0.45f);
                float delaySamples = sr / combHz;
                if (delaySamples < 2.0f) delaySamples = 2.0f;
                if (delaySamples > (float)(kCombDelayMax - 2)) delaySamples = (float)(kCombDelayMax - 2);

                // TONE = warm floor of the pre-comb LP. DPT = how much brighter
                // the hammer starts before it closes to that floor.
                float toneBase = std::clamp(GetParam(sp.morph, trk.morph) + modMorph1Offset, 0.0f, 99.0f) / 99.0f;
                combDptAmt = std::clamp(GetParam(sp.volume2, trk.volume2) + modVol2Offset, 0.0f, 99.0f) / 99.0f;
                // BASE is the lower edge; WIDTH opens the upper edge above it.
                // TONE remains an additional brightness offset on that edge.
                float baseN = std::clamp((float)GetParam(sp.fine, trk.fine), 0.0f, 99.0f) / 99.0f;
                float widN = std::clamp((float)GetParam(sp.fine2, trk.fine2), 0.0f, 99.0f) / 99.0f;
                float baseHz = 20.0f * powf(800.0f, baseN);
                float ceilingHz = std::min(16000.0f, sr * 0.45f);
                float span = std::clamp(widN + toneBase * 0.25f, 0.0f, 1.0f);
                float floorHz = baseHz * powf(ceilingHz / baseHz, span);
                float peakHz = baseHz * powf(ceilingHz / baseHz, std::clamp(span + combDptAmt, 0.0f, 1.0f));
                combExciteLpFloor = std::clamp(1.0f - expf(-6.2831853f * floorHz / sr), 0.0002f, 0.98f);
                combExciteLpPeak = std::clamp(1.0f - expf(-6.2831853f * peakHz / sr), 0.0002f, 0.98f);

                // Bottom DEC = hammer-filter sweep time (~4 ms .. ~55 ms).
                float dec2 = std::clamp((float)GetParam(sp.decay2, trk.decay2), 0.0f, 99.0f) / 99.0f;
                float sweepTau = 0.004f + dec2 * dec2 * 0.051f;
                combHammerFiltDec = expf(-1.0f / (sr * sweepTau));

                // Felt thump: ~8–18 ms body, darker than the noise path.
                float thumpTau = 0.008f + combDptAmt * 0.010f;
                combThumpDec = expf(-1.0f / (sr * thumpTau));
                float thumpCutHz = 90.0f + combDptAmt * 80.0f; // ~90–170 Hz
                combThumpLpCoeff = std::clamp(1.0f - expf(-6.2831853f * thumpCutHz / sr), 0.0002f, 0.98f);

                // BASE highpass belongs to the post-comb band filter.
                combExciteHpCoeff = std::clamp(1.0f - expf(-6.2831853f * baseHz / sr), 0.0002f, 0.98f);

                // LPF damps the feedback path. 99 is fully open.
                float lpfNorm = std::clamp(GetParam(sp.morph2, trk.morph2) + modMorph2Offset, 0.0f, 99.0f) / 99.0f;
                if (lpfNorm >= 0.99f) {
                    combLoopLpCoeff = 1.0f;
                } else {
                    float loopCutHz = 400.0f * powf(40.0f, lpfNorm);
                    combLoopLpCoeff = std::clamp(1.0f - expf(-6.2831853f * loopCutHz / sr), 0.0002f, 0.98f);
                }

                float srrN = std::clamp((float)GetParam(sp.bitRed, trk.bitRed), 0.0f, 99.0f) / 99.0f;
                combSrrHoldLen = 1 + (int)(srrN * srrN * 63.0f);

                float fbParam = float(GetParam(sp.fmFeedback, trk.fmFeedback));
                if (modEngineShapeOffset != 0.0f) fbParam += modEngineShapeOffset;
                float fbN = std::clamp(fbParam, 0.0f, 99.0f) / 99.0f;
                float inv = 1.0f - fbN;
                combFb = 0.85f + (1.0f - inv * inv * inv * inv) * 0.149f;

                // Makeup for the live (lerped) 2-pole LP so TONE/DPT change
                // colour, not just level. Use the brighter end so the strike
                // has weight when the sweep is open.
                float lpA = combExciteLpPeak;
                float pole = sqrtf(lpA / (2.0f - lpA));
                float toneRms = 0.45f * pole * pole; // ~2-pole noise RMS factor
                combExciteGain = std::min(0.75f / std::max(toneRms, 0.008f), 12.0f);

                int delayInt = (int)delaySamples;
                float delayFrac = delaySamples - (float)delayInt;
                if (delayFrac < 0.5f) {
                    delayFrac += 1.0f;
                    delayInt -= 1;
                }
                if (delayInt < 1) delayInt = 1;
                combDelayInt = delayInt;
                combThiranA = (1.0f - delayFrac) / (1.0f + delayFrac);
            }

            // Hammer brightness closes every sample (multiply only).
            combHammerFiltEnv *= combHammerFiltDec;
            combExciteLpCoeff = combExciteLpFloor
                + (combExciteLpPeak - combExciteLpFloor) * combHammerFiltEnv;

            float vLin = (smoothVol1Raw > 0.0f) ? smoothVol1Raw : 1.0f;
            float noise = FastRandFloat(randomSeed) * 2.0f - 1.0f;

            // Felt thump: decaying positive pulse through a very dark LP.
            float thumpRaw = combThumpEnv * combThumpEnv;
            combThumpLp += combThumpLpCoeff * (thumpRaw - combThumpLp);
            combThumpEnv *= combThumpDec;
            float thump = combThumpLp;

            // DPT also adds thump weight (felt hammer). Noise stays for the
            // pitched ring; thump gives the low body of the strike.
            float thumpAmt = 0.30f + 0.55f * combDptAmt;
            float mixed = noise * (1.0f - 0.45f * thumpAmt) + thump * thumpAmt;

            // SRR remains on the exciter; TONE/WID now filter the output.
            float grain = mixed;
            if (combSrrHoldLen > 1) {
                if (srrCount == 0) srrHold = grain;
                if (++srrCount >= combSrrHoldLen) {
                    srrCount = 0;
                    srrHold = grain;
                }
                grain = srrHold;
            }

            float excitation = grain * envLevel2 * vLin;

            // 1st-order Thiran fractional delay (allpass; keeps harmonics).
            int i0 = combWrite - combDelayInt;
            if (i0 < 0) i0 += kCombDelayMax;
            int i1 = i0 - 1;
            if (i1 < 0) i1 += kCombDelayMax;
            float delayed = combBuf[i1] + combThiranA * (combBuf[i0] - combApState);
            combApState = delayed;

            combLpState += combLoopLpCoeff * (delayed - combLpState);

            auto softLimit = [](float x) {
                float a = fabsf(x);
                if (a <= 1.0f) return x;
                float over = a - 1.0f;
                float s = 1.0f + over / (1.0f + over);
                return (x < 0.0f) ? -s : s;
            };
            float combOut = softLimit(excitation + combLpState * combFb);
            combBufferDirty = true;
            combBuf[combWrite] = combOut;
            combWrite++;
            if (combWrite >= kCombDelayMax) combWrite = 0;

            // Remove DC at the output, not on every lap of the resonator.
            // In-loop highpass phase/loss changes the low harmonic resonances.
            combDc += 0.0008f * (combOut - combDc);

            // TONE/WID after the resonator: shape the complete ringing note
            // without removing harmonics from the excitation or feedback loop.
            float resonated = combOut - combDc;
            combExciteLp += combExciteLpCoeff * (resonated - combExciteLp);
            combExciteLp2 += combExciteLpCoeff * (combExciteLp - combExciteLp2);
            float band = combExciteLp2 - combExciteHp;
            combExciteHp += combExciteHpCoeff * (combExciteLp2 - combExciteHp);
            finalSample = band * combExciteGain * envLevel1 * 0.9f;
        }
        else if (algo == ALGO_PARALLEL) {
            // ==========================================
            // ALGORITHM A: DUAL-OSCILLATOR MIX (PARALLEL)
            // ==========================================
            float freq2 = baseFreq * pitchModFactor * pitchRatio2;

            float freq1AnalogScale = 1.0f;
            float freq2AnalogScale = 1.0f;

            if (applyPitchSlop) {
                // Louder Analog: ~6x previous slop so AN 99 is obviously beating
                freq1AnalogScale += osc1Drift * analogAmount * 0.013f;
                freq2AnalogScale += osc2Drift * analogAmount * 0.013f;
                freq2AnalogScale += analogAmount * 0.0025f;
                float trackingDivergence = trackingOctaves * analogAmount * 0.030f;
                freq1AnalogScale += trackingDivergence;
                freq2AnalogScale -= trackingDivergence;
            }

            float finalFreq1 = freq1 * freq1AnalogScale;
            float finalFreq2 = freq2 * freq2AnalogScale;
            if (modEngineMotionActive || modEngineMotionOffset != 0.0f) {
                // Motion can lift oscillator B by two octaves. Keep its BLEP
                // increment and stored phase bounded on this new route only.
                finalFreq2 = std::clamp(finalFreq2, 0.0f, 0.45f * float(g_sampleRate));
                if (phase2 < 0.0f || phase2 >= 1.0f) phase2 -= floorf(phase2);
            }

            float dt1 = finalFreq1 / (float)g_sampleRate;
            float dt2 = finalFreq2 / (float)g_sampleRate;

            float rawOsc1 = ProcessWave(phase1, dt1, (int)smoothMorph1);
            float rawOsc2 = ProcessWave(phase2, dt2, (int)smoothMorph2);

            // Apply 1-pole low pass filter waveform softening
            if (analogAmount > 0.0f) {
                float lpCoeff = 1.0f - (analogAmount * 0.75f);
                osc1LPState += lpCoeff * (rawOsc1 - osc1LPState);
                osc2LPState += lpCoeff * (rawOsc2 - osc2LPState);
                rawOsc1 = osc1LPState;
                rawOsc2 = osc2LPState;
            }

            float drive = 1.0f + (smoothVol1Raw * 3.0f);
            float saturatedOsc1 = ApplySaturation(rawOsc1, drive);

            float osc1 = saturatedOsc1 * envLevel1 * smoothVol1;
            float osc2 = rawOsc2 * envLevel2 * smoothVol2;

            finalSample = (osc1 + osc2) * 0.5f;

            phase1 += finalFreq1 / (float)g_sampleRate;
            phase2 += finalFreq2 / (float)g_sampleRate;
        }
        else if (isPerc) {
            // Body + independent strike. FB 0..45 keeps the established clean
            // range. Above 45 it progressively opens the experimental range:
            // an inharmonic partial, body-to-strike feedback and wavefolding.
            // MIX still balances the strike and the amount of PM/fold bite.
            float fine2Mod = std::clamp(GetParam(sp.fine2, trk.fine2) + modFine2Offset, -99.0f, 99.0f);
            int c2 = GetParam(sp.coarse2, trk.coarse2);
            float ratio = (c2 <= 0) ? 0.5f : (float)c2;
            ratio += fine2Mod / 100.0f;
            if (modEngineMotionOffset != 0.0f)
                ratio += std::clamp(modEngineMotionOffset, -99.0f, 99.0f) * (16.0f / 99.0f);
            if (ratio < 0.05f) ratio = 0.05f;
            float sr = (float)g_sampleRate;
            float bodyFreq = std::clamp(freq1, 0.0f, sr * 0.45f);
            float strikeFreq = std::clamp(currentFreq * pitchRatio1 * ratio, 0.0f, sr * 0.45f);
            float dt1 = bodyFreq / sr;
            float dt2 = strikeFreq / sr;
            float metalDt = std::min(dt2 * 1.41421356f, 0.45f);

            float fbParam = float(GetParam(sp.fmFeedback, trk.fmFeedback));
            if (modEngineShapeOffset != 0.0f) fbParam += modEngineShapeOffset;
            float fbValue = std::clamp(fbParam, 0.0f, 99.0f);
            float edgeTarget = std::clamp((fbValue - 45.0f) / 54.0f, 0.0f, 1.0f);
            edgeTarget = edgeTarget * edgeTarget * (3.0f - 2.0f * edgeTarget);
            if (percEdge < 0.0f) percEdge = edgeTarget;
            else percEdge += 0.004f * (edgeTarget - percEdge);
            // Land exactly at zero after a sweep back into the clean range.
            if (edgeTarget == 0.0f && percEdge < 0.00001f) percEdge = 0.0f;
            const float edge = percEdge;
            float feedbackScale = (fbValue / 99.0f) * 0.5f;
            float feedbackPhase = phase2 + lastModOutput * feedbackScale;
            if (edge > 0.0f)
                feedbackPhase += lastModOutput * (edge * 0.65f) + percBodyHistory * (edge * 0.28f);

            float partial = ProcessWave(feedbackPhase, dt2, (int)smoothMorph2);
            if (edge > 0.0f) {
                // sqrt(2) partial does not follow the body's pitch drop. Its
                // independent continuous phase avoids a reset every strike lap.
                float metal = ProcessWave(percMetalPhase + lastModOutput * edge * 0.10f, metalDt, 0);
                float metalMix = edge * 0.55f;
                partial = (partial + metal * metalMix) / (1.0f + metalMix);
            }
            constexpr float kFbHp = 0.995f;
            modFbHpState = kFbHp * modFbHpState + (1.0f - kFbHp) * partial;
            lastModOutput = partial - modFbHpState;

            float balance = std::clamp(smoothVol2, 0.0f, 1.0f);
            float pmDepth = balance * balance * (0.30f + edge * 1.65f) * envLevel2;
            float bodyWave = ProcessWave(phase1 + lastModOutput * pmDepth, dt1, (int)smoothMorph1);
            percBodyHistory = bodyWave * envLevel1;
            float strikeWave = lastModOutput;
            float foldMix = edge * balance;
            if (foldMix > 0.0f) {
                // Fold each source before its envelope. Distortion therefore
                // follows the chosen body/strike decay rather than boosting
                // the quiet end of an already-enveloped hit. No transcendental
                // functions, allocations or new routing are needed.
                auto fold = [](float x, float drive) {
                    float p = (x * drive + 1.0f) * 0.25f;
                    p -= floorf(p);
                    return 1.0f - fabsf(p * 4.0f - 2.0f);
                };
                const float drive = 1.0f + foldMix * 5.0f;
                bodyWave += foldMix * (fold(bodyWave, drive) - bodyWave);
                strikeWave += foldMix * (fold(strikeWave, drive) - strikeWave);
            }
            float body = bodyWave * envLevel1;
            float strike = strikeWave * envLevel2;
            float strikeMix = 0.75f * balance;
            float mixed = body * (1.0f - strikeMix) + strike * strikeMix;
            // Keep the DC tracker warm in bypass so a live sweep back into
            // folding cannot reintroduce an old offset. Clean output is untouched.
            percFoldDc += 0.0015f * (mixed - percFoldDc);
            if (foldMix > 0.0f) mixed -= percFoldDc * foldMix;
            finalSample = mixed * smoothVol1;
            phase1 += dt1;
            phase2 += dt2;
            percMetalPhase += metalDt;
            if (percMetalPhase >= 1.0f) percMetalPhase -= 1.0f;
        }
        else {
            // ==========================================
            // ALGORITHM B: 2-OP PHASE MODULATION FM (CARRIER / MODULATOR)
            // ==========================================
            float fine2Mod = std::clamp(GetParam(sp.fine2, trk.fine2) + modFine2Offset, -99.0f, 99.0f);
            int c2 = GetParam(sp.coarse2, trk.coarse2);
            // RAT 0 = half-ratio (octave-down modulator); 1..16 integer ratios
            float ratio = (c2 <= 0) ? 0.5f : (float)c2;
            ratio += fine2Mod / 100.0f;
            if (modEngineMotionOffset != 0.0f)
                ratio += std::clamp(modEngineMotionOffset, -99.0f, 99.0f) * (16.0f / 99.0f);
            if (ratio < 0.05f) ratio = 0.05f;
            float freq2 = freq1 * ratio;
            if (modEngineMotionActive || modEngineMotionOffset != 0.0f) {
                // High RAT plus Motion can otherwise grow phase2 faster than
                // the single-subtraction phase wrap at the end of Process.
                freq2 = std::clamp(freq2, 0.0f, 0.45f * float(g_sampleRate));
                if (phase2 < 0.0f || phase2 >= 1.0f) phase2 -= floorf(phase2);
            }

            float dt1 = freq1 / (float)g_sampleRate;
            float dt2 = freq2 / (float)g_sampleRate;

            float feedbackScale = (GetParam(sp.fmFeedback, trk.fmFeedback) / 99.0f) * 0.5f;
            if (modEngineShapeOffset != 0.0f)
                feedbackScale = (std::clamp(float(GetParam(sp.fmFeedback, trk.fmFeedback)) + modEngineShapeOffset, 0.0f, 99.0f) / 99.0f) * 0.5f;
            float feedbackPhase = phase2 + lastModOutput * feedbackScale;

            // BLEP modulator (alias soft) + DC-blocked feedback. Keep FM clean;
            // dual-osc Analog is where the louder grit lives.
            float modDry = ProcessWave(feedbackPhase, dt2, (int)smoothMorph2) * envLevel2;
            constexpr float kFbHp = 0.995f;
            modFbHpState = kFbHp * modFbHpState + (1.0f - kFbHp) * modDry;
            lastModOutput = modDry - modFbHpState;

            float index = smoothVol2 * smoothVol2 * smoothVol2 * 1.2732395f;

            float modulatedPhase1 = phase1 + lastModOutput * index;
            float carrier = ProcessWave(modulatedPhase1, dt1, (int)smoothMorph1) * envLevel1 * smoothVol1;

            // Very light carrier soften from the fixed FM whisper grit
            if (analogAmount > 0.0f) {
                float lpCoeff = 1.0f - (analogAmount * 0.4f);
                osc1LPState += lpCoeff * (carrier - osc1LPState);
                carrier = osc1LPState;
            }

            finalSample = carrier;

            phase1 += freq1 / (float)g_sampleRate;
            phase2 += freq2 / (float)g_sampleRate;
        }

        // Wrap normalized phases
        if (phase1 >= 1.0f) phase1 -= 1.0f;
        if (phase2 >= 1.0f) phase2 -= 1.0f;

        // --- 8. PROCESS WHITE NOISE TRANSIENT ---
        float rawNoise = FastRandFloat(randomSeed) * 2.0f - 1.0f;
        float scaledNoise = isFMPlus ? 0.0f : rawNoise * noiseEnvLevel * VolumeCurve(GetParam(sp.noiseVolume, trk.noiseVolume));

        // Mix noise with synthesized waves BEFORE filter stage
        float combinedSignal = finalSample + scaledNoise;
        int fType = GetParam(sp.filterType, trk.filterType);
        if (fType < 0) fType = 0;
        if (fType > 4) fType = 4;

        // --- 9. FILTER (12 dB, or 24 dB as two SVFs in series) ---
        float targetMasterVol = VolumeCurve(GetParam(sp.masterVolume, trk.masterVolume));
        float filtered = 0.0f;
        if (fType <= 2) {
            filtered = filter.process(combinedSignal, fType, analogAmount);
        } else {
            // 3 = LP24, 4 = HP24 — drive once into the first stage
            int stageType = (fType == 3) ? 0 : 1;
            float mid = filter.process(combinedSignal, stageType, analogAmount);
            filtered = filter2.process(mid, stageType, 0.0f);
        }
        // Perc and RUNG can combine full-level layers, noise and resonance.
        // Keep rare spikes under unity; normal-level samples are untouched.
        if (isPerc || isRung || isPrism || isLatex) {
            float amp = fabsf(filtered);
            if (amp > 0.8f) {
                float over = amp - 0.8f;
                float limited = 0.8f + 0.2f * over / (0.2f + over);
                filtered = (filtered < 0.0f) ? -limited : limited;
            }
        }
        // String level match: a fixed +3 dB after its linear filter preserves
        // the existing resonator, transients and envelope dynamics. No AGC or
        // compression is added; master-bus headroom remains the existing one.
        if (isComb) filtered *= 1.41253754f;
        return filtered * velocityScale * chokeVolume * targetMasterVol;
    }
};

// 8 Synth Tracks, each polyphonic by 4 voices
static SynthVoice g_trackVoices[8][4];
static int g_trackVoiceIndex[8] = { 0 };

static ma_uint32 g_tickSampleAccumulator = 0;
static int g_currentTick = -1; // -1 allows step 0 to trigger instantly on play

// Live MIDI note queues: producers (RtMidi / UI) never touch voices directly.
MidiLiveQueue g_midiLiveQueueFromRt;
MidiLiveQueue g_midiLiveQueueFromUi;

static bool PushMidiLive(MidiLiveQueue& q, const MidiLiveEvent& ev) {
    const uint32_t w = q.writeIdx.load(std::memory_order_relaxed);
    const uint32_t r = q.readIdx.load(std::memory_order_acquire);
    if ((w - r) >= (uint32_t)kMidiLiveQueueCap) {
        g_midiLiveDrops.fetch_add(1u, std::memory_order_relaxed);
        return false;
    }
    q.slots[w % (uint32_t)kMidiLiveQueueCap] = ev;
    q.writeIdx.store(w + 1, std::memory_order_release);
    return true;
}

static void TriggerVoiceLiveImpl(int trackIdx, int midiNote, int velocity, bool gated);
static void ReleaseVoiceLiveImpl(int trackIdx, int midiNote);
static void ApplyMidiLiveEvent(const MidiLiveEvent& ev);

static void DrainMidiLiveQueue(MidiLiveQueue& q) {
    uint32_t r = q.readIdx.load(std::memory_order_relaxed);
    const uint32_t w = q.writeIdx.load(std::memory_order_acquire);
    while (r != w) {
        ApplyMidiLiveEvent(q.slots[r % (uint32_t)kMidiLiveQueueCap]);
        ++r;
    }
    q.readIdx.store(r, std::memory_order_release);
}

static void DrainAllMidiLiveQueues() {
    DrainMidiLiveQueue(g_midiLiveQueueFromRt);
    DrainMidiLiveQueue(g_midiLiveQueueFromUi);
}

static uint64_t SteadyNowMs() {
    using namespace std::chrono;
    return (uint64_t)duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// Keep track of bar loops per track to evaluate trigger conditions (e.g., 1:2)
static int g_trackBarCount[8] = { 0 };

// Trig conditions want a bar number that restarts with the pattern loop, but
// the generator wants one that keeps climbing, otherwise chaos would replay the
// same handful of bars forever instead of evolving. Reset only on transport
// stop and pattern change, so a take is still reproducible from the top.
static unsigned int g_chaosBar[8] = { 0 };

// Sample-accurate retrigger state per track
struct ActiveRetrig {
    int midiNote = -1;
    int remainingTriggers = 0;
    ma_uint32 sampleInterval = 0;
    ma_uint32 sampleCounter = 0;
    int velocity = 3; // Tracks velocity on ratchets
    int voiceIndex = 0;   // sampler ratchets reuse this slot
    int polyMode = 4;     // synth ratchets stay inside poly
    ma_uint32 samplesLeftInStep = 0;
};
static ActiveRetrig g_activeRetrigs[8];

static int StealSynthVoice(int t, int polyMode) {
    int best = 0;
    float bestScore = 1e30f;
    for (int v = 0; v < polyMode; ++v) {
        const SynthVoice& vo = g_trackVoices[t][v];
        if (!vo.active || vo.stage1 == SynthVoice::ENV1_IDLE)
            return v;
        float score = vo.envLevel1;
        if (vo.stage1 == SynthVoice::ENV1_ATTACK)
            score += 2.0f;
        if (score < bestScore) {
            bestScore = score;
            best = v;
        }
    }
    return best;
}

static int StealSamplerVoice(int t, int polyMode) {
    int best = 0;
    float bestScore = 1e30f;
    for (int v = 0; v < polyMode; ++v) {
        const SamplerVoice& vo = g_samplerVoices[t][v];
        if (!vo.active || vo.stage == SamplerVoice::ENV_IDLE)
            return v;
        float score = vo.envLevel;
        if (vo.stage == SamplerVoice::ENV_ATTACK)
            score += 2.0f;
        if (score < bestScore) {
            bestScore = score;
            best = v;
        }
    }
    return best;
}

// Dynamic fraction parser: matches loop expressions of form "N:M" (e.g., "3:4", "7:8")
static bool EvaluateCondition(const std::string& cond, int trackIdx) {
    if (cond.empty() || cond == "-" || cond == "") return true;

    int bar = g_trackBarCount[trackIdx]; // 0-indexed count of bar loops

    if (cond == "AFT") {
        return bar > 0; // True on second loop and onward
    }

    // Dynamic extraction of "N:M" patterns (Numerator : Denominator)
    size_t colonPos = cond.find(':');
    if (colonPos != std::string::npos) {
        int n = std::atoi(cond.substr(0, colonPos).c_str());
        int m = std::atoi(cond.substr(colonPos + 1).c_str());
        if (m > 0) {
            // Numerator N is 1-indexed. Evaluate if the remainder matches
            return (bar % m) == (n - 1);
        }
    }

    return true;
}

// ==========================================================================
// REAL-TIME AUDIO DSP CALLBACK (24 PPQN Tick Clock with Synth & Sampler)
// ==========================================================================
// Fixed track-insert DSP state. Comb buffers are zero-initialized at program
// startup; the callback neither allocates nor clears large delay lines.
static TrackInsertFX g_trackInsertFX[8];

void ma_audio_callback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    EnableFlushToZero();
    auto startTime = std::chrono::high_resolution_clock::now(); // Record start time
    float* pOutputF = (float*)pOutput;
    const float* pInputF = (const float*)pInput;
    ma_uint32 samplesProcessed = 0;

    // --- MASTER LIMITER STATE ---
    // Threshold sits where the old soft clipper did so the character is
    // unchanged, but the knee now drives a smoothed gain rather than the
    // sample values themselves.
    constexpr float kLimitThreshold = 0.85f;
    static float s_limiterGain = 1.0f;
    static double s_limiterCoefRate = 0.0;
    static float kLimitAttackStore = 0.0f;
    static float kLimitReleaseStore = 0.0f;
    if (s_limiterCoefRate != g_sampleRate) {
        s_limiterCoefRate = g_sampleRate;
        // One-pole coefficients for a 1 ms grab and an 80 ms recovery.
        kLimitAttackStore  = 1.0f - expf(-1.0f / (0.001f * (float)g_sampleRate));
        kLimitReleaseStore = 1.0f - expf(-1.0f / (0.080f * (float)g_sampleRate));
    }
    const float kLimitAttack  = kLimitAttackStore;
    const float kLimitRelease = kLimitReleaseStore;

    float blockMasterPeak = 0.0f;
    float blockMinGain = 1.0f;
    int blockActiveVoices = 0;
    double accVoiceSec = 0.0;
    double accTapeSec = 0.0;
    double accFxSec = 0.0;

    static int s_finalMem[8]  = {50};
    static int s_finalHds[8]  = {1};
    static int s_finalSpr[8]  = {0};
    static int s_finalSpd[8]  = {74};
    static int s_finalTet[8]  = {99};
    static int s_finalDrf[8]  = {10};
    static int s_finalDrt[8]  = {20};
    static int s_finalFdb[8]  = {30};
    static int s_finalFsp[8]  = {10};
    static int s_finalFsc[8]  = {0};
    static int s_finalFrz[8]  = {0};
    static int s_finalSmr[8]  = {0};
    static int s_finalSms[8]  = {40};
    static int s_finalMix[8]  = {0};

    double tickLengthSeconds = 2.5 / tempo;
    ma_uint32 samplesPerTick = (ma_uint32)(tickLengthSeconds * g_sampleRate);
    ma_uint32 samplesPerStep = samplesPerTick * 6;

    static bool lastPlayingState = false;
    if (isPlaying != lastPlayingState) {
        if (!isPlaying) {
            for (int t = 0; t < 8; ++t) {
                for (int v = 0; v < 4; ++v) {
                    g_trackVoices[t][v].Release();
                    g_samplerVoices[t][v].Release();
                }
                g_activeRetrigs[t].remainingTriggers = 0;
            }
        }
        lastPlayingState = isPlaying;
    }

    while (samplesProcessed < frameCount) {
        ma_uint32 chunkSize = (frameCount - samplesProcessed < 64) ? (frameCount - samplesProcessed) : 64;

        // Live MIDI (Rt + UI) must mutate voices only here, before LFO/DSP work.
        DrainAllMidiLiveQueues();

        // UI requested leave-external: flush ticks and re-arm internal accumulator.
        if (g_externalClockDisablePending.exchange(false, std::memory_order_acq_rel)) {
            g_useExternalMidiClock.store(false, std::memory_order_relaxed);
            g_externalMidiTicksQueued.store(0, std::memory_order_relaxed);
            g_tickSampleAccumulator = 0;
        }

        // Soft recovery: if the F8 queue ballooned, keep at most one beat ahead.
        if (g_useExternalMidiClock.load(std::memory_order_relaxed)) {
            int queued = g_externalMidiTicksQueued.load(std::memory_order_relaxed);
            if (queued > 24) {
                g_externalMidiTicksQueued.store(24, std::memory_order_relaxed);
                g_tickSampleAccumulator = 0;
            }
            // Silence fallback: no F8 for >500ms while playing → internal clock.
            if (isPlaying) {
                const uint64_t last = g_lastExternalClockMs.load(std::memory_order_relaxed);
                const uint64_t now = SteadyNowMs();
                if (last != 0 && now > last && (now - last) > 500ull) {
                    g_useExternalMidiClock.store(false, std::memory_order_relaxed);
                    g_externalMidiTicksQueued.store(0, std::memory_order_relaxed);
                    g_tickSampleAccumulator = 0;
                }
            }
        }

        UpdateGlobalLFOs(chunkSize);
        AccumulateTrackVoiceMods();

        // Master FX mix modulation reads only g_globalLFOValues, which updates
        // once per chunk. Computing it per sample was 48 Track-straddling
        // iterations for a value that cannot change inside the chunk.
        float chunkRevMixMod = 0.0f;
        float chunkDelMixMod = 0.0f;
        float chunkSatMixMod = 0.0f;
        float chunkPanMixMod = 0.0f;
        for (int t = 0; t < 8; ++t) {
            for (int s = 0; s < 3; ++s) {
                if (tracks[t].lfo1Slots[s].destType == 2) {
                    float modVal = g_globalLFOValues[t][0] * (tracks[t].lfo1Slots[s].depth / 99.0f);
                    if (tracks[t].lfo1Slots[s].destParam == DEST_REV_MIX)       chunkRevMixMod += modVal;
                    else if (tracks[t].lfo1Slots[s].destParam == DEST_DEL_MIX)  chunkDelMixMod += modVal;
                    else if (tracks[t].lfo1Slots[s].destParam == DEST_SAT_MIX)  chunkSatMixMod += modVal;
                    else if (tracks[t].lfo1Slots[s].destParam == DEST_PAN_MIX)  chunkPanMixMod += modVal;
                }
                if (tracks[t].lfo2Slots[s].destType == 2) {
                    float modVal = g_globalLFOValues[t][1] * (tracks[t].lfo2Slots[s].depth / 99.0f);
                    if (tracks[t].lfo2Slots[s].destParam == DEST_REV_MIX)       chunkRevMixMod += modVal;
                    else if (tracks[t].lfo2Slots[s].destParam == DEST_DEL_MIX)  chunkDelMixMod += modVal;
                    else if (tracks[t].lfo2Slots[s].destParam == DEST_SAT_MIX)  chunkSatMixMod += modVal;
                    else if (tracks[t].lfo2Slots[s].destParam == DEST_PAN_MIX)  chunkPanMixMod += modVal;
                }
            }
        }
        
        for (int t = 0; t < 8; ++t) {
            const Track& trk = tracks[t];
            int currentStepIdx = (trk.localTick / 6) % trk.stepLength;
            if (currentStepIdx < 0) currentStepIdx = 0;
            const Step& step = trk.steps[currentStepIdx];
            TrackInsertParams insert;
            insert.type=std::clamp(trk.trackFxType,(int)TRACK_FX_NONE,(int)TRACK_FX_REVERB);
            if (insert.type==TRACK_FX_NONE) {
                g_trackInsertFX[t].setParameters(insert,(float)g_sampleRate);
                continue;
            }
            float modComb[5]={};
            float modForm[5]={};
            float modVerb[5]={};

            float modTapeMem = 0.0f;
            float modTapeHds = 0.0f;
            float modTapeSpr = 0.0f;
            float modTapeSpd = 0.0f;
            float modTapeTet = 0.0f;
            float modTapeDrf = 0.0f;
            float modTapeDrt = 0.0f;
            float modTapeFdb = 0.0f;
            float modTapeFsp = 0.0f;
            float modTapeFsc = 0.0f;
            float modTapeFrz = 0.0f;
            float modTapeSmr = 0.0f;
            float modTapeSms = 0.0f;
            float modTapeMix = 0.0f;

            for (int srcTrkIdx = 0; srcTrkIdx < 8; ++srcTrkIdx) {
                const Track& srcTrk = tracks[srcTrkIdx];
                for (int s = 0; s < 3; ++s) {
                    {
                        const ModSlot& m = srcTrk.lfo1Slots[s];
                        if (m.destType == 1 && m.destTrack == t) {
                            float modVal = g_globalLFOValues[srcTrkIdx][0] * (m.depth / 99.0f);
                            if (m.destParam >= DEST_COMB_TUNE && m.destParam <= DEST_COMB_MIX)
                                modComb[m.destParam-DEST_COMB_TUNE] += modVal * 99.0f;
                            else if (m.destParam >= DEST_FORM_VOWEL && m.destParam <= DEST_FORM_MIX)
                                modForm[m.destParam-DEST_FORM_VOWEL] += modVal * 99.0f;
                            else if (m.destParam >= DEST_VERB_SIZE && m.destParam <= DEST_VERB_MIX)
                                modVerb[m.destParam-DEST_VERB_SIZE] += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_MEM)        modTapeMem += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_HDS)   modTapeHds += modVal * 3.0f;
                            else if (m.destParam == DEST_TAPE_SPR)   modTapeSpr += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_SPD)   modTapeSpd += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_TET)   modTapeTet += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_DRF)   modTapeDrf += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_DRT)   modTapeDrt += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FDB)   modTapeFdb += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FSP)   modTapeFsp += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FSC)   modTapeFsc += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FRZ)   modTapeFrz += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_SMR)   modTapeSmr += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_SMS)   modTapeSms += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_MIX)   modTapeMix += modVal * 99.0f;
                        }
                    }
                    {
                        const ModSlot& m = srcTrk.lfo2Slots[s];
                        if (m.destType == 1 && m.destTrack == t) {
                            float modVal = g_globalLFOValues[srcTrkIdx][1] * (m.depth / 99.0f);
                            if (m.destParam >= DEST_COMB_TUNE && m.destParam <= DEST_COMB_MIX)
                                modComb[m.destParam-DEST_COMB_TUNE] += modVal * 99.0f;
                            else if (m.destParam >= DEST_FORM_VOWEL && m.destParam <= DEST_FORM_MIX)
                                modForm[m.destParam-DEST_FORM_VOWEL] += modVal * 99.0f;
                            else if (m.destParam >= DEST_VERB_SIZE && m.destParam <= DEST_VERB_MIX)
                                modVerb[m.destParam-DEST_VERB_SIZE] += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_MEM)        modTapeMem += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_HDS)   modTapeHds += modVal * 3.0f;
                            else if (m.destParam == DEST_TAPE_SPR)   modTapeSpr += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_SPD)   modTapeSpd += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_TET)   modTapeTet += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_DRF)   modTapeDrf += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_DRT)   modTapeDrt += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FDB)   modTapeFdb += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FSP)   modTapeFsp += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FSC)   modTapeFsc += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_FRZ)   modTapeFrz += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_SMR)   modTapeSmr += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_SMS)   modTapeSms += modVal * 99.0f;
                            else if (m.destParam == DEST_TAPE_MIX)   modTapeMix += modVal * 99.0f;
                        }
                    }
                }
            }

            s_finalMem[t]  = std::clamp((int)(GetParam(step.params.tapeMemory,     tracks[t].tapeMemory)    + modTapeMem), 0, 99);
            s_finalHds[t]  = std::clamp((int)(GetParam(step.params.tapeHeads,      tracks[t].tapeHeads)     + modTapeHds), 1, 4);
            s_finalSpr[t]  = std::clamp((int)(GetParam(step.params.tapeSpread,     tracks[t].tapeSpread)    + modTapeSpr), 0, 99);
            s_finalSpd[t]  = std::clamp((int)(GetParam(step.params.tapeSpeed,      tracks[t].tapeSpeed)     + modTapeSpd), 0, 99);
            s_finalTet[t]  = std::clamp((int)(GetParam(step.params.tapeTether,     tracks[t].tapeTether)    + modTapeTet), 0, 99);
            s_finalDrf[t]  = std::clamp((int)(GetParam(step.params.tapeDrift,      tracks[t].tapeDrift)     + modTapeDrf), 0, 99);
            s_finalDrt[t]  = std::clamp((int)(GetParam(step.params.tapeDriftRate,  tracks[t].tapeDriftRate) + modTapeDrt), 0, 99);
            s_finalFdb[t]  = std::clamp((int)(GetParam(step.params.tapeFeedback,   tracks[t].tapeFeedback)  + modTapeFdb), 0, 99);
            s_finalFsp[t]  = std::clamp((int)(GetParam(step.params.tapeFbSpread,   tracks[t].tapeFbSpread)  + modTapeFsp), 0, 99);
            s_finalFsc[t]  = std::clamp((int)(GetParam(step.params.tapeFbSource,   tracks[t].tapeFbSource)  + modTapeFsc), 0, 99);
            s_finalFrz[t]  = std::clamp((int)(GetParam(step.params.tapeFreeze,     tracks[t].tapeFreeze)    + modTapeFrz), 0, 99);
            s_finalSmr[t]  = std::clamp((int)(GetParam(step.params.tapeSmearRate,  tracks[t].tapeSmearRate) + modTapeSmr), 0, 99);
            s_finalSms[t]  = std::clamp((int)(GetParam(step.params.tapeSmearSize,  tracks[t].tapeSmearSize) + modTapeSms), 0, 99);
            s_finalMix[t]  = std::clamp((int)(GetParam(step.params.tapeMix,        tracks[t].tapeMix)       + modTapeMix), 0, 99);

            insert.memory=s_finalMem[t];insert.heads=s_finalHds[t];insert.spread=s_finalSpr[t];
            insert.speed=s_finalSpd[t];insert.tether=s_finalTet[t];insert.drift=s_finalDrf[t];insert.driftRate=s_finalDrt[t];
            insert.tapeFeedback=s_finalFdb[t];insert.fbSpread=s_finalFsp[t];insert.fbSource=s_finalFsc[t];
            insert.freeze=s_finalFrz[t];insert.smearRate=s_finalSmr[t];insert.smearSize=s_finalSms[t];insert.tapeMix=s_finalMix[t];
            insert.combTune=std::clamp((int)(GetParam(step.params.fxCombTune,trk.fxCombTune)+modComb[0]),0,99);
            insert.combFeedback=std::clamp((int)(GetParam(step.params.fxCombFeedback,trk.fxCombFeedback)+modComb[1]),0,99);
            insert.combDamp=std::clamp((int)(GetParam(step.params.fxCombDamp,trk.fxCombDamp)+modComb[2]),0,99);
            insert.combDrive=std::clamp((int)(GetParam(step.params.fxCombDrive,trk.fxCombDrive)+modComb[3]),0,99);
            insert.combMix=std::clamp((int)(GetParam(step.params.fxCombMix,trk.fxCombMix)+modComb[4]),0,99);
            insert.formVowel=std::clamp((int)(GetParam(step.params.fxFormVowel,trk.fxFormVowel)+modForm[0]),0,99);
            insert.formShift=std::clamp((int)(GetParam(step.params.fxFormShift,trk.fxFormShift)+modForm[1]),0,99);
            insert.formReso=std::clamp((int)(GetParam(step.params.fxFormReso,trk.fxFormReso)+modForm[2]),0,99);
            insert.formDrive=std::clamp((int)(GetParam(step.params.fxFormDrive,trk.fxFormDrive)+modForm[3]),0,99);
            insert.formMix=std::clamp((int)(GetParam(step.params.fxFormMix,trk.fxFormMix)+modForm[4]),0,99);
            insert.verbSize=std::clamp((int)(GetParam(step.params.fxVerbSize,trk.fxVerbSize)+modVerb[0]),0,99);
            insert.verbDecay=std::clamp((int)(GetParam(step.params.fxVerbDecay,trk.fxVerbDecay)+modVerb[1]),0,99);
            insert.verbDamp=std::clamp((int)(GetParam(step.params.fxVerbDamp,trk.fxVerbDamp)+modVerb[2]),0,99);
            insert.verbDiffuse=std::clamp((int)(GetParam(step.params.fxVerbDiffuse,trk.fxVerbDiffuse)+modVerb[3]),0,99);
            insert.verbMix=std::clamp((int)(GetParam(step.params.fxVerbMix,trk.fxVerbMix)+modVerb[4]),0,99);
            g_trackInsertFX[t].setParameters(insert,(float)g_sampleRate);
        }

        // --- CHUNK-RATE MASTER PERFORMANCE FILTER UPDATE ---
        static int lastPerfCutoff = -1;
        static int lastPerfRes = -1;
        static int lastPerfType = -1;

        if (perfFilterCutoff != lastPerfCutoff || perfFilterResonance != lastPerfRes || perfFilterType != lastPerfType) {
            lastPerfCutoff = perfFilterCutoff;
            lastPerfRes = perfFilterResonance;
            lastPerfType = perfFilterType;

            float normCut = perfFilterCutoff / 99.0f;
            float finalCutoffHz = 15.0f + (normCut * normCut * normCut * normCut) * 15985.0f;
            float resNorm = perfFilterResonance / 99.0f;

            g_masterPerfFilterL.calculateCoefficients(finalCutoffHz, resNorm, (float)g_sampleRate);
            g_masterPerfFilterR.calculateCoefficients(finalCutoffHz, resNorm, (float)g_sampleRate);
        }

        // Rotate the sampled position so periodic per-voice work isn't always
        // missed by the estimated section breakdown.
        static uint32_t profilePhase = 0;
        const ma_uint32 profileAt = profilePhase++ % chunkSize;
        for (ma_uint32 i = 0; i < chunkSize; ++i) {
            ma_uint32 outIdx = samplesProcessed + i;
            // Estimate section costs from one sample per chunk. Overall CPU
            // and deadline meters still time the complete callback exactly.
            // Sampling avoids six clock queries for every audio sample.
            const bool profileSample = (i == profileAt);

            if (g_externalMidiStartTriggered.exchange(false, std::memory_order_acq_rel)) {
                g_currentTick = -1;
                isPlaying = true;
            }
            if (g_externalMidiStopTriggered.exchange(false, std::memory_order_acq_rel)) {
                isPlaying = false;
            }

            if (isPlaying) {
                bool tickTriggered = false;
                int masterTicksLimit = (masterLength == 0) ? 192 : (masterLength * 6);

                if (g_useExternalMidiClock.load(std::memory_order_relaxed)) {
                    int queued = g_externalMidiTicksQueued.load(std::memory_order_relaxed);
                    if (queued > 0) {
                        g_externalMidiTicksQueued.fetch_sub(1, std::memory_order_relaxed);
                        if (g_currentTick == -1) {
                            g_currentTick = 0;
                            g_tickSampleAccumulator = 0;
                        } else {
                            g_currentTick = (g_currentTick + 1) % masterTicksLimit;
                        }
                        tickTriggered = true;
                    }
                } else {
                    if (g_currentTick == -1) {
                        g_currentTick = 0;
                        g_tickSampleAccumulator = 0;
                        tickTriggered = true;
                    } else {
                        g_tickSampleAccumulator++;
                        if (g_tickSampleAccumulator >= samplesPerTick) {
                            g_tickSampleAccumulator = 0;
                            g_currentTick = (g_currentTick + 1) % masterTicksLimit;
                            tickTriggered = true;
                        }
                    }
                }

                if (tickTriggered) {
                    // A knob turn should be audible now rather than at the next
                    // bar, so a dirty flag re-renders every track on this tick.
                    bool chaosDirty = g_chaosDirty.exchange(false);

                    for (int t = 0; t < 8; ++t) {
                        int nextTick = (tracks[t].localTick + 1) % (tracks[t].stepLength * 6);
                        if (nextTick == 0 && tracks[t].localTick >= 0) {
                            g_trackBarCount[t]++;
                            g_chaosBar[t]++;
                            // Rendering exactly on the wrap means no step is
                            // rewritten while the scan below is mid-bar on it.
                            ChaosRenderTrack(t, g_chaosBar[t]);
                        } else if (chaosDirty) {
                            ChaosRenderTrack(t, g_chaosBar[t]);
                        }
                        tracks[t].localTick = nextTick;
                    }

                    if (g_currentTick == 0) {
                        if (queuedPattern != -1) {
                            SwitchPattern(queuedPattern);
                            queuedPattern = -1;
                            for (int t = 0; t < 8; ++t) {
                                tracks[t].localTick = -1;
                                g_trackBarCount[t] = 0;
                                g_chaosBar[t] = 0; // a new pattern starts its own evolution
                            }
                        } else if (masterLength > 0) {
                            for (int t = 0; t < 8; ++t) {
                                tracks[t].localTick = -1;
                                g_trackBarCount[t] = 0;
                                // The master loop force-restarts every track, so
                                // it is a bar boundary too. Counting it here is
                                // what puts a fresh variation at the top of the
                                // pattern rather than only halfway through it.
                                g_chaosBar[t]++;
                                ChaosRenderTrack(t, g_chaosBar[t]);
                            }
                        }
                    }
                }

                playhead = (tracks[selectedTrack].localTick / 6) % tracks[selectedTrack].stepLength;

                if (tickTriggered) {
                    for (int t = 0; t < 8; ++t) {
                        if (tracks[t].muted) continue;

                        for (int s = 0; s < tracks[t].stepLength; ++s) {
                            const Step& step = tracks[t].steps[s];
                            int triggerTick = (s * 6 + step.microtiming + ((s % 2 == 1) ? (tracks[t].swing * 5) / 99 : 0));
                            int localLengthTicks = tracks[t].stepLength * 6;
                            
                            triggerTick = triggerTick % localLengthTicks;
                            if (triggerTick < 0) triggerTick += localLengthTicks;

                            if (triggerTick == tracks[t].localTick) {
                                g_activeRetrigs[t].remainingTriggers = 0;
                                if (step.velocity > 0 && step.note >= 0) { // Changed Note String check to quick Integer sentinel check
                                    int cycleLength = 1;
                                    for (int c = 0; c < 8; ++c) {
                                        if (step.condMask & (1 << (8 + c))) {
                                            cycleLength = c + 1;
                                            break;
                                        }
                                    }
                                    int currentCycleIdx = g_trackBarCount[t] % cycleLength;
                                    bool maskActive = (step.condMask & (1 << currentCycleIdx)) != 0;

                                    if (maskActive) {
                                        int midiNoteRoot = step.note; // Directly read the raw integer (NoteToMidi call removed!)
                                        // Tracks pinned to their own key ignore the
                                        // global transpose, so drums stay put while
                                        // the melodic parts move.
                                        if (midiNoteRoot >= 0 && tracks[t].keyScope == 0 && g_globalTranspose != 0) {
                                            midiNoteRoot = std::clamp(midiNoteRoot + g_globalTranspose, 0, 127);
                                        }
                                        if (midiNoteRoot >= 0) {
                                            // Fixed stack buffer: no heap in audio callback
                                            int midiNotesToTrigger[4];
                                            int noteCount = 0;
                                            midiNotesToTrigger[noteCount++] = midiNoteRoot;

                                            if (step.chordType > 0) {
                                                // Indexed by chordType 1..6: maj, min, sus4, dom7, maj7, min7
                                                static const int kChordOffsets[7][3] = {
                                                    {0, 0, 0},
                                                    {4, 7, 0},
                                                    {3, 7, 0},
                                                    {5, 7, 0},
                                                    {4, 7, 10},
                                                    {4, 7, 11},
                                                    {3, 7, 10}
                                                };
                                                static const int kChordOffsetCounts[7] = {0, 2, 2, 2, 3, 3, 3};
                                                int ct = step.chordType;
                                                if (ct >= 1 && ct <= 6) {
                                                    for (int i = 0; i < kChordOffsetCounts[ct] && noteCount < 4; ++i) {
                                                        midiNotesToTrigger[noteCount++] = midiNoteRoot + kChordOffsets[ct][i];
                                                    }
                                                }
                                            } else {
                                                for (int k = 0; k < 3 && noteCount < 4; ++k) {
                                                    if (step.chordNotes[k] >= 0) {
                                                        int chordMidi = step.chordNotes[k];
                                                        // Same global transpose as the root so custom
                                                        // chords move with the melodic parts.
                                                        if (tracks[t].keyScope == 0 && g_globalTranspose != 0) {
                                                            chordMidi = std::clamp(chordMidi + g_globalTranspose, 0, 127);
                                                        }
                                                        midiNotesToTrigger[noteCount++] = chordMidi;
                                                    }
                                                }
                                            }
                                            
                                            int depth = (step.params.pitchSweepDepth == -1) ? tracks[t].pitchSweepDepth : step.params.pitchSweepDepth;
                                            int time = (step.params.pitchSweepTime == -1) ? tracks[t].pitchSweepTime : step.params.pitchSweepTime;
                                            int glide = (step.params.glideTime == -1) ? tracks[t].glideTime : step.params.glideTime; // Resolve Glide Time

                                            int finalPolyMode = GetParam(step.params.polyMode, tracks[t].polyMode);
                                            if (finalPolyMode < 1) finalPolyMode = 1;
                                            if (finalPolyMode > 4) finalPolyMode = 4;

                                            int notesCount = std::min(noteCount, finalPolyMode);
                                            int samplerRetrigVoice = 0;

                                            for (int n = 0; n < notesCount; ++n) {
                                                int midiNote = midiNotesToTrigger[n];
                                                float freq = 440.0f * powf(2.0f, (midiNote - 69.0f) / 12.0f);

                                                if (tracks[t].engineType == ENGINE_SYNTH) {
                                                    int targetIdx = StealSynthVoice(t, finalPolyMode);

                                                    if (g_trackVoices[t][targetIdx].active) {
                                                        g_trackVoices[t][targetIdx].Choke();
                                                    }
                                                    g_trackVoices[t][targetIdx].Trigger(freq, depth, time, step.velocity, true, step.noteLength, glide,
                                                        ResolveTrackAlgorithm(tracks[t], step.params) == ALGO_PERC);
                                                    g_trackVoiceIndex[t] = (targetIdx + 1) % finalPolyMode;
                                                } else if (tracks[t].engineType == ENGINE_SAMPLER) {
                                                    int slot = GetParam(step.params.sampleSlot, tracks[t].sampleSlot);
                                                    const int16_t* buffer = g_samplePool[slot].pcmData.data();
                                                    uint32_t length = (uint32_t)g_samplePool[slot].pcmData.size();
                                                    int sliceIdx = SamplerSliceForNote(t, midiNote, &step.params);
                                                    float noteOffset = (sliceIdx >= 0) ? 0.0f : (float)(midiNote - 60);

                                                    int targetIdx = StealSamplerVoice(t, finalPolyMode);

                                                    if (g_samplerVoices[t][targetIdx].active) {
                                                        g_samplerVoices[t][targetIdx].Choke();
                                                    }
                                                    g_samplerVoices[t][targetIdx].Trigger(buffer, length, noteOffset, (float)tracks[t].fine2, depth, time, step.velocity, true, step.noteLength, sliceIdx);
                                                    g_samplerVoiceIndex[t] = (targetIdx + 1) % finalPolyMode;
                                                    if (n == 0) samplerRetrigVoice = targetIdx;
                                                }
                                            }

                                            if (step.retrigger > 1) {
                                                ActiveRetrig& ar = g_activeRetrigs[t];
                                                ar.midiNote = midiNoteRoot;
                                                ar.remainingTriggers = step.retrigger - 1;
                                                ar.sampleInterval = samplesPerStep / step.retrigger;
                                                ar.sampleCounter = 0;
                                                ar.velocity = step.velocity;
                                                ar.voiceIndex = samplerRetrigVoice;
                                                ar.polyMode = finalPolyMode;
                                                ar.samplesLeftInStep = samplesPerStep;
                                            } else {
                                                g_activeRetrigs[t].remainingTriggers = 0;
                                            }
                                        }
                                    }
                                } else if (step.velocity == 0 && step.note >= 0) { // Changed String check to Integer sentinel check
                                    if (tracks[t].engineType == ENGINE_SYNTH) {
                                        for (int v = 0; v < 4; ++v) {
                                            if (g_trackVoices[t][v].triggeredBySequencer) {
                                                g_trackVoices[t][v].Release();
                                            }
                                        }
                                    } else if (tracks[t].engineType == ENGINE_SAMPLER) {
                                        for (int v = 0; v < 4; ++v) {
                                            if (g_samplerVoices[t][v].triggeredBySequencer) {
                                                g_samplerVoices[t][v].Release();
                                            }
                                        }
                                    }
                                    g_activeRetrigs[t].remainingTriggers = 0;
                                }
                            }
                        }
                    }
                }

                for (int t = 0; t < 8; ++t) {
                    ActiveRetrig& ar = g_activeRetrigs[t];
                    if (ar.remainingTriggers > 0 && !tracks[t].muted) {
                        if (ar.samplesLeftInStep > 0)
                            ar.samplesLeftInStep--;
                        else
                            ar.remainingTriggers = 0;

                        ar.sampleCounter++;
                        if (ar.remainingTriggers > 0 && ar.sampleCounter >= ar.sampleInterval) {
                            ar.sampleCounter = 0;
                            ar.remainingTriggers--;

                            if (ar.midiNote >= 0) {
                                float freq = 440.0f * powf(2.0f, (ar.midiNote - 69.0f) / 12.0f);
                                int currentStepIdx = (tracks[t].localTick / 6) % tracks[t].stepLength;
                                const Step& step = tracks[t].steps[currentStepIdx];
                                int depth = (step.params.pitchSweepDepth == -1) ? tracks[t].pitchSweepDepth : step.params.pitchSweepDepth;
                                int time = (step.params.pitchSweepTime == -1) ? tracks[t].pitchSweepTime : step.params.pitchSweepTime;
                                int glide = (step.params.glideTime == -1) ? tracks[t].glideTime : step.params.glideTime; // Resolve Glide Time

                                int retrigPoly = ar.polyMode;
                                if (retrigPoly < 1) retrigPoly = 1;
                                if (retrigPoly > 4) retrigPoly = 4;

                                if (tracks[t].engineType == ENGINE_SYNTH) {
                                    int targetIdx = StealSynthVoice(t, retrigPoly);
                                    g_trackVoices[t][targetIdx].Release();
                                    g_trackVoices[t][targetIdx].Trigger(freq, depth, time, ar.velocity, true, 0, glide,
                                        ResolveTrackAlgorithm(tracks[t], step.params) == ALGO_PERC);
                                    g_trackVoiceIndex[t] = (targetIdx + 1) % retrigPoly;
                                } else if (tracks[t].engineType == ENGINE_SAMPLER) {
                                    int slot = (step.params.sampleSlot == -1) ? tracks[t].sampleSlot : step.params.sampleSlot;
                                    const int16_t* buffer = g_samplePool[slot].pcmData.data();
                                    uint32_t length = (uint32_t)g_samplePool[slot].pcmData.size();
                                    int sliceIdx = SamplerSliceForNote(t, ar.midiNote, &step.params);
                                    float noteOffset = (sliceIdx >= 0) ? 0.0f : (float)(ar.midiNote - 60);

                                    int targetIdx = ar.voiceIndex;
                                    if (targetIdx < 0) targetIdx = 0;
                                    if (targetIdx > 3) targetIdx = 3;

                                    g_samplerVoices[t][targetIdx].Trigger(buffer, length, noteOffset, (float)tracks[t].fine2, depth, time, ar.velocity, true, 0, sliceIdx);
                                    g_samplerVoices[t][targetIdx].gateTimerSamples = ar.samplesLeftInStep;
                                    g_samplerVoices[t][targetIdx].useGateTimer = true;
                                }
                            }
                        }
                    }
                }
            } else {
                g_tickSampleAccumulator = 0;
                g_currentTick = -1;
                for (int t = 0; t < 8; ++t) {
                    tracks[t].localTick = -1;
                    g_trackBarCount[t] = 0;
                    g_chaosBar[t] = 0;
                }
            }

            float masterDryMono = 0.0f;
            float delaySendBusMono = 0.0f;
            float satSendBusMono = 0.0f;
            float reverbSendBusMono = 0.0f;
            float autoPanSendBusMono = 0.0f;

            int soundingTracks = 0;
            int activeVoices = 0;
            float trackDry[8] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

            std::chrono::high_resolution_clock::time_point tVoice0;
            if (profileSample) tVoice0 = std::chrono::high_resolution_clock::now();
            for (int t = 0; t < 8; ++t) {
                if (tracks[t].muted) {
                    for (int v = 0; v < 4; ++v) {
                        g_trackVoices[t][v].Release();
                        g_samplerVoices[t][v].Release();
                    }
                    continue;
                }

                if (tracks[t].engineType == ENGINE_USB) {
                    float inL = 0.0f, inR = 0.0f;
                    if (pInputF && g_usbCaptureLive) {
                        inL = pInputF[2 * outIdx];
                        inR = pInputF[2 * outIdx + 1];
                    }
                    trackDry[t] = UsbProcess(t, inL, inR);
                    soundingTracks++;
                    continue;
                }

                float trackSampleSum = 0.0f;
                int trackVoicesSounding = 0;
                for (int v = 0; v < 4; ++v) {
                    if (tracks[t].engineType == ENGINE_SYNTH) {
                        SynthVoice& vo = g_trackVoices[t][v];
                        bool sounding = vo.choking
                            || vo.stage1 != SynthVoice::ENV1_IDLE
                            || vo.stage2 != SynthVoice::ENV2_IDLE
                            || vo.noiseStage != SynthVoice::NOISE_IDLE
                            || vo.filterStage != SynthVoice::FLT_IDLE;
                        if (!sounding) continue;
                        if (vo.active && vo.stage1 != SynthVoice::ENV1_IDLE) trackVoicesSounding++;
                        trackSampleSum += vo.Process(t);
                    } else if (tracks[t].engineType == ENGINE_SAMPLER) {
                        SamplerVoice& vo = g_samplerVoices[t][v];
                        if (!vo.active && !vo.choking) continue;
                        if (vo.stage == SamplerVoice::ENV_IDLE && !vo.choking) continue;
                        if (vo.active && vo.stage != SamplerVoice::ENV_IDLE) trackVoicesSounding++;
                        trackSampleSum += vo.Process(t);
                    }
                }
                activeVoices += trackVoicesSounding;
                if (trackVoicesSounding > 0) soundingTracks++;
                trackDry[t] = trackSampleSum * 0.25f;
            }
            if (profileSample) {
                const auto tVoice1 = std::chrono::high_resolution_clock::now();
                accVoiceSec += std::chrono::duration<double>(tVoice1 - tVoice0).count() * chunkSize;
            }

            std::chrono::high_resolution_clock::time_point tTape0;
            if (profileSample) tTape0 = std::chrono::high_resolution_clock::now();
            for (int t = 0; t < 8; ++t) {
                if (tracks[t].muted) continue;

                int currentStepIdx = (tracks[t].localTick / 6) % tracks[t].stepLength;
                if (currentStepIdx < 0) currentStepIdx = 0;
                const Step& step = tracks[t].steps[currentStepIdx];

                const float processedSum = g_trackInsertFX[t].process(trackDry[t],g_trackTapeFX[t],(float)g_sampleRate);

                masterDryMono += processedSum;

                int delSendVal = GetParam(step.params.delaySend, tracks[t].delaySend);
                float delSendNorm = (float)delSendVal / 99.0f;
                delaySendBusMono += processedSum * delSendNorm;

                int satSendVal = GetParam(step.params.saturationSend, tracks[t].saturationSend);
                float satSendNorm = (float)satSendVal / 99.0f;
                satSendBusMono += processedSum * satSendNorm;

                int revSendVal = GetParam(step.params.reverbSend, tracks[t].reverbSend);
                float revSendNorm = (float)revSendVal / 99.0f;
                reverbSendBusMono += processedSum * revSendNorm;

                int panSendVal = GetParam(step.params.autoPanSend, tracks[t].autoPanSend);
                float panSendNorm = (float)panSendVal / 99.0f;
                autoPanSendBusMono += processedSum * panSendNorm;
            }
            if (profileSample) {
                const auto tTape1 = std::chrono::high_resolution_clock::now();
                accTapeSec += std::chrono::duration<double>(tTape1 - tTape0).count() * chunkSize;
            }

            // --- MASTER HEADROOM ---
                        // A fixed 0.35 was fine for one track and hopeless for eight:
                        // the sum grew with track count until the limiter was pinned
                        // permanently, which is exactly the state chaos puts you in.
                        // Scaling by the square root of the number of tracks actually
                        // sounding keeps the perceived level roughly constant as
                        // density rises, and leaves a solo track exactly where it was.
                        constexpr float kMasterScaleBase = 0.35f;
                        static float s_masterScale = kMasterScaleBase;
                        float targetMasterScale = kMasterScaleBase / sqrtf((float)std::max(1, soundingTracks));
                        // Roughly 100 ms, slow enough that the level change is not
                        // heard as pumping when a part drops in or out.
                        s_masterScale += 0.00023f * (targetMasterScale - s_masterScale);
                        const float kMasterScale = s_masterScale;

                        float masterL = masterDryMono * kMasterScale;
                        float masterR = masterDryMono * kMasterScale;

                        float delaySendL = delaySendBusMono * kMasterScale;
                        float delaySendR = delaySendBusMono * kMasterScale;

                        float satSendL = satSendBusMono * kMasterScale;
                        float satSendR = satSendBusMono * kMasterScale;

                        float reverbSendL = reverbSendBusMono * kMasterScale;
                        float reverbSendR = reverbSendBusMono * kMasterScale;

                        float panSendL = autoPanSendBusMono * kMasterScale;
                        float panSendR = autoPanSendBusMono * kMasterScale;

            std::chrono::high_resolution_clock::time_point tFx0;
            if (profileSample) tFx0 = std::chrono::high_resolution_clock::now();
            // These four run as sends: mixNorm is deliberately 1.0 so process()
            // returns pure wet, which is then scaled by the global mix below.
            // That means their internal "mix <= 0" early-outs can never fire, so
            // all four used to run full DSP even with every mix at zero. The
            // decision has to be made here instead.
            float globalRevMix = std::clamp(((float)globalFX.reverbMix / 99.0f) + chunkRevMixMod, 0.0f, 1.0f);
            float reverbWetL = 0.0f;
            float reverbWetR = 0.0f;
            if (globalRevMix > 0.0f) {
                g_masterReverb.process(
                    reverbSendL, reverbSendR, reverbWetL, reverbWetR,
                    (float)globalFX.reverbDecay / 99.0f,
                    (float)globalFX.reverbSize / 99.0f,
                    (float)globalFX.reverbPredelay / 99.0f,
                    1.0f,
                    (float)g_sampleRate
                );
                reverbWetL *= globalRevMix;
                reverbWetR *= globalRevMix;
            }

            float globalDelayMixNorm = std::clamp(((float)globalFX.delayMix / 99.0f) + chunkDelMixMod, 0.0f, 1.0f);
            float delayWetL = 0.0f;
            float delayWetR = 0.0f;
            if (globalDelayMixNorm > 0.0f) {
                g_masterDelay.process(
                    delaySendL, delaySendR, delayWetL, delayWetR,
                    (float)globalFX.delayTime / 99.0f,
                    (float)globalFX.delayFeedback / 99.0f,
                    globalFX.delayPingPong,
                    1.0f,
                    (float)g_sampleRate
                );
                delayWetL *= globalDelayMixNorm;
                delayWetR *= globalDelayMixNorm;
            }

            float globalSatMixNorm = std::clamp(((float)globalFX.satMix / 99.0f) + chunkSatMixMod, 0.0f, 1.0f);
            float satWetL = 0.0f;
            float satWetR = 0.0f;
            if (globalSatMixNorm > 0.0f) {
                g_masterCompressor.process(
                    satSendL, satSendR, satWetL, satWetR,
                    (float)globalFX.satLevel / 99.0f,
                    (float)globalFX.satSymmetry / 99.0f,
                    (float)globalFX.satOverdrive / 99.0f,
                    1.0f,
                    (float)g_sampleRate
                );
                satWetL *= globalSatMixNorm;
                satWetR *= globalSatMixNorm;
            }

            float globalPanMix = std::clamp(((float)globalFX.autoPanMix / 99.0f) + chunkPanMixMod, 0.0f, 1.0f);
            float panWetL = 0.0f;
            float panWetR = 0.0f;
            if (globalPanMix > 0.0f) {
                g_masterTornado.process(
                    panSendL, panSendR, panWetL, panWetR,
                    (float)globalFX.autoPanTime / 99.0f,
                    (float)globalFX.autoPanFeedback / 99.0f,
                    (float)globalFX.autoPanWidth / 99.0f,
                    1.0f,
                    (float)g_sampleRate
                );
                panWetL *= globalPanMix;
                panWetR *= globalPanMix;
            }
            if (profileSample) {
                const auto tFx1 = std::chrono::high_resolution_clock::now();
                accFxSec += std::chrono::duration<double>(tFx1 - tFx0).count() * chunkSize;
            }

            // --- MASTER MIX SUM ---
            float finalL = masterL + reverbWetL + delayWetL + satWetL + panWetL;
            float finalR = masterR + reverbWetR + delayWetR + satWetR + panWetR;

            float outL = finalL;
            float outR = finalR;

            // --- MASTER BEAT REPEAT (MOMENTARY LOOPING) ---
            if (activeStutterKey >= 0 && activeStutterKey <= 7) {
                double beatLenSec = 60.0 / tempo;
                uint32_t samplesPerBeat = (uint32_t)(beatLenSec * g_sampleRate);
                uint32_t loopLen = (uint32_t)(stutterDivFactors[activeStutterKey] * samplesPerBeat);
                
                if (loopLen < 32) loopLen = 32;
                if (loopLen >= STUTTER_BUF_SIZE) loopLen = STUTTER_BUF_SIZE - 1;

                if (!g_lastStutterActive || activeStutterKey != g_lastStutterKey) {
                    if (!g_lastStutterActive) {
                        g_stutterCapturePtr = (g_stutterWritePtr >= loopLen) ?
                                              (g_stutterWritePtr - loopLen) :
                                              (g_stutterWritePtr + STUTTER_BUF_SIZE - loopLen);
                    }
                    g_stutterPlayhead = 0.0f;
                    g_lastStutterActive = true;
                    g_lastStutterKey = activeStutterKey;
                }

                uint32_t readIdx = (g_stutterCapturePtr + (uint32_t)g_stutterPlayhead) % STUTTER_BUF_SIZE;
                outL = g_stutterBufferL[readIdx];
                outR = g_stutterBufferR[readIdx];

                g_stutterPlayhead += 1.0f;
                if (g_stutterPlayhead >= (float)loopLen) {
                    g_stutterPlayhead = 0.0f;
                }
            } else {
                g_stutterBufferL[g_stutterWritePtr] = finalL;
                g_stutterBufferR[g_stutterWritePtr] = finalR;
                g_stutterWritePtr = (g_stutterWritePtr + 1) % STUTTER_BUF_SIZE;
                
                g_lastStutterActive = false;
                g_lastStutterKey = -1;
            }

            // --- MASTER PERFORMANCE FILTER ---
            if (perfFilterCutoff < 99 || perfFilterType != 0) {
                outL = g_masterPerfFilterL.process(outL, perfFilterType);
                outR = g_masterPerfFilterR.process(outR, perfFilterType);
            }

            // --- MASTER LIMITER ---
            // The old version applied the soft knee to each sample directly. A
            // memoryless waveshaper is a distortion unit: the curve reshapes the
            // waveform itself and generates harmonics that move with the signal,
            // which is the grind heard as soon as the mix crosses the threshold.
            // Here the same knee only decides how much gain to ask for; that gain
            // is then smoothed with a fast attack and slow release and applied to
            // both channels, so loud passages are turned down instead of reshaped.
            float peak = std::max(std::abs(outL), std::abs(outR));
            if (peak > blockMasterPeak) blockMasterPeak = peak;
            if (activeVoices > blockActiveVoices) blockActiveVoices = activeVoices;

            float targetGain = 1.0f;
            if (peak > kLimitThreshold) {
                float excess = peak - kLimitThreshold;
                float knee = kLimitThreshold + (1.0f - kLimitThreshold) * tanhf(excess / (1.0f - kLimitThreshold));
                targetGain = knee / peak;
            }

            // Clamp down immediately, recover gently, so the gain change itself
            // stays well below audio rate and does not become modulation.
            float coef = (targetGain < s_limiterGain) ? kLimitAttack : kLimitRelease;
            s_limiterGain += coef * (targetGain - s_limiterGain);

            outL *= s_limiterGain;
            outR *= s_limiterGain;

            if (s_limiterGain < blockMinGain) blockMinGain = s_limiterGain;

            // Backstop for transients faster than the attack time.
            pOutputF[2 * outIdx]     = std::clamp(outL, -1.0f, 1.0f);
            pOutputF[2 * outIdx + 1] = std::clamp(outR, -1.0f, 1.0f);

        } // End of i (chunkSize) loop

        samplesProcessed += chunkSize;
    } // End of while loop

    // --- LEVEL METERING ---
    // Peak falls back slowly so a transient stays readable on a 30 Hz display.
    if (blockMasterPeak > g_masterPeak) g_masterPeak = blockMasterPeak;
    else g_masterPeak *= 0.92f;

    float blockReduction = 1.0f - blockMinGain;
    if (blockReduction > g_limiterReduction) g_limiterReduction = blockReduction;
    else g_limiterReduction *= 0.92f;

    g_activeVoiceCount = blockActiveVoices;

    auto endTime = std::chrono::high_resolution_clock::now();
    double elapsedSec = std::chrono::duration<double>(endTime - startTime).count();
    double expectedSec = (double)frameCount / g_sampleRate;
    float instantCpu = (float)((elapsedSec / expectedSec) * 100.0);

    // No clamp. The old meter capped at 100 and then smoothed over roughly
    // twenty callbacks, so an overrun could never reach the display, which is
    // why a broken-sounding mix still read as comfortable.
    static float s_smoothedCpu = 0.0f;
    s_smoothedCpu += 0.05f * (instantCpu - s_smoothedCpu);
    g_audioCpuLoad = s_smoothedCpu;

    static float s_smoothVoices = 0.0f;
    static float s_smoothTape = 0.0f;
    static float s_smoothFx = 0.0f;
    float invBudget = (expectedSec > 0.0) ? (float)(100.0 / expectedSec) : 0.0f;
    s_smoothVoices += 0.05f * ((float)accVoiceSec * invBudget - s_smoothVoices);
    s_smoothTape   += 0.05f * ((float)accTapeSec  * invBudget - s_smoothTape);
    s_smoothFx     += 0.05f * ((float)accFxSec    * invBudget - s_smoothFx);
    g_audioCpuVoices = s_smoothVoices;
    g_audioCpuTape   = s_smoothTape;
    g_audioCpuFx     = s_smoothFx;

    if (instantCpu >= 100.0f) g_audioDeadlineMisses++;

    // Peak-hold, decayed once a second so it tracks the recent worst case.
    static double s_peakWindowSec = 0.0;
    static float s_peakAccum = 0.0f;
    if (instantCpu > s_peakAccum) s_peakAccum = instantCpu;
    s_peakWindowSec += expectedSec;
    if (s_peakWindowSec >= 1.0) {
        g_audioCpuPeak = s_peakAccum;
        s_peakAccum = 0.0f;
        s_peakWindowSec = 0.0;
    } else if (s_peakAccum > g_audioCpuPeak) {
        g_audioCpuPeak = s_peakAccum;
    }
}
// ==========================================
// PUBLIC CONTROLLER INTERFACE
// ==========================================
static void RefreshUsbCaptureDevicesInternal() {
    g_usbCaptures.clear();
    if (!g_maContextInit) return;

    ma_device_info* pPlayback = nullptr;
    ma_uint32 playbackCount = 0;
    ma_device_info* pCapture = nullptr;
    ma_uint32 captureCount = 0;
    if (ma_context_get_devices(&g_maContext, &pPlayback, &playbackCount, &pCapture, &captureCount) != MA_SUCCESS)
        return;

    g_usbCaptures.reserve(captureCount);
    for (ma_uint32 i = 0; i < captureCount; ++i) {
        UsbCaptureDev d;
        d.id = pCapture[i].id;
        d.name = pCapture[i].name;
        if (d.name.empty()) d.name = "CAPTURE " + std::to_string((int)i);
        g_usbCaptures.push_back(d);
    }
    if (g_usbCaptureRequested < 0) g_usbCaptureRequested = 0;
    if (!g_usbCaptures.empty() && g_usbCaptureRequested >= (int)g_usbCaptures.size())
        g_usbCaptureRequested = (int)g_usbCaptures.size() - 1;
}

static double s_fxInitedRate = 0.0;
static void EnsureFxRate() {
    if (s_fxInitedRate == g_sampleRate && s_fxInitedRate > 0.0) return;
    s_fxInitedRate = g_sampleRate;
    g_masterDelay.init((float)g_sampleRate);
    g_masterReverb.init((float)g_sampleRate);
    g_masterTornado.init((float)g_sampleRate);
}

static bool OpenAudioDeviceOnce(bool duplex, int captureIdx, ma_uint32 rate, ma_uint32 period,
                                bool alsaNoMMap, bool alsaNoAutoResample) {
    ma_device_config deviceConfig = ma_device_config_init(duplex ? ma_device_type_duplex : ma_device_type_playback);
    deviceConfig.playback.format   = ma_format_f32;
    deviceConfig.playback.channels = 2;
    deviceConfig.sampleRate        = rate;
    deviceConfig.dataCallback      = ma_audio_callback;
    deviceConfig.periodSizeInFrames = period;
    deviceConfig.periodSizeInMilliseconds = 0;
    deviceConfig.periods = duplex ? 4 : 3;
    deviceConfig.resampling.linear.lpfOrder = 8;
#if defined(__APPLE__)
    deviceConfig.coreaudio.allowNominalSampleRateChange = MA_TRUE;
#endif
#if defined(__linux__)
    deviceConfig.alsa.noMMap = alsaNoMMap ? MA_TRUE : MA_FALSE;
    deviceConfig.alsa.noAutoResample = alsaNoAutoResample ? MA_TRUE : MA_FALSE;
#endif

    if (duplex) {
        deviceConfig.capture.format   = ma_format_f32;
        deviceConfig.capture.channels = 2;
        if (captureIdx >= 0 && captureIdx < (int)g_usbCaptures.size()) {
            deviceConfig.capture.pDeviceID = &g_usbCaptures[captureIdx].id;
        }
    }

    ma_context* ctx = g_maContextInit ? &g_maContext : nullptr;
    ma_result initResult = ma_device_init(ctx, &deviceConfig, &g_audioDevice);
    if (initResult != MA_SUCCESS) {
        fprintf(stderr, "[AUDIO] init failed (%s), rate=%u duplex=%d\n",
                ma_result_description(initResult), rate, duplex);
        return false;
    }

    // Sample rate is known after init; allocate FX before the callback can run.
    if (g_audioDevice.sampleRate != 0)
        g_sampleRate = (double)g_audioDevice.sampleRate;
    if (g_fmPlusTablesReady) g_fmPlusKernel.prepare(g_sampleRate);
    g_audioPeriodFrames = g_audioDevice.playback.internalPeriodSizeInFrames;
    if (g_audioPeriodFrames == 0)
        g_audioPeriodFrames = period;
    EnsureFxRate();

    ma_result startResult = ma_device_start(&g_audioDevice);
    if (startResult != MA_SUCCESS) {
        fprintf(stderr, "[AUDIO] start failed (%s, %d), rate=%u duplex=%d\n",
                ma_result_description(startResult), (int)startResult, rate, duplex);
        ma_device_uninit(&g_audioDevice);
        return false;
    }
    g_audioInitialized = true;
    g_usbDuplexActive = duplex;
    g_usbCaptureLive = duplex;
    if (duplex) g_usbCaptureIndex = captureIdx;
    return true;
}

static bool OpenAudioDevice(bool duplex, int captureIdx) {
    if (duplex) {
        // Kept for Digitone USB revisit (Shift+T). Default playback does not
        // take this path.
        const ma_uint32 usbPeriod = 256;
#if defined(__linux__)
        if (OpenAudioDeviceOnce(true, captureIdx, 48000, usbPeriod, true, true))   return true;
        if (OpenAudioDeviceOnce(true, captureIdx, 48000, usbPeriod, true, false))  return true;
        if (OpenAudioDeviceOnce(true, captureIdx, 44100, usbPeriod, true, false))  return true;
#else
        if (OpenAudioDeviceOnce(true, captureIdx, 48000, usbPeriod, false, false)) return true;
        if (OpenAudioDeviceOnce(true, captureIdx, 44100, usbPeriod, false, false)) return true;
#endif
        return false;
    }

    // Playback: 44.1 kHz / 512 frames (~9% fewer samples than 48k).
    const ma_uint32 period = 512;
#if defined(__linux__)
    if (OpenAudioDeviceOnce(false, captureIdx, 44100, period, false, true))  return true;
    if (OpenAudioDeviceOnce(false, captureIdx, 44100, period, false, false)) return true;
    if (OpenAudioDeviceOnce(false, captureIdx, 48000, period, false, false)) return true;
#else
    if (OpenAudioDeviceOnce(false, captureIdx, 44100, period, false, false)) return true;
    if (OpenAudioDeviceOnce(false, captureIdx, 48000, period, false, false)) return true;
#endif
    return false;
}

static int g_audioPauseDepth = 0;

void PauseSeqAudio() {
    if (g_audioInitialized && g_audioPauseDepth++ == 0) {
        ma_device_stop(&g_audioDevice);
    }
}

void ResumeSeqAudio() {
    if (g_audioPauseDepth > 0 && --g_audioPauseDepth == 0 && g_audioInitialized) {
        ma_device_start(&g_audioDevice);
    }
}

int GetSeqAudioPauseDepth() {
    return g_audioPauseDepth;
}

static void CloseSeqAudioDevice() {
    if (g_audioInitialized) {
        ma_device_uninit(&g_audioDevice);
        g_audioInitialized = false;
    }
    g_usbDuplexActive = false;
    g_usbCaptureLive = false;
    // Device is gone — drop any outstanding pause depth so Resume cannot
    // start a destroyed handle after a USB reinit nested under a load.
    g_audioPauseDepth = 0;
}

static void ReinitAudioDevice(bool duplex, int captureIdx) {
    CloseSeqAudioDevice();
    if (OpenAudioDevice(duplex, captureIdx)) {
        EnsureFxRate();
        return;
    }
    // Duplex failed (missing capture, busy gadget): stay alive as playback-only.
    if (duplex && OpenAudioDevice(false, captureIdx))
        EnsureFxRate();
}

void InitAudioEngine() {
    InitVolumeCurve();
    InitSineLut();
    const char* privateTables=std::getenv("SOUNDBOY_FMPLUS_TABLES");
    if (privateTables && *privateTables)
        g_fmPlusTablesReady=FMPlus::LoadTables(privateTables,g_fmPlusTables);
    else
        g_fmPlusTablesReady=FMPlus::LoadTables("private/fmplus/tables.bin",g_fmPlusTables) ||
                            FMPlus::LoadTables("../private/fmplus/tables.bin",g_fmPlusTables);
#if defined(__linux__)
    // Prefer exclusive ALSA so Pi USB audio is not forced through PipeWire's
    // Pulse path (small quantum + 44.1→48 resample). Mac/Windows keep defaults.
    {
        const ma_backend backends[] = { ma_backend_alsa };
        if (ma_context_init(backends, 1, nullptr, &g_maContext) == MA_SUCCESS)
            g_maContextInit = true;
    }
#else
    if (ma_context_init(nullptr, 0, nullptr, &g_maContext) == MA_SUCCESS)
        g_maContextInit = true;
#endif
    RefreshUsbCaptureDevicesInternal();
    g_audioRequestApplied = true;
    g_audioRequestedDuplex = false;
    g_audioRequestedCapture = g_usbCaptureRequested;
    g_audioRequestedListCount = (int)g_usbCaptures.size();

    if (!OpenAudioDevice(false, g_usbCaptureRequested)) {
        fprintf(stderr, "[AUDIO] Playback device failed to open; continuing silent.\n");
    } else if (g_maContextInit) {
        // Startup only — never log from the callback.
        fprintf(stderr, "[AUDIO] backend=%s rate=%d period=%u\n",
                ma_get_backend_name(g_maContext.backend),
                (int)g_sampleRate,
                (unsigned)g_audioPeriodFrames);
    }
    EnsureFxRate();
}

void ShutdownAudioEngine() {
    CloseSeqAudioDevice();
    if (g_maContextInit) {
        ma_context_uninit(&g_maContext);
        g_maContextInit = false;
    }
    g_usbCaptures.clear();
}

void RefreshUsbCaptureDevices() {
    RefreshUsbCaptureDevicesInternal();
}

int GetUsbCaptureCount() {
    return (int)g_usbCaptures.size();
}

int GetUsbCaptureIndex() {
    return g_usbCaptureRequested;
}

void SetUsbCaptureIndex(int idx) {
    int count = (int)g_usbCaptures.size();
    if (count <= 0) {
        g_usbCaptureRequested = 0;
        return;
    }
    if (idx < 0) idx = count - 1;
    if (idx >= count) idx = 0;
    g_usbCaptureRequested = idx;
}

const char* GetUsbCaptureName(int idx) {
    if (idx < 0 || idx >= (int)g_usbCaptures.size())
        return "NO INPUT";
    return g_usbCaptures[idx].name.c_str();
}

int GetAudioSampleRate() {
    return (int)g_sampleRate;
}

int GetAudioPeriodFrames() {
    return (int)g_audioPeriodFrames;
}

void ApplyTrackLogicalEngine(int trackIdx, int leng) {
    if (trackIdx < 0 || trackIdx >= 8) return;
    if (leng < 0 || leng >= LOGICAL_ENGINE_COUNT) leng = LENG_DUAL_OSC;

    Track& trk = tracks[trackIdx];
    const bool leavingUsb = (trk.engineType == ENGINE_USB);

    for (int v = 0; v < 4; ++v) {
        g_trackVoices[trackIdx][v].Choke();
        g_samplerVoices[trackIdx][v].Release();
    }
    g_activeRetrigs[trackIdx].remainingTriggers = 0;

    SetLogicalEngine(trk, leng);
    if (trk.engineType == ENGINE_SYNTH &&
        (trk.algorithm == ALGO_CARRIER_MOD || trk.algorithm == ALGO_PERC)) {
        trk.coarse2 = std::clamp(trk.coarse2, 0, 16);
    }

    if (leavingUsb)
        ResetUsbFilter();
}

void ToggleTrack8Usb() {
    Track& trk = tracks[7];
    if (trk.engineType == ENGINE_USB) {
        trk.engineType = (g_usbPreviousEngine == ENGINE_SAMPLER) ? ENGINE_SAMPLER : ENGINE_SYNTH;
        trk.algorithm = g_usbPreviousAlgo;
        if (trk.engineType == ENGINE_SAMPLER && trk.algorithm != ALGO_GRANULAR)
            trk.algorithm = ALGO_SAMPLE;
        if (trk.engineType == ENGINE_SYNTH)
            trk.algorithm = SanitizeAlgorithm(ENGINE_SYNTH, trk.algorithm);
        menuFeedback = (trk.engineType == ENGINE_SAMPLER) ? "T8 SAMPLER" : "T8 SYNTH";
    } else {
        g_usbPreviousEngine = trk.engineType;
        g_usbPreviousAlgo = trk.algorithm;
        for (int v = 0; v < 4; ++v) {
            g_trackVoices[7][v].Release();
            g_samplerVoices[7][v].Release();
        }
        ResetUsbFilter();
        RefreshUsbCaptureDevicesInternal();
        trk.engineType = ENGINE_USB;
        menuFeedback = "T8 USB IN";
    }
}

void PollUsbAudioDevice() {
    // Never reinit while a load owns a PauseSeqAudio window.
    if (g_audioPauseDepth > 0) return;

    bool wantDuplex = (tracks[7].engineType == ENGINE_USB);
    int wantCap = g_usbCaptureRequested;

    if (wantDuplex && g_usbCaptures.empty()) {
        static auto s_lastEmptyRefresh = std::chrono::steady_clock::now() - std::chrono::seconds(3);
        auto now = std::chrono::steady_clock::now();
        if (now - s_lastEmptyRefresh > std::chrono::seconds(2)) {
            s_lastEmptyRefresh = now;
            RefreshUsbCaptureDevicesInternal();
        }
    }

    // Reinit only when the request changes. A failed duplex must not retry
    // every frame (that would stop/start the DAC in a loop).
    int listCount = (int)g_usbCaptures.size();
    bool listGrewWhileSilent = wantDuplex && !g_usbCaptureLive && listCount != g_audioRequestedListCount;

    if (g_audioRequestApplied && wantDuplex == g_audioRequestedDuplex
        && (!wantDuplex || wantCap == g_audioRequestedCapture)
        && !listGrewWhileSilent) {
        return;
    }

    g_audioRequestApplied = true;
    g_audioRequestedDuplex = wantDuplex;
    g_audioRequestedCapture = wantCap;
    g_audioRequestedListCount = listCount;
    ReinitAudioDevice(wantDuplex, wantCap);
}

static void ClearSampleAsset(SampleAsset& out) {
    out.name = "Empty";
    out.pcmData.clear();
    out.visualPeaks = {};
}

bool LoadSampleIntoAsset(SampleAsset& out, const std::string& filename) {
    ClearSampleAsset(out);

    if (filename.empty()) {
        menuFeedback = "DIAG: filename empty";
        return false;
    }

    // Resolve file path BEFORE initializing the decoder to prevent double-init crash
    std::string filepath = "samples/" + filename + ".wav";
    menuFeedback = "DIAG: checking .wav file path";
    if (!std::filesystem::exists(filepath)) {
        filepath = "samples/" + filename;
        menuFeedback = "DIAG: checking raw file path";
        if (!std::filesystem::exists(filepath)) {
            menuFeedback = "DIAG: file not found on disk";
            return false;
        }
    }

    ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 1, 32000);
    ma_decoder decoder;

    menuFeedback = "DIAG: calling init_file";
    ma_result result = ma_decoder_init_file(filepath.c_str(), &config, &decoder);
    if (result != MA_SUCCESS) {
        menuFeedback = "DIAG: init_file failed";
        return false;
    }

    menuFeedback = "DIAG: allocating tempBuffer";
    ma_uint64 maxFrames = 16 * 32000;
    std::vector<int16_t> tempBuffer;

    try {
        tempBuffer.resize(maxFrames, 0);
    } catch (...) {
        menuFeedback = "DIAG: bad_alloc";
        ma_decoder_uninit(&decoder);
        return false;
    }

    menuFeedback = "DIAG: calling read_pcm_frames";
    ma_uint64 framesRead = 0;
    ma_result readResult = ma_decoder_read_pcm_frames(&decoder, tempBuffer.data(), maxFrames, &framesRead);

    menuFeedback = "DIAG: calling uninit";
    ma_decoder_uninit(&decoder);

    if (readResult != MA_SUCCESS) {
        menuFeedback = "DIAG: read_pcm_frames failed";
        return false;
    }
    if (framesRead == 0) {
        menuFeedback = "DIAG: 0 frames read";
        return false;
    }

    menuFeedback = "DIAG: resizing buffer";
    if (framesRead > maxFrames) {
        framesRead = maxFrames;
    }
    tempBuffer.resize(framesRead);

    menuFeedback = "DIAG: normalizing volume";
    int16_t peak = 0;
    for (size_t i = 0; i < tempBuffer.size(); ++i) {
        int16_t absVal = std::abs(tempBuffer[i]);
        if (absVal > peak) {
            peak = absVal;
        }
    }
    if (peak > 0) {
        float scale = 32767.0f / peak;
        for (size_t i = 0; i < tempBuffer.size(); ++i) {
            float scaledVal = tempBuffer[i] * scale;
            if (scaledVal > 32767.0f)  scaledVal = 32767.0f;
            if (scaledVal < -32768.0f) scaledVal = -32768.0f;
            tempBuffer[i] = (int16_t)scaledVal;
        }
    }

    std::array<uint8_t, 97> peaks{};
    if (!tempBuffer.empty()) {
        for (int i = 0; i < 97; ++i) {
            size_t startFrame = (i * tempBuffer.size()) / 97;
            size_t endFrame = ((i + 1) * tempBuffer.size()) / 97;
            if (endFrame > tempBuffer.size()) endFrame = tempBuffer.size();
            if (startFrame >= endFrame) startFrame = (endFrame > 0) ? (endFrame - 1) : 0;

            int16_t binPeak = 0;
            for (size_t f = startFrame; f < endFrame; ++f) {
                int16_t absVal = std::abs(tempBuffer[f]);
                if (absVal > binPeak) binPeak = absVal;
            }
            peaks[i] = (uint8_t)((binPeak / 32768.0f) * 11.0f);
        }
    }

    out.name = filename;
    out.pcmData = std::move(tempBuffer);
    out.visualPeaks = peaks;
    return true;
}

bool LoadSampleToPool(int slotIdx, const std::string& filename, bool pauseAudio) {
    if (slotIdx < 0 || slotIdx >= 16) {
        menuFeedback = "DIAG: invalid slot index";
        return false;
    }

    // Nested-safe pause: menu sample loads pass pauseAudio=true; project/
    // pattern loads that already called PauseSeqAudio pass false.
    struct AudioPauseGuard {
        bool owns = false;
        explicit AudioPauseGuard(bool shouldPause) {
            if (shouldPause) {
                PauseSeqAudio();
                owns = true;
            }
        }
        ~AudioPauseGuard() {
            if (owns) ResumeSeqAudio();
        }
    } guard(pauseAudio);

    SampleAsset loaded;
    if (!LoadSampleIntoAsset(loaded, filename)) {
        return false;
    }

    InvalidateSamplerVoicesUsingBuffer(g_samplePool[slotIdx].pcmData.data());
    g_samplePool[slotIdx] = std::move(loaded);
    menuFeedback = "SAMPLE CRUNCHED TO POOL!";
    return true;
}

static void TriggerVoiceLiveImpl(int trackIdx, int midiNote, int velocity, bool gated) {
    if (trackIdx < 0 || trackIdx >= 8) return;
    if (midiNote < 0 || midiNote > 127) return;

    float freq = 440.0f * powf(2.0f, (midiNote - 69.0f) / 12.0f);

    const Track& trk = tracks[trackIdx];
    int depth = trk.pitchSweepDepth;
    int time = trk.pitchSweepTime;
    // Gated taps skip glide so a chord-slot audition cannot legato-hold.
    int glide = gated ? 0 : trk.glideTime;

    int finalPolyMode = trk.polyMode;
    if (finalPolyMode < 1) finalPolyMode = 1;
    if (finalPolyMode > 4) finalPolyMode = 4;

    if (trk.engineType == ENGINE_SYNTH) {
        int targetIdx = StealSynthVoice(trackIdx, finalPolyMode);

        if (g_trackVoices[trackIdx][targetIdx].active) {
            g_trackVoices[trackIdx][targetIdx].Choke();
        }
        g_trackVoices[trackIdx][targetIdx].Trigger(freq, depth, time, velocity, gated, 0, glide,
            SanitizeAlgorithm(ENGINE_SYNTH, trk.algorithm) == ALGO_PERC);
        g_trackVoiceIndex[trackIdx] = (targetIdx + 1) % finalPolyMode;
    } else if (trk.engineType == ENGINE_SAMPLER) {
        int slot = trk.sampleSlot;
        const int16_t* buffer = g_samplePool[slot].pcmData.data();
        uint32_t length = (uint32_t)g_samplePool[slot].pcmData.size();
        int sliceIdx = SamplerSliceForNote(trackIdx, midiNote, nullptr);
        float noteOffset = (sliceIdx >= 0) ? 0.0f : (float)(midiNote - 60);

        int targetIdx = StealSamplerVoice(trackIdx, finalPolyMode);

        if (g_samplerVoices[trackIdx][targetIdx].active) {
            g_samplerVoices[trackIdx][targetIdx].Choke();
        }
        g_samplerVoices[trackIdx][targetIdx].Trigger(buffer, length, noteOffset, (float)trk.fine2, depth, time, velocity, gated, 0, sliceIdx);
        g_samplerVoiceIndex[trackIdx] = (targetIdx + 1) % finalPolyMode;
    }
}

static void ReleaseVoiceLiveImpl(int trackIdx, int midiNote) {
    if (trackIdx < 0 || trackIdx >= 8) return;
    
    float freq = 440.0f * powf(2.0f, (midiNote - 69.0f) / 12.0f);

    if (tracks[trackIdx].engineType == ENGINE_SYNTH) {
        for (int v = 0; v < 4; ++v) {
            if (g_trackVoices[trackIdx][v].active && std::abs(g_trackVoices[trackIdx][v].baseFreq - freq) < 0.01f) {
                g_trackVoices[trackIdx][v].Release();
            }
        }
    } else if (tracks[trackIdx].engineType == ENGINE_SAMPLER) {
        // Releases sampler voices on key release
        for (int v = 0; v < 4; ++v) {
            if (g_samplerVoices[trackIdx][v].active) {
                // SOLUTION B: Only trigger release if looping or granular
                if (tracks[trackIdx].sampleLoop == 1 || tracks[trackIdx].algorithm == ALGO_GRANULAR) {
                    g_samplerVoices[trackIdx][v].Release();
                }
            }
        }
    }
}

static void ApplyMidiLiveEvent(const MidiLiveEvent& ev) {
    switch (ev.type) {
        case ML_NOTE_ON:
            TriggerVoiceLiveImpl((int)ev.track, (int)ev.note, (int)ev.velocity, false);
            break;
        case ML_NOTE_AUDITION:
            TriggerVoiceLiveImpl((int)ev.track, (int)ev.note, (int)ev.velocity, true);
            break;
        case ML_NOTE_OFF:
            ReleaseVoiceLiveImpl((int)ev.track, (int)ev.note);
            break;
        case ML_SEQ_STEP: {
            const int t = (int)ev.track;
            const int step = (int)ev.stepIndex;
            if (t < 0 || t >= 8) break;
            if (step < 0 || step >= tracks[t].stepLength) break;
            tracks[t].steps[step].note = (int8_t)ev.note;
            tracks[t].steps[step].velocity = (int)ev.velocity;
            break;
        }
        default:
            break;
    }
}

void TriggerVoiceLive(int trackIdx, int midiNote, int velocity) {
    if (trackIdx < 0 || trackIdx >= 8) return;
    if (midiNote < 0 || midiNote > 127) return;
    MidiLiveEvent ev{};
    ev.type = ML_NOTE_ON;
    ev.track = (uint8_t)trackIdx;
    ev.note = (uint8_t)midiNote;
    ev.velocity = (uint8_t)std::clamp(velocity, 0, 255);
    ev.stepIndex = 0;
    PushMidiLive(g_midiLiveQueueFromUi, ev);
}

void AuditionVoiceLive(int trackIdx, int midiNote, int velocity) {
    if (trackIdx < 0 || trackIdx >= 8) return;
    if (midiNote < 0 || midiNote > 127) return;
    MidiLiveEvent ev{};
    ev.type = ML_NOTE_AUDITION;
    ev.track = (uint8_t)trackIdx;
    ev.note = (uint8_t)midiNote;
    ev.velocity = (uint8_t)std::clamp(velocity, 0, 255);
    ev.stepIndex = 0;
    PushMidiLive(g_midiLiveQueueFromUi, ev);
}

void ReleaseVoiceLive(int trackIdx, int midiNote) {
    if (trackIdx < 0 || trackIdx >= 8) return;
    if (midiNote < 0 || midiNote > 127) return;
    MidiLiveEvent ev{};
    ev.type = ML_NOTE_OFF;
    ev.track = (uint8_t)trackIdx;
    ev.note = (uint8_t)midiNote;
    ev.velocity = 0;
    ev.stepIndex = 0;
    PushMidiLive(g_midiLiveQueueFromUi, ev);
}

void EnqueueMidiLiveFromRt(uint8_t type, uint8_t track, uint8_t note, uint8_t velocity, uint8_t stepIndex) {
    MidiLiveEvent ev{};
    ev.type = type;
    ev.track = track;
    ev.note = note;
    ev.velocity = velocity;
    ev.stepIndex = stepIndex;
    PushMidiLive(g_midiLiveQueueFromRt, ev);
}

bool IsSynthVoiceActive(int trackIdx, int voiceIdx) {
    if (trackIdx < 0 || trackIdx >= 8 || voiceIdx < 0 || voiceIdx >= 4) return false;
    return g_trackVoices[trackIdx][voiceIdx].active;
}
