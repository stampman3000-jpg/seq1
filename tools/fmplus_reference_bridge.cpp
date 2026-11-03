// Test-only C bridge: table data is passed in memory by the local checker.
#include "../src/FMPlus_Player.hpp"
#include <algorithm>
#include <array>
#include <cstdint>

template<typename Engine> struct TestVoice {
    Engine engine;
    FMPlus::PitchState pitch;
    explicit TestVoice(int32_t initial):pitch(initial) { engine.reset(); }
};

extern "C" {
FMPlus::Player* fm_player_new() { return new FMPlus::Player; }
void fm_player_free(FMPlus::Player* p) { delete p; }
void fm_player_block(FMPlus::Player* p,const FMPlus::Tables* tables,int machine,
                     const int* knobs,int note,int trigger,uint32_t* out) {
    const int locks[8]={-1,-1,-1,-1,-1,-1,-1,-1};
    const float modulation[8]={};
    FMPlus::ResamplerKernel unused;
    if(trigger&0x81) p->trigger();
    const float hz=440.0f*std::pow(2.0f,float(note-69)/12.0f);
    for(int i=0;i<16;++i) {
        const float value=p->sample(machine,hz,knobs,locks,modulation,*tables,44100,unused);
        out[i]=FMPlus::word(int64_t(std::llround(value*8388608.0f)));
    }
}
FMPlus::Tables* fm_tables_new() { return new FMPlus::Tables; }
void fm_tables_free(FMPlus::Tables* p) { delete p; }
int fm_tables_set(FMPlus::Tables* p,int which,const uint32_t* data,int length) {
    if (!p || !data) return 0;
    if(which==0 && length==8192) std::copy(data,data+length,p->wave.begin());
    else if(which==1 && length==2048) std::copy(data,data+length,p->pitch.begin());
    else if(which==2 && length==128) std::copy(data,data+length,p->tone.begin());
    else if(which==3 && length==129) std::copy(data,data+length,p->decay.begin());
    else if(which==4 && length==0x221) std::copy(data,data+length,p->sawKernel.begin());
    else if(which==5 && length==0x841) std::copy(data,data+length,p->sawFilter.begin());
    else if(which==6 && length==512) std::copy(data,data+length,p->sawDetune.begin());
    else return 0;
    return 1;
}
TestVoice<FMPlus::StaticVoice>* fm_static_new(int32_t note) { return new TestVoice<FMPlus::StaticVoice>(note); }
void fm_static_free(TestVoice<FMPlus::StaticVoice>* p) { delete p; }
void fm_static_block(TestVoice<FMPlus::StaticVoice>* p,const FMPlus::Tables* tables,const uint32_t* controls,
                     int32_t note,int trigger,uint32_t* out,uint32_t* state) {
    std::array<uint32_t,8> params{};
    std::copy(controls,controls+8,params.begin());
    if(trigger&1) p->engine.trigger();
    const uint64_t pitch=p->pitch.advance(note,params[7],*tables);
    FMPlus::Words16 result{};
    p->engine.render(params,pitch,*tables,result);
    std::copy(result.begin(),result.end(),out);
    std::copy(p->engine.v.begin(),p->engine.v.end(),state);
}
TestVoice<FMPlus::ParallelVoice>* fm_parallel_new(int32_t note) { return new TestVoice<FMPlus::ParallelVoice>(note); }
void fm_parallel_free(TestVoice<FMPlus::ParallelVoice>* p) { delete p; }
void fm_parallel_block(TestVoice<FMPlus::ParallelVoice>* p,const FMPlus::Tables* tables,const uint32_t* controls,
                       int32_t note,int trigger,uint32_t* out,uint32_t* state) {
    std::array<uint32_t,8> params{};
    std::copy(controls,controls+8,params.begin());
    if(trigger&1) p->engine.trigger();
    const uint64_t pitch=p->pitch.advance(note,params[7],*tables);
    FMPlus::Words16 result{};
    p->engine.render(params,pitch,*tables,result);
    std::copy(result.begin(),result.end(),out);
    std::copy(p->engine.v.begin(),p->engine.v.end(),state);
}
TestVoice<FMPlus::DynamicVoice>* fm_dynamic_new(int32_t note) { return new TestVoice<FMPlus::DynamicVoice>(note); }
void fm_dynamic_free(TestVoice<FMPlus::DynamicVoice>* p) { delete p; }
void fm_dynamic_block(TestVoice<FMPlus::DynamicVoice>* p,const FMPlus::Tables* tables,const uint32_t* controls,
                      int32_t note,int trigger,uint32_t* out,uint32_t* state) {
    std::array<uint32_t,8> params{};
    std::copy(controls,controls+8,params.begin());
    if(trigger&0x81) p->engine.trigger(params);
    const uint64_t pitch=p->pitch.advance(note,params[7],*tables);
    FMPlus::Words16 result{};
    p->engine.render(params,pitch,*tables,result);
    std::copy(result.begin(),result.end(),out);
    std::copy(p->engine.v.begin(),p->engine.v.end(),state);
}
TestVoice<FMPlus::SawVoice>* fm_saw_new(int32_t note) { return new TestVoice<FMPlus::SawVoice>(note); }
void fm_saw_free(TestVoice<FMPlus::SawVoice>* p) { delete p; }
void fm_saw_block(TestVoice<FMPlus::SawVoice>* p,const FMPlus::Tables* tables,const uint32_t* controls,
                  int32_t note,uint32_t* out,uint32_t* xs,uint32_t* ys,uint32_t* ring,uint64_t* state) {
    std::array<uint32_t,8> params{};
    std::copy(controls,controls+8,params.begin());
    const uint64_t pitch=p->pitch.advance(note,params[7],*tables);
    FMPlus::Words16 result{};
    p->engine.render(params,pitch,p->pitch.current,*tables,result);
    std::copy(result.begin(),result.end(),out);
    std::copy(p->engine.x.begin(),p->engine.x.end(),xs);
    std::copy(p->engine.y.begin(),p->engine.y.end(),ys);
    std::copy(p->engine.ring.begin(),p->engine.ring.end(),ring);
    for(int i=0;i<5;++i) {state[i]=p->engine.countdowns[i];state[5+i]=p->engine.previousInverse[i];}
    state[10]=p->engine.position;state[11]=p->engine.selector;
    state[12]=p->engine.integrator;state[13]=p->engine.filterA;
    state[14]=FMPlus::word(p->engine.filterPrev);state[15]=p->engine.oldFilterIndex;
    state[16]=p->engine.oldDecay;
}
}
