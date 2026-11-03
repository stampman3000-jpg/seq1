#pragma once

// Block-level fixed-point building blocks for the independently modelled
// 44.1 kHz FM+ machines. Runtime tables are supplied by the caller; no
// firmware-derived data is embedded in this file. No heap allocation or I/O.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>

namespace FMPlus {
constexpr uint64_t M24=(uint64_t(1)<<24)-1;
constexpr uint64_t M48=(uint64_t(1)<<48)-1;
constexpr uint64_t M56=(uint64_t(1)<<56)-1;
constexpr uint64_t Q24=uint64_t(1)<<24;
constexpr uint32_t WaveBase=0x14a000;
static_assert((-1 >> 1) == -1, "FM+ requires arithmetic signed right shifts");

inline int64_t signedBits(uint64_t x,int bits) {
    const uint64_t sign=uint64_t(1)<<(bits-1);
    return int64_t(x & (sign-1))-int64_t(x & sign);
}
inline int64_t s24(uint64_t x) { return signedBits(x,24); }
inline int64_t s48(uint64_t x) { return signedBits(x,48); }
inline int64_t s56(uint64_t x) { return signedBits(x,56); }
inline uint32_t word(int64_t x) { return uint32_t(uint64_t(x)&M24); }
inline uint64_t wrap(int64_t x) { return uint64_t(x)&M56; }
inline int32_t clip24(int64_t x) {
    return int32_t(std::clamp<int64_t>(x,-0x800000,0x7fffff));
}
inline int32_t a1(uint64_t x) { return clip24(s56(x)>>24); }
inline uint64_t join48(uint32_t high,uint32_t low) {
    return (uint64_t(s24(high)*int64_t(Q24)) | (low&M24)) & M56;
}
inline void split48(uint64_t value,uint32_t& high,uint32_t& low) {
    high=uint32_t((value>>24)&M24);low=uint32_t(value&M24);
}
inline uint64_t multiplyLong(uint32_t coefficient,uint64_t value) {
    const int64_t c=s24(coefficient);
    return wrap(2*c*s24(value>>24)+((2*c*int64_t(value&M24))>>24));
}

struct Tables {
    std::array<uint32_t,8192> wave{};
    std::array<uint32_t,2048> pitch{};
    std::array<uint32_t,128> tone{};
    std::array<uint32_t,129> decay{};
    std::array<uint32_t,0x221> sawKernel{};
    std::array<uint32_t,0x841> sawFilter{};
    std::array<uint32_t,512> sawDetune{};
};

constexpr std::array<uint32_t,24> Ratios={
    16384,32768,65536,98304,131072,163840,196608,262144,
    327680,393216,458752,524288,655360,786432,917504,1048576,
    1310720,1572864,1835008,2097152,2621440,3145728,3670016,4194304
};

struct PitchState {
    int32_t anchor=0;
    int64_t current=0;
    explicit PitchState(int32_t initial=0) : anchor(initial),current(int64_t(initial)*int64_t(Q24)) {}
    uint64_t advance(int32_t note,uint32_t tune,const Tables& tables,
                     int masterTune=-1,uint32_t pitchMod=64u<<16) {
        int64_t delta=int64_t(note)-anchor;
        current+=2*int64_t(0x7f0000)*delta;
        int64_t target=int64_t(note)*int64_t(Q24);
        if ((delta>0 && current>=target)||(delta<0 && current<=target)) {
            current=target;anchor=note;
        }
        const int64_t p=current+int64_t(masterTune)*int64_t(Q24)+2*int64_t(0x2ab)*tune
                        +2*int64_t(0xb000)*pitchMod-int64_t(0x5800)*int64_t(Q24);
        const int index=int(std::clamp<int64_t>(p>>24,0,0x5800));
        const int octave=index>>11;
        const int64_t shifted=s24(tables.pitch[index&0x7ff])*(int64_t(1)<<(14+octave));
        const int32_t x0=clip24(shifted>>24);
        return uint64_t((2*int64_t(x0)*0x1d22a)>>3);
    }
};

using Words32=std::array<uint32_t,32>;
using Phases32=std::array<uint64_t,32>;
using Words16=std::array<uint32_t,16>;

inline void phaseLoop(uint64_t& a,uint64_t& b,uint64_t delta,Phases32& out,
                      const Words32* modulation=nullptr) {
    const int64_t d=s48(delta);
    for(int i=0;i<32;++i) {
        out[i]=b&M48;
        a=wrap(s56(a)+d);
        b=wrap(s56(b)+s56(a)+(modulation?s24((*modulation)[i])*4096:0));
        b=((((b>>24)&0x1fff)+WaveBase)<<24)|(b&M24);
    }
}
inline void interpolate(const Phases32& phases,const Tables& tables,Words32& out,int shift=0) {
    for(int i=0;i<32;++i) {
        const uint64_t p=phases[i];
        const unsigned idx=unsigned(((p>>24)-WaveBase)&0x1fff);
        const int64_t a=s24(tables.wave[idx]),b=s24(tables.wave[(idx+1)&0x1fff]);
        out[i]=word(clip24((a*int64_t(Q24)+(b-a)*int64_t(p&M24))>>(24+shift)));
    }
}
inline void feedbackOscillator(uint64_t& a,uint64_t& b,uint64_t step,int32_t feedback,
                               const Tables& tables,Words32& out) {
    const int64_t d=s48(step);
    for(int i=0;i<32;++i) {
        const uint64_t lookup=wrap(s56(b)+d+s56(a));
        const unsigned idx=unsigned((lookup>>24)&0x1fff);
        const uint64_t wrapped=((uint64_t(WaveBase+idx)<<24)|(lookup&M24));
        b=wrap(int64_t(wrapped)-s56(a));
        out[i]=tables.wave[idx];
        a=wrap(2*s24(out[i])*feedback);
    }
}
inline void difference(Words32& values,int32_t& previous) {
    for(auto& x:values) {
        const int32_t current=int32_t(s24(x));
        x=word(clip24(int64_t(current)-previous));previous=current;
    }
}
inline uint64_t onePole(Words32& values,uint64_t accumulator,int32_t coefficient) {
    for(auto& x:values) {
        const int32_t old=a1(accumulator),input=int32_t(s24(x));
        x=word(old);
        accumulator=wrap(s56(accumulator)+2*int64_t(coefficient)*input-2*int64_t(coefficient)*old);
    }
    return accumulator;
}
inline void delayedFeed(Words32& values,int32_t& previous,int32_t coefficient) {
    for(auto& x:values) {
        const int32_t value=int32_t(s24(x));
        const int64_t result=(2*int64_t(previous)*coefficient*16+int64_t(value)*int64_t(Q24))>>24;
        x=word(clip24(result));previous=value;
    }
}
inline void mix(const Words32& a,const Words32& b,int32_t gainA,int32_t gainB,Words32& out) {
    for(int i=0;i<32;++i)
        out[i]=word(clip24((2*int64_t(gainA)*s24(a[i])+2*int64_t(gainB)*s24(b[i]))>>24));
}

// The two decimation sections use the DSP's old-register pipeline ordering.
// Their memory reads address only the previous word and the current block.
inline void outputFilters(std::array<uint32_t,64>& v,const Words32& carrier,
                          int offset,Words16& result) {
    auto readFirst=[&](int addr)->uint32_t {
        if(addr==0xdf) return v[offset+1];
        if(addr>=0xe0 && addr<0x100) return carrier[addr-0xe0];
        return 0;
    };
    uint64_t a=wrap(s24(v[offset])*int64_t(Q24));
    uint64_t b=wrap(s24(v[offset+5])*int64_t(Q24));
    int64_t x0=s24(carrier[0]),x1=0xcfce3,y0=0x2bc9ca,y1=s24(v[offset+4]);
    int r0=0xdf,r1=0xe1;
    std::array<uint32_t,34> first{};
    for(int i=0;i<16;++i) {
        first[2*i]=word(y1);
        a=wrap(s56(a)+2*y0*x0-2*y1*y0);
        x0=s24(readFirst(r1++));
        int32_t oldB=a1(b);
        b=wrap(s24(readFirst(r0++))*int64_t(Q24));
        y1=oldB;
        first[2*i+1]=word(y1);
        b=wrap(s56(b)+2*x1*x0-2*y1*x1);
        x0=s24(readFirst(r1++));
        int32_t oldA=a1(a);
        a=wrap(s24(readFirst(r0++))*int64_t(Q24));
        y1=oldA;
    }
    first[32]=word(y1);first[33]=word(a1(b));
    v[offset]=word(a1(a));v[offset+1]=carrier[31];
    v[offset+4]=first[32];v[offset+5]=word(a1(b));
    auto readSecond=[&](int addr)->uint32_t {
        if(addr==0x1f) return v[offset+3];
        if(addr>=0x20 && addr<0x40) return first[2+addr-0x20];
        return 0;
    };
    a=wrap(s24(v[offset+2])*int64_t(Q24));
    b=wrap(s24(v[offset+7])*int64_t(Q24));
    x0=0x6f0f12;x1=s24(v[offset+6]);y0=s24(first[2]);y1=0x4e63df;
    int r4=0x1f,r5=0x21;
    std::array<uint32_t,34> second{};
    for(int i=0;i<16;++i) {
        second[2*i]=word(x1);
        a=wrap(s56(a)+2*y0*x0-2*x1*x0);
        y0=s24(readSecond(r5++));
        int32_t oldB=a1(b);
        b=wrap(s24(readSecond(r4++))*int64_t(Q24));
        x1=oldB;
        second[2*i+1]=word(x1);
        b=wrap(s56(b)+2*y1*y0-2*y1*x1);
        y0=s24(readSecond(r5++));
        int32_t oldA=a1(a);
        a=wrap(s24(readSecond(r4++))*int64_t(Q24));
        x1=oldA;
    }
    second[32]=word(x1);second[33]=word(a1(b));
    v[offset+2]=word(a1(a));v[offset+3]=first[33];
    v[offset+6]=second[32];v[offset+7]=word(a1(b));
    for(int i=0;i<16;++i) {
        const int64_t sum=s24(second[2+2*i])+s24(second[3+2*i]);
        result[i]=word(clip24(sum>>1)>>1);
    }
}

struct StaticVoice {
    std::array<uint32_t,64> v{};
    void reset() {
        v.fill(0);v[0x10]=v[0x14]=v[0x16]=WaveBase;v[0x2a]=0x7fffff;
    }
    void trigger() { v[0x2a]=0x7fffff; }
    void render(const std::array<uint32_t,8>& controls,uint64_t incoming,
                const Tables& tables,Words16& out) {
        for(int i=0;i<8;++i)v[4+i]=controls[i];
        const uint64_t pitch=multiplyLong(0xbe37c,incoming);
        const int idx2=int((48*(uint64_t(v[8])+0x8000))>>24);
        const int idx1=int((48*(uint64_t(v[4])+0x8000))>>24);
        const uint64_t target2=(multiplyLong(Ratios[std::clamp(idx2,0,23)],pitch)<<3)&M56;
        const int32_t fine=clip24(((s24(v[5])-0x400000)>>2)+0x400000);
        const uint32_t ratio1=word(clip24((4*int64_t(fine)*s24(Ratios[std::clamp(idx1,0,23)]))>>24));
        const uint64_t target1=(multiplyLong(ratio1,pitch)<<3)&M56;
        Phases32 phases{};Words32 op1{},op2{},mixed{},carrier{};
        uint64_t old=join48(v[0x12],v[0x13]),phase=join48(v[0x10],v[0x11]);
        uint64_t delta=uint64_t(s56((target2-old)&M56)>>5)&M48;
        phaseLoop(old,phase,delta,phases);
        split48(phase,v[0x10],v[0x11]);split48(target2,v[0x12],v[0x13]);
        interpolate(phases,tables,op2);
        int32_t prev=int32_t(s24(v[0x1a]));difference(op2,prev);v[0x1a]=word(prev);
        const int32_t tone=int32_t(s24(tables.tone[std::min<uint32_t>(127,v[0x0a]>>16)]));
        uint64_t a=onePole(op2,wrap(s24(v[0x28])*int64_t(Q24)),tone);v[0x28]=word(a1(a));
        prev=int32_t(s24(v[0x1e]));
        delayedFeed(op2,prev,int32_t(std::max<int64_t>(0,s24(v[9])-0x400000)));v[0x1e]=word(prev);
        uint64_t feedback=join48(v[0x1c],v[0x1d]);phase=join48(v[0x14],v[0x15]);
        feedbackOscillator(feedback,phase,target1,int32_t(s24(v[7])>>11),tables,op1);
        split48(phase,v[0x14],v[0x15]);split48(feedback,v[0x1c],v[0x1d]);
        prev=int32_t(s24(v[0x1b]));difference(op1,prev);v[0x1b]=word(prev);
        a=onePole(op1,wrap(s24(v[0x29])*int64_t(Q24)),tone);v[0x29]=word(a1(a));
        const int64_t k2=s24(v[9]);const int32_t gain2=clip24((8*k2*k2)>>24);
        int64_t env=s24(v[0x2a]);
        if(v[6]>=0x400000) {
            const int64_t d=v[6]-0x400000,sq=(2*d*d)>>24;
            const int64_t factor=((int64_t(0x7fffff)*int64_t(Q24))-2*sq*sq)>>24;
            env=clip24((2*factor*env)>>24);v[0x2a]=word(env);
        }
        const int64_t k1=s24(v[6]);const int32_t level=clip24((8*k1*k1)>>24);
        const int32_t gain1=clip24((2*int64_t(level)*env)>>24);
        mix(op2,op1,gain2,gain1,mixed);
        a=onePole(mixed,wrap(s24(v[0x27])*int64_t(Q24)),tone);v[0x27]=word(a1(a));
        old=join48(v[0x18],v[0x19]);phase=join48(v[0x16],v[0x17]);
        delta=uint64_t(s56((pitch-old)&M56)>>5)&M48;
        phaseLoop(old,phase,delta,phases,&mixed);
        split48(phase,v[0x16],v[0x17]);split48(pitch,v[0x18],v[0x19]);
        interpolate(phases,tables,carrier,2);
        outputFilters(v,carrier,0x1f,out);
    }
};

inline int32_t envelopeGain(uint32_t knob,uint32_t& state) {
    int64_t env=s24(state),k=s24(knob);
    if(knob>=0x400000) {
        const int64_t d=knob-0x400000,sq=(2*d*d)>>24;
        const int64_t factor=(int64_t(0x7fffff)*int64_t(Q24)-2*sq*sq)>>24;
        env=clip24((2*factor*env)>>24);state=word(env);
    }
    const int32_t level=clip24((8*k*k)>>24);
    return clip24((2*int64_t(level)*env)>>24);
}

struct ParallelVoice {
    std::array<uint32_t,64> v{};
    void reset() {
        v.fill(0);
        for(int offset : {0x10,0x14,0x18,0x1c}) v[offset]=WaveBase;
        for(int offset : {0x32,0x33,0x34}) v[offset]=0x7fffff;
    }
    void trigger() { v[0x32]=v[0x33]=v[0x34]=0x7fffff; }
    void render(const std::array<uint32_t,8>& controls,uint64_t incoming,
                const Tables& tables,Words16& out) {
        for(int i=0;i<8;++i)v[4+i]=controls[i];
        const uint64_t pitch=multiplyLong(0xbe37c,incoming);
        const int32_t coefficient=int32_t(s24(tables.tone[std::min<uint32_t>(127,v[0x0a]>>16)]));
        std::array<Words32,3> ops{};
        Phases32 phases{};
        for(int op=0;op<3;++op) {
            const int idx=int((48*(uint64_t(v[4+2*op])+0x8000))>>24);
            const uint64_t target=(multiplyLong(Ratios[std::clamp(idx,0,23)],pitch)<<3)&M56;
            const int offset=0x10+4*op;
            uint64_t old=join48(v[offset+2],v[offset+3]),phase=join48(v[offset],v[offset+1]);
            const uint64_t delta=uint64_t(s56((target-old)&M56)>>5)&M48;
            phaseLoop(old,phase,delta,phases);
            split48(phase,v[offset],v[offset+1]);split48(target,v[offset+2],v[offset+3]);
            interpolate(phases,tables,ops[op]);
            int32_t prev=int32_t(s24(v[0x20+op]));difference(ops[op],prev);v[0x20+op]=word(prev);
            const uint64_t a=onePole(ops[op],wrap(s24(v[0x2c+op])*int64_t(Q24)),coefficient);
            v[0x2c+op]=word(a1(a));
            prev=int32_t(s24(v[0x2f+op]));
            delayedFeed(ops[op],prev,int32_t(std::max<int64_t>(0,s24(v[5+2*op])-0x400000)));
            v[0x2f+op]=word(prev);
        }
        int32_t gains[3];
        for(int op=0;op<3;++op) gains[op]=envelopeGain(v[5+2*op],v[0x32+op]);
        Words32 mixed{},carrier{};
        mix(ops[0],ops[1],gains[0],gains[1],mixed);
        for(int i=0;i<32;++i)
            mixed[i]=word(clip24((s24(mixed[i])*int64_t(Q24)+2*int64_t(gains[2])*s24(ops[2][i]))>>24));
        uint64_t a=onePole(mixed,wrap(s24(v[0x2b])*int64_t(Q24)),coefficient);
        v[0x2b]=word(a1(a));
        uint64_t old=join48(v[0x1e],v[0x1f]),phase=join48(v[0x1c],v[0x1d]);
        uint64_t delta=uint64_t(s56((pitch-old)&M56)>>5)&M48;
        phaseLoop(old,phase,delta,phases,&mixed);
        split48(phase,v[0x1c],v[0x1d]);split48(pitch,v[0x1e],v[0x1f]);
        interpolate(phases,tables,carrier,2);
        outputFilters(v,carrier,0x23,out);
    }
};

inline uint64_t decayUpdate(uint32_t knob,uint32_t& state,const Tables& tables) {
    const int64_t d=s24(knob)-0x400000;
    const int index=128-int((std::abs(d)+0x7fff)>>15);
    const uint64_t product=wrap(-2*s24(tables.decay[std::clamp(index,0,128)])*s24(state));
    state=word(a1(product));
    return product;
}

struct DynamicVoice {
    std::array<uint32_t,64> v{};
    void reset() {
        v.fill(0);v[0x10]=v[0x14]=v[0x18]=WaveBase;
    }
    void trigger(const std::array<uint32_t,8>& controls) {
        for(int i=0;i<8;++i)v[4+i]=controls[i];
        v[0x2d]=0x7fffff;
        const int64_t ven=s24(v[7])-0x400000,vol=s24(v[6]);
        const int64_t level=ven<0?(2*ven*vol)>>24:ven;
        v[0x2c]=word(clip24(level*4));
        int64_t fen=s24(v[5])-0x400000;
        if(fen<0)fen>>=1;
        v[0x2e]=word(clip24((2*fen*std::abs(fen))>>24));
    }
    void render(const std::array<uint32_t,8>& controls,uint64_t incoming,
                const Tables& tables,Words16& out) {
        for(int i=0;i<8;++i)v[4+i]=controls[i];
        const uint64_t base=multiplyLong(0xbe37c,incoming);
        const uint64_t fenProduct=decayUpdate(v[5],v[0x2e],tables);
        const uint64_t pitch1=wrap(s56(base)+(s56(fenProduct)>>12));
        int64_t f1=s24(v[4]);if(f1>0x7effff)f1=0x7fffff;
        const uint64_t target1=(multiplyLong(word(f1),pitch1)<<1)&M56;
        uint64_t old=join48(v[0x12],v[0x13]),phase=join48(v[0x10],v[0x11]);
        uint64_t delta=uint64_t(s56((target1-old)&M56)>>5)&M48;
        Phases32 phases{};Words32 op1{},op2{},mixed{},carrier{};
        phaseLoop(old,phase,delta,phases);
        split48(phase,v[0x10],v[0x11]);split48(target1,v[0x12],v[0x13]);
        interpolate(phases,tables,op1);
        int32_t prev=int32_t(s24(v[0x1c]));difference(op1,prev);v[0x1c]=word(prev);
        uint64_t a=onePole(op1,wrap(s24(v[0x2a])*int64_t(Q24)),0x400000);v[0x2a]=word(a1(a));
        const uint64_t venProduct=decayUpdate(v[7],v[0x2c],tables);
        const int32_t boost=std::max<int32_t>(0,clip24((s24(v[6])*int64_t(Q24)+s56(venProduct)-int64_t(0x400000)*int64_t(Q24))>>24));
        prev=int32_t(s24(v[0x20]));delayedFeed(op1,prev,boost);v[0x20]=word(prev);
        int64_t f2=s24(v[8]);if(f2>0x7effff)f2=0x7fffff;
        const uint32_t square=word(clip24((2*f2*f2)>>24));
        const uint64_t target2=(multiplyLong(square,base)<<2)&M56;
        uint64_t fb=join48(v[0x1e],v[0x1f]);phase=join48(v[0x14],v[0x15]);
        feedbackOscillator(fb,phase,target2,int32_t(s24(v[10])>>11),tables,op2);
        split48(phase,v[0x14],v[0x15]);split48(fb,v[0x1e],v[0x1f]);
        prev=int32_t(s24(v[0x1d]));difference(op2,prev);v[0x1d]=word(prev);
        a=onePole(op2,wrap(s24(v[0x2b])*int64_t(Q24)),0x400000);v[0x2b]=word(a1(a));
        const int64_t volume=s24(v[6]);
        const int32_t gain1=clip24(((2*volume*volume+s24(v[0x2c])*int64_t(Q24))*4)>>24);
        const int32_t gain2=envelopeGain(v[9],v[0x2d]);
        mix(op1,op2,gain1,gain2,mixed);
        a=onePole(mixed,wrap(s24(v[0x29])*int64_t(Q24)),0x400000);v[0x29]=word(a1(a));
        old=join48(v[0x1a],v[0x1b]);phase=join48(v[0x18],v[0x19]);
        delta=uint64_t(s56((base-old)&M56)>>5)&M48;
        phaseLoop(old,phase,delta,phases,&mixed);
        split48(phase,v[0x18],v[0x19]);split48(base,v[0x1a],v[0x1b]);
        interpolate(phases,tables,carrier,2);
        outputFilters(v,carrier,0x21,out);
    }
};

inline int roundEven(uint64_t numerator,uint64_t denominator) {
    const uint64_t q=numerator/denominator,r=numerator%denominator;
    return int(q+(2*r>denominator || (2*r==denominator && (q&1))));
}

struct SawVoice {
    std::array<uint32_t,64> x{},y{},ring{};
    std::array<uint64_t,5> countdowns{},previousInverse{};
    int position=0,selector=0,oldFilterIndex=0;
    uint64_t integrator=0,filterA=0;
    int32_t filterPrev=0;
    uint32_t oldDecay=0;

