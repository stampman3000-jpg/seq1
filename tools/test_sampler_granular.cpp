// Public-voice DSP test. No device, window, user samples or project files.
#include "Sampler_Engine.hpp"
#include "Audio_Engine.hpp"
#include "Globals.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace fs=std::filesystem;
extern void InitVolumeCurve();
static void Check(bool b,const char* message) {if(!b)throw std::runtime_error(message);}
static void Clear(SamplerVoice& v) {
    for(auto& g:v.grainPool)if(g.active){g.active=false;--g_globalActiveGrains;}
    v=SamplerVoice{};
}
static void Setup(bool granular=true) {
    tracks[0]=Track{};auto& t=tracks[0];t.engineType=ENGINE_SAMPLER;t.algorithm=granular?ALGO_GRANULAR:ALGO_SAMPLE;
    t.localTick=0;t.stepLength=16;t.volume=85;t.attack=0;t.decay=99;t.sustain=99;t.release=15;
    t.sampleLoop=granular?0:1;t.sliceDivisions=1;t.sampleStart=0;t.sampleLength=99;t.loopStart=0;t.loopEnd=99;
    t.sampleTune=0;t.fine2=0;t.bitRed=0;t.filterCutoff=99;t.filterResonance=0;t.filterEnvDepth=0;
    t.grainSize=10;t.grainDensity=0;t.grainPosition=50;t.grainScatter=0;
    g_trackVoiceMod[0]=TrackVoiceMod{};
}
static uint64_t Hash(float x,uint64_t h) {uint32_t b;memcpy(&b,&x,4);return (h^b)*1099511628211ull;}
static std::vector<float> Render(const std::vector<int16_t>& pcm,int frames,float pitch=0,bool release=false) {
    SamplerVoice voice;voice.Trigger(pcm.data(),(uint32_t)pcm.size(),pitch,0,0,0,3);
    std::vector<float> out;out.reserve(frames);
    for(int i=0;i<frames;++i) {
        if(release&&i==frames/2)voice.Release();
        float x=voice.Process(0);Check(std::isfinite(x),"nonfinite output");out.push_back(x);
    }
    Clear(voice);return out;
}
static void SaveWav(const fs::path& p,const std::vector<float>& data) {
    std::ofstream f(p,std::ios::binary);auto u16=[&](uint16_t n){f.put(n&255);f.put(n>>8);};
    auto u32=[&](uint32_t n){u16(n&65535);u16(n>>16);};
    f.write("RIFF",4);u32(36+data.size()*2);f.write("WAVEfmt ",8);u32(16);u16(1);u16(1);
    u32(48000);u32(96000);u16(2);u16(16);f.write("data",4);u32(data.size()*2);
    for(float x:data)u16((uint16_t)(int16_t)std::lround(std::clamp(x*.25f,-1.0f,1.0f)*32767));
}
static void Fixtures(const fs::path& out) {
    fs::create_directories(out);g_sampleRate=48000;InitVolumeCurve();
    std::vector<int16_t> pcm(32000);
    for(int i=0;i<32000;++i)pcm[i]=(int16_t)(12000*(sin(2*3.14159265*220*i/32000)+.25*sin(2*3.14159265*713*i/32000)));
    for(int mode=0;mode<4;++mode) {
        Setup(false);auto& t=tracks[0];t.sampleLoop=mode&1;t.sliceDivisions=mode>=2?8:1;t.sampleStart=8;t.sampleLength=72;t.loopStart=12;t.loopEnd=85;
        auto data=Render(pcm,96000,-7);
        uint64_t h=1469598103934665603ull;for(float x:data)h=Hash(x,h);
        std::cout<<"SAMPLE "<<mode<<" hash="<<h<<'\n';
    }
    const char* names[]={"stable","reverse","cloud"};
    for(int mode=0;mode<3;++mode) {
        Setup();auto& t=tracks[0];t.grainSize=mode==2?35:12;t.grainDensity=70;t.grainScatter=mode==2?70:0;
        t.grainDirection=mode==1?1:mode==2?2:0;t.grainPitchScatter=mode==2?45:0;t.grainSpray=mode==2?60:0;
        SaveWav(out/(std::string(names[mode])+".wav"),Render(pcm,96000,0,true));
    }
    Check(g_globalActiveGrains==0,"fixture grains leaked");
}
static void Timing() {
    std::vector<int16_t> pcm(32000,5000);
    for(int sr:{32000,44100,48000,96000})for(int pitch:{-24,0,24}) {
        g_sampleRate=sr;Setup();SamplerVoice v;v.Trigger(pcm.data(),pcm.size(),pitch,0,0,0,3);
        v.Process(0);auto& g=v.grainPool[0];Check(g.active&&g.ageSamples==1,"first grain delayed");
        uint32_t expected=(uint32_t)((.002f+(10.0f/99)*.998f)*sr);
        Check(g.durationSamples==expected,"incorrect duration in output samples");
        for(uint32_t i=1;i<expected;++i)v.Process(0);
        Check(!g.active&&g.ageSamples==expected,"grain duration followed pitch rather than time");
        Check(g_globalActiveGrains==0,"timing fixture leaked grains");Clear(v);
    }
}
static void BoundsAndModes() {
    g_sampleRate=48000;std::vector<int16_t> pcm(32000,18000);
    const uint32_t start=(uint32_t)(25.0f/99*pcm.size());const uint32_t end=start+(uint32_t)(25.0f/99*pcm.size());
    std::fill(pcm.begin()+start,pcm.begin()+end,0);
    for(int direction:{0,1,2}) {
        Setup();auto& t=tracks[0];t.sampleStart=0;t.sampleLength=99;
        auto& sp=t.steps[0].params;sp.sampleStart=25;sp.sampleLength=25;
        t.grainSize=30;t.grainDensity=99;t.grainPosition=99;t.grainScatter=99;
        t.grainDirection=direction;t.grainPitchScatter=99;t.grainSpray=99;
        SamplerVoice v;v.Trigger(pcm.data(),pcm.size(),24,0,0,0,3);
        for(int i=0;i<24000;++i) {
            Check(v.Process(0)==0,"grain read outside the locked SS/LEN region");
            for(const auto& g:v.grainPool)if(g.active) {
                Check(g.regionStart==start&&g.regionEnd==end,"region lock ignored");
                if(direction==0)Check(g.playbackSpeed>0,"hidden reverse still coupled to SIZE");
                if(direction==1)Check(g.playbackSpeed<0,"explicit reverse ignored");
            }
        }
        Clear(v);
    }
    Setup();tracks[0].sampleStart=99;
    auto empty=Render(pcm,1000);Check(std::all_of(empty.begin(),empty.end(),[](float x){return x==0;}),"empty region not silent");
    Setup();std::vector<int16_t> tiny(1,1000);Render(tiny,4000);
    // Scatter must no longer alter pitch or direction by itself.
    Setup();tracks[0].grainScatter=99;tracks[0].grainSize=99;tracks[0].grainDensity=99;
    SamplerVoice v;v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
    for(int i=0;i<3000;++i) {
        v.Process(0);for(auto& g:v.grainPool)if(g.active)
            Check(fabsf(g.playbackSpeed-32000.0f/48000)<0.000001f,"SCAT still changes pitch/direction");
    }
    Clear(v);
    // Algorithm P-locks must release the old pool, not retain global budget.
    Setup();tracks[0].grainDensity=99;v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
    for(int i=0;i<1000;++i)v.Process(0);Check(g_globalActiveGrains>0,"no test grains");
    tracks[0].steps[0].params.algorithm=ALGO_SAMPLE;v.Process(0);
    Check(g_globalActiveGrains==0,"Grain-to-Sample algorithm lock leaked the grain budget");Clear(v);
    // A Grain algorithm lock on a Sample track must honor sustain.
    Setup(false);tracks[0].sampleLoop=0;tracks[0].decay=0;tracks[0].sustain=99;
    tracks[0].steps[0].params.algorithm=ALGO_GRANULAR;
    v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);for(int i=0;i<2400;++i)v.Process(0);
    Check(v.active&&v.envLevel>.9f,"Grain algorithm lock ignored sustain");Clear(v);
}
static float Overlap(bool newborn) {
    Setup();tracks[0].volume=99;SamplerVoice v;v.active=true;v.stage=SamplerVoice::ENV_SUSTAIN;
    v.envLevel=1;v.envSusLevel=1;v.smoothVol=1;v.velocityScale=1;v.lastAlgorithm=ALGO_GRANULAR;
    v.cachedSpawnIntervalSamples=UINT32_MAX;v.filterUpdateCounter=0;v.filter.a3=1;v.filter.bassComp=1;
    static std::vector<int16_t> pcm(1000,6000);v.sampleBuffer=pcm.data();v.sampleLengthSamples=pcm.size();
    int count=newborn?2:1;
    for(int i=0;i<count;++i){auto& g=v.grainPool[i];g.active=true;g.startSample=0;g.regionStart=0;g.regionEnd=1000;g.regionInvLength=.001f;g.durationSamples=101;g.ageSamples=i?0:50;g.currentOffset=i?0:50;g.playbackSpeed=1;++g_globalActiveGrains;}
    float result=v.Process(0);Clear(v);return result;
}
static void ExplicitControls() {
    std::vector<int16_t> pcm(32000,1000);
    for(int mode=0;mode<3;++mode) {
        Setup();auto& sp=tracks[0].steps[0].params;
        sp.grainDirection=mode==0?2:0;
        sp.grainPitchScatter=mode==1?99:0;
        sp.grainSpray=mode==2?99:0;
        bool positive=false,negative=false,changed=false;
        for(int n=0;n<80;++n) {
            SamplerVoice v;v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
            // Trigger retains the per-voice PRNG across notes in normal use.
            v.randomSeed=1234567u+n*7919u;
            v.Process(0);float speed=v.grainPool[0].playbackSpeed;
            positive|=speed>0;negative|=speed<0;
            changed|=fabsf(fabsf(speed)-32000.0f/48000)>0.00001f;
            if(mode==1)Check(speed>=32000.0f/48000*powf(2,-1.5f/12)&&speed<=32000.0f/48000*powf(2,1.5f/12),"drift exceeded its range");
            Clear(v);
        }
        Check(positive,"explicit control produced no forward grains");
        Check(mode==0?negative:!negative,"direction lock ignored");
        Check(mode==0?!changed:changed,"drift/spray lock ignored or random direction changed pitch");
    }
}
static void BudgetAndRelease() {
    Setup();g_sampleRate=48000;tracks[0].grainSize=99;tracks[0].grainDensity=99;
    std::vector<int16_t> pcm(32000,3000);std::array<SamplerVoice,9> voices;
    for(auto& v:voices) {
        v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
        for(int i=0;i<1500;++i)v.Process(0);
        Check(g_globalActiveGrains<=MAX_GLOBAL_GRAINS,"global budget exceeded");
    }
    Check(g_globalActiveGrains==128,"budget fixture did not fill pool");
    for(auto& v:voices){v.Choke();for(int i=0;i<257;++i)v.Process(0);Clear(v);}
    Check(g_globalActiveGrains==0,"choke/cleanup leaked grain budget");
    Setup();SamplerVoice v;v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
    for(int i=0;i<6000;++i)v.Process(0);v.Release();for(int i=0;i<12000;++i)v.Process(0);
    Check(!v.active,"grain note-off failed");Check(g_globalActiveGrains==0,"release leaked grains");Clear(v);
}
static void SampleLoop() {
    Setup(false);g_sampleRate=48000;std::vector<int16_t> pcm(512,4000);SamplerVoice v;
    tracks[0].decay=99;v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
    for(int i=0;i<5000;++i)v.Process(0);Check(v.active&&v.playheadPosition<512,"Sample LP did not repeat");Clear(v);
    tracks[0].sampleLoop=0;v.Trigger(pcm.data(),pcm.size(),0,0,0,0,3);
    for(int i=0;i<5000;++i)v.Process(0);Check(!v.active,"Sample 1S did not finish");Clear(v);
}
int main(int argc,char** argv) {
 try {
    const fs::path out=argc>1?argv[1]:"build/grain-check/current";
    Fixtures(out);
    if(argc>2&&std::string(argv[2])=="--render-only")return 0;
    Timing();BoundsAndModes();Check(fabsf(Overlap(false)-Overlap(true))<0.000001f,"silent newborn grain attenuated its neighbor");
    ExplicitControls();BudgetAndRelease();SampleLoop();
    std::cout<<"PASS grain lifetime, locked bounds, independent controls, overlap gain, 128-grain budget, release and Sample looping\n";
    return 0;
 } catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
