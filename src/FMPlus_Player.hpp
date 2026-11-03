#pragma once

#include "FMPlus_Reference.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace FMPlus {
// Prepared when an audio device is opened, never from its callback. The
// 44.1 kHz path bypasses the converter and retains the fixed-point samples.
struct ResamplerKernel {
    static constexpr int Taps=16, Phases=128;
    std::array<std::array<float,Taps>,Phases> coefficients{};
    void prepare(double deviceRate) {
        constexpr double pi=3.14159265358979323846;
        const double cutoff=0.94*std::min(1.0,deviceRate/44100.0);
        for(int p=0;p<Phases;++p) {
            const double fraction=double(p)/Phases;
            double sum=0.0;
            for(int k=0;k<Taps;++k) {
                const double x=7.0-k-fraction;
                const double sinc=std::abs(x)<1e-12 ? cutoff : std::sin(pi*cutoff*x)/(pi*x);
                const double window=0.42-0.5*std::cos(2*pi*k/(Taps-1))+0.08*std::cos(4*pi*k/(Taps-1));
                coefficients[p][k]=float(sinc*window); sum+=sinc*window;
            }
            for(float& value:coefficients[p]) value=float(value/sum);
        }
    }
};

// Fixed-size voice and converter. All table access is read-only and rendering
// performs no allocation, locks, filesystem access, or device operations.
struct Player {
    StaticVoice stat;
    ParallelVoice parallel;
    DynamicVoice dynamic;
    SawVoice saw;
    PitchState pitch{(60<<11)/12};
    Words16 block{};
    std::array<uint32_t,8> controls{};
    int machine=-1, blockPosition=16, blockCounter=0;
    bool pendingTrigger=true, resamplerStarted=false;
    double phase=0.0, lastRate=0.0;
    std::array<float,ResamplerKernel::Taps> history{};
    int historyHead=0;

    void trigger() { pendingTrigger=true; }
    void select(int nextMachine, const int* base, const int* locks, const float* modulation) {
        if(machine==nextMachine) return;
        machine=nextMachine;
        stat.reset(); parallel.reset(); dynamic.reset(); saw.reset();
        pitch=PitchState((60<<11)/12);
        for(int i=0;i<8;++i) {
            const float value=(locks[i]<0?base[i]:locks[i])+modulation[i];
            controls[i]=uint32_t(std::clamp(int(std::lround(value)),0,127))<<16;
        }
        blockPosition=16;blockCounter=0;pendingTrigger=true;
        resamplerStarted=false;phase=0.0;lastRate=0.0;history.fill(0.0f);historyHead=0;
    }
    float nativeSample(float frequency, const int* base, const int* locks,
                       const float* modulation, const Tables& tables) {
        if(blockPosition==16) {
            if(blockCounter%24==3) for(int i=0;i<8;++i) {
                const float value=(locks[i]<0?base[i]:locks[i])+modulation[i];
                const uint32_t target=uint32_t(std::clamp(int(std::lround(value)),0,127))<<16;
                controls[i]=(3*controls[i]+target)>>2;
            }
            if(pendingTrigger) {
                if(machine==0) stat.trigger();
                else if(machine==1) parallel.trigger();
                else if(machine==2) dynamic.trigger(controls);
                pendingTrigger=false;
            }
            double note=69.0+12.0*std::log2(std::max(double(frequency),0.001)/440.0);
            // Soundboy supplies frequencies as floats. Snap numerical roundoff
            // around an exact MIDI note before the model's integer mapping.
            const double nearest=std::round(note);
            if(std::abs(note-nearest)<0.0001) note=nearest;
            const int32_t noteWord=int32_t(std::floor(std::clamp(note,0.0,127.0)*2048.0/12.0));
            const uint64_t incoming=pitch.advance(noteWord,controls[7],tables);
            if(machine==0) stat.render(controls,incoming,tables,block);
            else if(machine==1) parallel.render(controls,incoming,tables,block);
            else if(machine==2) dynamic.render(controls,incoming,tables,block);
            else saw.render(controls,incoming,pitch.current,tables,block);
            blockPosition=0;blockCounter=(blockCounter+1)%24;
        }
        return float(s24(block[blockPosition++]))/8388608.0f;
    }
    float sample(int nextMachine, float frequency, const int* base, const int* locks,
                 const float* modulation, const Tables& tables, double deviceRate,
                 const ResamplerKernel& kernel) {
        select(nextMachine,base,locks,modulation);
        if(deviceRate==44100.0) return nativeSample(frequency,base,locks,modulation,tables);
        if(deviceRate!=lastRate) {
            lastRate=deviceRate;resamplerStarted=false;phase=0.0;history.fill(0.0f);historyHead=0;
        }
        auto push=[&]() {
            historyHead=(historyHead+1)%ResamplerKernel::Taps;
            history[historyHead]=nativeSample(frequency,base,locks,modulation,tables);
        };
        if(!resamplerStarted) {push();resamplerStarted=true;}
        const int index=std::clamp(int(phase*ResamplerKernel::Phases),0,ResamplerKernel::Phases-1);
        float output=0.0f;
        for(int k=0;k<ResamplerKernel::Taps;++k)
            output+=kernel.coefficients[index][k]*history[(historyHead-k+ResamplerKernel::Taps)%ResamplerKernel::Taps];
        phase+=44100.0/std::max(deviceRate,1.0);
        while(phase>=1.0) {push();phase-=1.0;}
        return output;
    }
};
} // namespace FMPlus
