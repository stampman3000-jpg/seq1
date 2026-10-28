#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// Mono four-comb / two-diffuser insert. Fixed storage, no heap or blocking work
// in process(). Delay validity is a logical epoch: reset() starts a new write
// count, so old slots remain unreadable until overwritten. No bulk clear.
struct DenseReverbFX {
    static constexpr int kCombSize=4096;
    static constexpr int kDiffuseSize=1024;

    void reset() {
        write_=0;
        validComb_=0;
        validDiffuse_=0;
        for (float& x : lowpass_) x=0.0f;
        initialized_=false;
        cachedSize_=cachedDecay_=cachedDamp_=cachedDiffuse_=cachedMix_=-1;
        cachedRate_=-1.0f;
        mix_=0.0f;
    }

    // SIZE controls room/time scale; DECAY maps about 0.2..8 seconds to -60dB;
    // DAMP 0 bright/99 dark; DIFFUSE 0 distinct echoes/99 smooth; MIX dry/wet.
    // Controls clamp to 0..99. Valid rates 32..96 kHz, otherwise 48 kHz.
    float process(float input, int size, int decay, int damp, int diffuse,
                  int mix, float sampleRate) {
        if (!std::isfinite(input)) input=0.0f;
        update(size, decay, damp, diffuse, mix, sampleRate);
        if (!initialized_) {
            for (int i=0;i<4;++i) {
                delay_[i]=targetDelay_[i]; feedback_[i]=targetFeedback_[i];
            }
            dampAlpha_=targetDampAlpha_;
            diffuseGain_=targetDiffuseGain_;
            mix_=targetMix_;
            initialized_=true;
        } else {
            for (int i=0;i<4;++i) {
                delay_[i]+=smooth_*(targetDelay_[i]-delay_[i]);
                feedback_[i]+=smooth_*(targetFeedback_[i]-feedback_[i]);
            }
            dampAlpha_+=smooth_*(targetDampAlpha_-dampAlpha_);
            diffuseGain_+=smooth_*(targetDiffuseGain_-diffuseGain_);
            mix_+=smooth_*(targetMix_-mix_);
        }

        const int combWrite=write_&(kCombSize-1);
        float wet=0.0f;
        for (int i=0;i<4;++i) {
            const float tap=read(comb_[i],kCombSize,combWrite,validComb_,delay_[i]);
            lowpass_[i]+=dampAlpha_*(tap-lowpass_[i]);
            if (std::fabs(lowpass_[i])<1.0e-20f) lowpass_[i]=0.0f;
            float value=input+feedback_[i]*lowpass_[i];
            // Transparent safety knee for sustained high input.
            const float magnitude=std::fabs(value);
            if (magnitude>1.25f) {
                const float excess=magnitude-1.25f;
                value=std::copysign(1.25f+excess/(1.0f+excess/0.55f),value);
            }
            comb_[i][combWrite]=std::isfinite(value) ? value : 0.0f;
            wet+=tap*0.25f;
        }
        const int diffuseWrite=write_&(kDiffuseSize-1);
        for (int i=0;i<2;++i) {
            const float delayed=read(diffusers_[i],kDiffuseSize,diffuseWrite,
                                     validDiffuse_,diffuseDelay_[i]);
            const float toWrite=wet-diffuseGain_*delayed;
            diffusers_[i][diffuseWrite]=toWrite;
            wet=delayed+diffuseGain_*toWrite;
        }
        write_=(write_+1)&(kCombSize-1);
        if (validComb_<kCombSize) ++validComb_;
        if (validDiffuse_<kDiffuseSize) ++validDiffuse_;
        if (targetMix_==0.0f && mix_<1.0e-4f) mix_=0.0f;
        return input+mix_*(wet-input);
    }

private:
    static int bound(int x) { return std::clamp(x,0,99); }
    static float validRate(float r) {
        return std::isfinite(r) && r>=32000.0f && r<=96000.0f ? r : 48000.0f;
    }
    static float read(const float* buffer, int length, int write,
                      int valid, float delay) {
        float position=static_cast<float>(write)-delay;
        if (position<0.0f) position+=static_cast<float>(length);
        const int first=static_cast<int>(position);
        const int second=(first+1)&(length-1);
        const float fraction=position-static_cast<float>(first);
        int ageFirst=(write-first)&(length-1);
        int ageSecond=(write-second)&(length-1);
        if (ageFirst==0) ageFirst=length;
        if (ageSecond==0) ageSecond=length;
        const float a=ageFirst<=valid ? buffer[first] : 0.0f;
        const float b=ageSecond<=valid ? buffer[second] : 0.0f;
        return a+fraction*(b-a);
    }
    void update(int size, int decay, int damp, int diffuse, int mix, float rate) {
        size=bound(size); decay=bound(decay); damp=bound(damp);
        diffuse=bound(diffuse); mix=bound(mix); rate=validRate(rate);
        const bool rateChanged=rate!=cachedRate_;
        if (rateChanged) {
            cachedRate_=rate;
            smooth_=1.0f/(0.010f*rate);
            // Incommensurate diffusion lengths, rate-scaled but not P-locked.
            diffuseDelay_[0]=std::clamp(0.0053f*rate,2.0f,float(kDiffuseSize-2));
            diffuseDelay_[1]=std::clamp(0.0077f*rate,2.0f,float(kDiffuseSize-2));
        }
        if (rateChanged || size!=cachedSize_ || decay!=cachedDecay_) {
            cachedSize_=size; cachedDecay_=decay;
            static constexpr float seconds[4]={0.0297f,0.0331f,0.0371f,0.0411f};
            const float scale=0.40f+0.60f*static_cast<float>(size)/99.0f;
            const float decayNorm=static_cast<float>(decay)/99.0f;
            const float decaySeconds=0.20f+7.80f*decayNorm*decayNorm;
            for (int i=0;i<4;++i) {
                const float d=std::clamp(seconds[i]*scale*rate,2.0f,float(kCombSize-2));
                targetDelay_[i]=d;
                targetFeedback_[i]=std::exp(-6.9077553f*d/(rate*decaySeconds));
            }
        }
        if (rateChanged || damp!=cachedDamp_) {
            cachedDamp_=damp;
            const float darkness=static_cast<float>(damp)/99.0f;
            const float cutoff=16000.0f*std::exp(-2.5902672f*darkness); // 1200 Hz
            targetDampAlpha_=darkness==0.0f ? 1.0f
                : 1.0f-std::exp(-6.2831853f*cutoff/rate);
        }
        if (diffuse!=cachedDiffuse_) {
            cachedDiffuse_=diffuse;
            targetDiffuseGain_=0.08f+0.67f*static_cast<float>(diffuse)/99.0f;
        }
        if (mix!=cachedMix_) { cachedMix_=mix; targetMix_=static_cast<float>(mix)/99.0f; }
    }

    float comb_[4][kCombSize] = {};
    float diffusers_[2][kDiffuseSize] = {};
    float lowpass_[4] = {};
    float delay_[4] = {}, targetDelay_[4] = {};
    float feedback_[4] = {}, targetFeedback_[4] = {};
    float diffuseDelay_[2] = {254.4f,369.6f};
    float dampAlpha_=1.0f,targetDampAlpha_=1.0f;
    float diffuseGain_=0.4f,targetDiffuseGain_=0.4f;
    float mix_=0.0f,targetMix_=0.0f;
    float smooth_=1.0f/480.0f;
    float cachedRate_=-1.0f;
    int cachedSize_=-1,cachedDecay_=-1,cachedDamp_=-1,cachedDiffuse_=-1,cachedMix_=-1;
    int write_=0,validComb_=0,validDiffuse_=0;
    bool initialized_=false;
};
