// Check the displayed ratios against the actual fixed-point frequency laws.
#include "Globals.hpp"
#include "UI_Draw.hpp"
#include "Audio_Engine.hpp"
#include "UI_EngineScreen.hpp"
#include "FMPlus_Reference.hpp"
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <iostream>

static double DisplayedRatio(const char* text) {
    const char* slash=std::strchr(text,'/');
    if(slash) return std::strtod(text,nullptr)/std::strtod(slash+1,nullptr);
    return std::strtod(text,nullptr);
}
static double DynamicRatio(int parameter,int raw) {
    int64_t k=int64_t(raw)<<16;
    if(k>0x7effff) k=0x7fffff;
    const uint64_t base=FMPlus::join48(0x30000,0);
    uint64_t target;
    if(parameter==0) target=(FMPlus::multiplyLong(FMPlus::word(k),base)<<1)&FMPlus::M56;
    else {
        const uint32_t square=FMPlus::word(FMPlus::clip24((2*k*k)>>24));
        target=(FMPlus::multiplyLong(square,base)<<2)&FMPlus::M56;
    }
    return double(FMPlus::s56(target))/double(FMPlus::s56(base));
}
int main() {
    struct Frequency {int engine,parameter;};
    constexpr Frequency frequencies[]={{0,0},{0,4},{1,0},{1,2},{1,4},{2,0},{2,4}};
    for(const auto control:frequencies) {
        Track track;SetLogicalEngine(track,LENG_FM_STATIC+control.engine);
        StepParams& step=track.steps[0].params;
        const int row=1+control.parameter/4,col=control.parameter%4;
        for(int raw=0;raw<=127;++raw) {
            track.fmPlus[control.engine][control.parameter]=raw;
            step.fmPlus[control.engine][control.parameter]=127-raw;
            const auto normal=EngineUi::SynthParameter(track,step,track.algorithm,false,row,col);
            const auto locked=EngineUi::SynthParameter(track,step,track.algorithm,true,row,col);
            assert(normal.valid && !normal.locked && normal.value==raw);
            assert(locked.valid && locked.locked && locked.value==127-raw);
            assert(MeasureText3x5(normal.display)<=16 && MeasureText3x5(locked.display)<=16);
            for(const auto* param:{&normal,&locked}) {
                const int v=param->value;
                double expected;
                if(control.engine<2) {
                    const unsigned index=(48u*((unsigned(v)<<16)+0x8000u))>>24;
                    expected=double(FMPlus::Ratios[index])/1048576.0;
                    assert(std::abs(DisplayedRatio(param->display)-expected)<1e-10);
                } else {
                    expected=DynamicRatio(control.parameter,v);
                    assert(std::abs(DisplayedRatio(param->display)-expected)<(expected<1.0?0.00051:0.00501));
                }
            }
            assert(track.fmPlus[control.engine][control.parameter]==raw);
        }
    }
    Track track;SetLogicalEngine(track,LENG_FM_STATIC);
    track.fmPlus[0][0]=60;track.fmPlus[0][1]=0;
    auto coarse=EngineUi::SynthParameter(track,track.steps[0].params,track.algorithm,false,1,0);
    assert(std::strcmp(coarse.display,"1/2")==0);
    track.fmPlus[0][1]=127;
    auto withFine=EngineUi::SynthParameter(track,track.steps[0].params,track.algorithm,false,1,0);
    assert(std::strcmp(withFine.display,"1/2")==0);
    auto fine=EngineUi::SynthParameter(track,track.steps[0].params,track.algorithm,false,1,1);
    assert(std::strcmp(fine.display,"127")==0);
    SetLogicalEngine(track,LENG_SUPER_SAW);track.fmPlus[3][0]=64;
    auto saw=EngineUi::SynthParameter(track,track.steps[0].params,track.algorithm,false,1,0);
    assert(std::strcmp(saw.display,"64")==0);
    std::cout<<"PASS: all 128 positions and P-locks show the correct nominal ratios on all seven FM+ frequency controls\n";
}