    void reset() {
        x.fill(0);y.fill(0);ring.fill(0);countdowns.fill(0);previousInverse.fill(0);
        y[0x27]=0x88;y[0x2d]=0x80;x[0x0d]=x[0x10]=WaveBase;
        position=selector=oldFilterIndex=0;integrator=filterA=0;filterPrev=0;oldDecay=0;
    }
    void event(uint64_t count,int32_t gain,const Tables& tables) {
        uint64_t fraction=count&M24;
        const int index=int(fraction>>19);
        fraction=(fraction<<5)&M24;
        const int64_t c=(int64_t(gain)*int64_t(fraction))>>24;
        const int64_t d=(int64_t(gain)*int64_t(Q24-fraction))>>24;
        const int u=0x152-index,v=0x311+index;
        const int firstB=(position+int(count>>24))%64,firstA=(firstB+16)%64;
        for(int i=0;i<16;++i) {
            const int ai=(firstA+i)%64,bi=(firstB+i)%64;
            const int64_t av=s24(ring[ai])*int64_t(Q24)+2*(s24(tables.sawKernel[v+1-32*i-0x120])*c+s24(tables.sawKernel[v-32*i-0x120])*d);
            const int64_t bv=s24(ring[bi])*int64_t(Q24)+2*(s24(tables.sawKernel[u+32*i-0x120])*c+s24(tables.sawKernel[u+1+32*i-0x120])*d);
            ring[ai]=word(clip24(av>>24));ring[bi]=word(clip24(bv>>24));
        }
    }
    void render(const std::array<uint32_t,8>& controls,uint64_t incoming,
                int64_t noteAccumulator,const Tables& tables,Words16& out) {
        const int64_t pc=noteAccumulator-int64_t(Q24)+2*int64_t(0x2ab)*controls[7]
                         +2*int64_t(0xb000)*(64<<16)-int64_t(0x5800)*int64_t(Q24);
        const int pitch=int(std::clamp<int64_t>(pc>>24,0,0x6000));
        const int octave=pitch/2048,fraction=pitch%2048;
        const uint64_t period=2*uint64_t(0x17a6)*(tables.pitch[2047-fraction]>>octave);
        if(period==0) { out.fill(0);return; } // reject invalid/missing private data
        const int width=roundEven(256*uint64_t(controls[1]),Q24);
        const int half=roundEven(128*uint64_t(controls[1]),Q24);
        const uint64_t hi=period>>24,lo=period&M24;
        auto detuned=[&](int idx,int sign)->uint64_t {
            const uint64_t c=uint64_t(0x400000+sign*(idx<<10));
            return 2*(2*c*hi+((2*c*lo)>>24));
        };
        const std::array<uint64_t,5> periods={period,detuned(width,1),detuned(width,-1),detuned(half,1),detuned(half,-1)};
        constexpr int32_t base=0x1d41d;
        const int32_t outer=clip24((2*int64_t(base)*controls[0])>>24);
        const int32_t inner=clip24((2*int64_t(outer)*controls[2])>>24);
        const int32_t central=clip24(base+((2*int64_t(0xebe67)*controls[4])>>24));
        const int32_t gains[5][2]={{central,base},{outer,outer},{outer,outer},{inner,inner},{inner,inner}};
        const uint64_t shift=uint64_t((s24(tables.pitch[fraction])*int64_t(1<<12))*(int64_t(1)<<octave))&M56;
        const uint64_t inverse=wrap(2*int64_t(0x56982b)*a1(shift));
        const uint64_t ih=inverse>>24,il=inverse&M24;
        auto scaled=[&](uint32_t c)->uint64_t {return 2*(2*uint64_t(c)*ih+((2*uint64_t(c)*il)>>24));};
        const auto& dt=tables.sawDetune;
        const std::array<uint64_t,5> inv={inverse,scaled(dt[128+width]),scaled(dt[384+width]),scaled(dt[128+half]),scaled(dt[384+half])};
        if((previousInverse[0]>>24)!=(inv[0]>>24)) {
            for(int i=0;i<5;++i) {
                const uint64_t ratio=multiplyLong(uint32_t(previousInverse[i]>>24),periods[i]);
                const int64_t sv=s56(ratio);
                const uint64_t magnitude=sv>0?uint64_t(sv):uint64_t(~sv);
                int bitLength=0;
                for(uint64_t n=magnitude;n;n>>=1)++bitLength;
                const int count=sv==0?0:bitLength-47;
                const int64_t norm=count>=0?(sv>>count):(sv*(int64_t(1)<<(-count)));
                const int32_t coefficient=a1(wrap(norm));
                const int64_t product=s56(multiplyLong(word(coefficient),countdowns[i]));
                const int shiftCount=-count-24;
                countdowns[i]=(shiftCount>=0?uint64_t(product>>shiftCount):uint64_t(product)<<(-shiftCount))&M48;
            }
        }
        previousInverse=inv;
        int firstSelector=0;
        for(int j=0;j<5;++j) {
            uint64_t count=countdowns[j];
            int events=0;
            while(count<=(16u<<24) && events++<64) {
                event(count,gains[j][selector],tables);
                count+=periods[j];selector^=1;
            }
            countdowns[j]=count-(16u<<24);
            if(j==0)firstSelector=selector;
        }
        uint64_t a=integrator;
        Words16 data{};
        for(int i=0;i<16;++i) {
            const int32_t old=a1(a);data[i]=word(old);
            a=wrap(s56(a)+2*int64_t(0x7eb852)*s24(ring[(position+i)%64])-2*s24(oldDecay)*old);
        }
        integrator=wrap(int64_t(a1(a))*int64_t(Q24));
        const auto& ft=tables.sawFilter;
        const int64_t idx=std::max<int64_t>(0,2*int64_t(pitch)*0x15555-int64_t(20)*int64_t(Q24));
        const int ind=int(idx>>24),frac=int(idx&M24),baseidx=0x143d06-0x1435c6;
        oldDecay=uint32_t(int64_t(ft[baseidx+ind])+((int64_t(ft[baseidx+ind+1])-ft[baseidx+ind])*frac>>24));
        const int64_t x1=s24(ft[oldFilterIndex]),y1=(0xfffffe - x1)/2;
        oldFilterIndex=std::min<int64_t>(0x63f,std::max<int64_t>(0,2*int64_t(pitch)*0xb3333-int64_t(128)*int64_t(Q24))>>24);
        a=filterA;uint64_t b=(a<<3)&M56;
        int64_t prev=filterPrev;
        for(int i=0;i<16;++i) {
            out[i]=word(a1(b));const int32_t old=a1(a);
            a=wrap(s56(a)-2*prev*y1+2*s24(data[i])*y1-2*x1*old);
            b=(a<<3)&M56;prev=s24(data[i]);
        }
        filterA=wrap(int64_t(a1(a))*int64_t(Q24));filterPrev=int32_t(prev);
        y[0x0e]=word(clip24((2*int64_t(0x80000)*controls[5])>>24));
        y[0x11]=word(clip24((2*int64_t(0x80000)*controls[6])>>24));
        uint64_t l40=multiplyLong(0x17c6f9,incoming)&M48;
        for(int pos : {0x0c,0x0f}) {
            const uint64_t target=uint64_t(s56(l40)>>1)&M48;l40=target;
            uint64_t inc=(uint64_t(x[pos])<<24)|y[pos];
            uint64_t phase=(uint64_t(x[pos+1])<<24)|y[pos+1];
            const uint64_t delta=uint64_t(s56((target-inc)&M56)>>4)&M48;
            for(int i=0;i<16;++i) {
                const uint64_t p=phase&M48;
                inc=wrap(s56(inc)+s48(delta));phase=wrap(s56(phase)+s56(inc));
                phase=((((phase>>24)&0x1fff)+WaveBase)<<24)|(phase&M24);
                const int idx=int(((p>>24)-WaveBase)&0x1fff);
                const int64_t w0=s24(tables.wave[idx]),w1=s24(tables.wave[(idx+1)&0x1fff]);
                const int32_t sample=(i&1)?int32_t(s24(tables.wave[(idx+1)&0x1fff])):
                    clip24((w0*int64_t(Q24)+(w1-w0)*int64_t(p&M24))>>24);
                out[i]=word(clip24((s24(out[i])*int64_t(Q24)+2*s24(y[pos+2])*sample)>>24));
            }
            x[pos]=uint32_t((target>>24)&M24);y[pos]=uint32_t(target&M24);
            x[pos+1]=uint32_t((phase>>24)&M24);y[pos+1]=uint32_t(phase&M24);
        }
        for(int i=0;i<16;++i)ring[(position+i)%64]=0;
        position=(position+16)%64;selector=firstSelector;
    }
};
} // namespace FMPlus
