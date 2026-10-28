#pragma once
#include "Common.hpp"
#include "Comb_Filter_FX.hpp"
#include "Formant_Filter_FX.hpp"
#include "Dense_Reverb_FX.hpp"
#include "Tape_Buffer_FX.hpp"
#include <algorithm>
#include <cstdint>

// Small parameter snapshot, latched once per audio chunk. DSP buffers never
// travel inside Track or Pattern when the sequencer switches patterns.
struct TrackInsertParams {
    int type = TRACK_FX_NONE;
    int memory=50, heads=1, spread=0, speed=74, tether=99, drift=10, driftRate=20;
    int tapeFeedback=30, fbSpread=10, fbSource=0, freeze=0, smearRate=0, smearSize=40, tapeMix=0;
    int combTune=50, combFeedback=50, combDamp=45, combDrive=0, combMix=50;
    int formVowel=0, formShift=50, formReso=55, formDrive=0, formMix=50;
    int verbSize=55, verbDecay=60, verbDamp=45, verbDiffuse=75, verbMix=35;
};

class TrackInsertFX {
public:
    // Called once per chunk by the audio thread. The old parameter snapshot
    // remains available during a change, including across pattern changes.
    void setParameters(const TrackInsertParams& next, float sampleRate) {
        if (!initialized_) {
            current_=next; previous_=next; initialized_=true; remaining_=0; total_=1;
            return;
        }
        // Finish an in-flight fade before accepting another type change. A
        // second selection cannot jump from a mixed signal to a single source.
        if (remaining_ > 0) {
            if (next.type == current_.type) {
                current_=next;
                pending_=false;
            } else {
                pendingParams_=next;
                pendingRate_=sampleRate;
                pending_=true;
            }
            return;
        }
        if (next.type != current_.type) {
            startTransition(next, sampleRate);
            pending_=false;
        } else {
            current_=next;
            pending_=false;
        }
    }

    float process(float input, TapeBufferFX& tape, float sampleRate) {
        if (!initialized_) return input;
        if (remaining_ <= 0 && pending_) {
            startTransition(pendingParams_, pendingRate_);
            pending_=false;
        }
        if (remaining_ <= 0) return render(input, current_, tape, sampleRate);
        const float oldOutput=render(input, previous_, tape, sampleRate);
        const float newOutput=render(input, current_, tape, sampleRate);
        const float blend=1.0f-static_cast<float>(remaining_)/static_cast<float>(total_);
        if (--remaining_ == 0 && previous_.type != current_.type) {
            if (previous_.type==TRACK_FX_COMB) comb_.reset();
            if (previous_.type==TRACK_FX_FORMANT) formant_.reset();
            if (previous_.type==TRACK_FX_REVERB) reverb_.reset();
        }
        return oldOutput+(newOutput-oldOutput)*blend;
    }

private:
    void startTransition(const TrackInsertParams& next, float sampleRate) {
        previous_=current_;
        current_=next;
        total_=std::max(1, static_cast<int>(0.005f * sampleRate));
        remaining_=total_;
    }

    float render(float input, const TrackInsertParams& p, TapeBufferFX& tape, float rate) {
        if (p.type==TRACK_FX_TAPE) {
            if (p.tapeMix<=0) return input; // original tape-off semantics
            return tape.process(input,p.memory,p.heads,p.spread,p.speed,p.tether,p.drift,p.driftRate,
                                p.tapeFeedback,p.fbSpread,p.fbSource,p.freeze,p.smearRate,p.smearSize,p.tapeMix,rate);
        }
        if (p.type==TRACK_FX_COMB)
            return comb_.process(input,p.combTune,p.combFeedback,p.combDamp,p.combDrive,p.combMix,rate);
        if (p.type==TRACK_FX_FORMANT)
            return formant_.process(input,p.formVowel,p.formShift,p.formReso,p.formDrive,p.formMix,rate);
        if (p.type==TRACK_FX_REVERB)
            return reverb_.process(input,p.verbSize,p.verbDecay,p.verbDamp,p.verbDiffuse,p.verbMix,rate);
        return input;
    }

    CombFilterFX comb_{};
    FormantFilterFX formant_{};
    DenseReverbFX reverb_{};
    TrackInsertParams current_{};
    TrackInsertParams previous_{};
    TrackInsertParams pendingParams_{};
    bool initialized_=false;
    bool pending_=false;
    float pendingRate_=48000.0f;
    int remaining_=0;
    int total_=1;
};
