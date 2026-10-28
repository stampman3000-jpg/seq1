// Offline LATEX voice and WAV test. AUDIO_ENGINE_SOURCE points at the source
// under test; baseline builds use --guard-only and never instantiate LATEX.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main
#include "Latex_Engine.hpp"
#include <chrono>

static void Defaults() {
    Common(ALGO_LATEX);
    Track& t=tracks[0];
    t.morph=60; t.coarse=0; t.fine=0; t.volume=85;
    t.attack=0; t.decay=65; t.sustain=75; t.release=25;
    t.morph2=25; t.coarse2=60; t.fine2=35; t.volume2=75;
    t.attack2=0; t.decay2=75; t.sustain2=70; t.release2=20;
    t.fmFeedback=65; t.filterCutoff=95; t.filterResonance=10;
    t.noiseVolume=0; t.masterVolume=99;
}
static Render LatexRun(float hz, int releaseAt=-1, int velocity=3, int depth=0, int sweep=0) {
    static SynthVoice voice;
    voice=SynthVoice{};
    voice.Trigger(hz,depth,sweep,velocity);
    Render r; r.samples.reserve(kFrames);
    double early=0,late=0;
    for(int i=0;i<kFrames;++i) {
        if(i==releaseAt) voice.Release();
        const float x=voice.Process(0);
        Require(std::isfinite(x),"LATEX nonfinite output");
        r.samples.push_back(x);
        r.peak=std::max(r.peak,std::fabs(x));
        if(i<2400) early+=double(x)*x;
        if(i>=36000) late+=double(x)*x;
        uint32_t bits;std::memcpy(&bits,&x,sizeof(bits));
        r.hash^=bits;r.hash*=1099511628211ull;
    }
    r.firstRms=std::sqrt(early/2400.0);r.lateRms=std::sqrt(late/12000.0);
    return r;
}
static double Difference(const Render& a,const Render& b) {
    double aa=0,bb=0,ab=0;
    for(int i=8000;i<16000;++i) {aa+=double(a.samples[i])*a.samples[i];bb+=double(b.samples[i])*b.samples[i];ab+=double(a.samples[i])*b.samples[i];}
    if(aa<1e-9 || bb<1e-9)return 0;
    return std::sqrt(std::max(0.0,2.0-2.0*ab/std::sqrt(aa*bb)));
}
static void Guard(const char* name,int algo) {
    Common(algo);tracks[0].volume2=75;
    const Render r=Run(220.0f,25,40,algo==ALGO_PERC);
    std::cout<<"GUARD "<<name<<" hash="<<r.hash<<'\n';
}
static void Report(const char* name,const Render& r,const fs::path& out) {
    std::cout<<"LATEX "<<name<<" hash="<<r.hash<<" peak="<<r.peak<<" early="<<r.firstRms<<" late="<<r.lateRms<<'\n';
    SaveWav(out/(std::string(name)+".wav"),r.samples);
}
int main(int argc,char** argv) {
 try {
    g_sampleRate=48000;InitSineLut();InitVolumeCurve();
    Guard("FM",ALGO_CARRIER_MOD);Guard("DUAL",ALGO_PARALLEL);Guard("PERC",ALGO_PERC);
    Guard("COMB",ALGO_COMB);Guard("RUNG",ALGO_RUNG);Guard("PRISM",ALGO_PRISM);
    if(argc>1 && std::string(argv[1])=="--guard-only")return 0;
    const fs::path out=argc>1?fs::path(argv[1]):fs::path("build/engine-previews/latex");fs::create_directories(out);
    Defaults();const Render def=LatexRun(220);Report("default_rubber",def,out);
    Require(def.firstRms>0.01 && def.lateRms>0.005 && def.peak<1.0f,"default level or sustain");
    Defaults();tracks[0].morph=0;const Render noGrip=LatexRun(220);
    Require(noGrip.peak<1e-8,"GRIP 0 excited waveguide");
    Defaults();tracks[0].volume2=0;const Render noPush=LatexRun(220);
    Require(noPush.peak<1e-8,"PUSH 0 excited waveguide");
    Defaults();tracks[0].morph2=0;const Render rubber=LatexRun(220);Report("rubber",rubber,out);
    Defaults();tracks[0].morph2=99;const Render glass=LatexRun(220);Report("glass_squeal",glass,out);
    Defaults();tracks[0].coarse2=99;tracks[0].morph=95;const Render scrape=LatexRun(220);Report("hard_scrape",scrape,out);
    std::cout<<"DIFF surface="<<Difference(rubber,glass)<<" speed="<<Difference(def,scrape)<<'\n';
    Require(Difference(rubber,glass)>0.15,"SURFACE barely changes sound");
    Defaults();tracks[0].fine2=99;const Render bridge=LatexRun(220);
    Require(Difference(def,bridge)>0.10,"POSITION barely changes sound");
    Defaults();tracks[0].fmFeedback=0;const Render loose=LatexRun(220);
    Require(Difference(def,loose)>0.10 || loose.lateRms<def.lateRms*0.5,"TENSION barely changes sound");
    Defaults();tracks[0].coarse2=0;const Render slow=LatexRun(220);
    Require(Difference(def,slow)>0.10,"SPEED barely changes sound");
    Defaults();tracks[0].volume2=25;const Render light=LatexRun(220);
    Require(Difference(def,light)>0.10 || light.lateRms<def.lateRms*0.5,"PUSH barely changes friction");
    Defaults();tracks[0].morph=25;const Render gentle=LatexRun(220);
    Require(Difference(def,gentle)>0.10 || gentle.lateRms<def.lateRms*0.5,"GRIP barely changes friction");
    // Every LATEX performance parameter uses the existing step-lock helper.
    auto LockEqualsTrack=[](int StepParams::*stepField,int Track::*trackField,int value,const char* label){
        Defaults();tracks[0].steps[0].params.*stepField=value;
        const uint64_t locked=LatexRun(220).hash;
        tracks[0].steps[0].params.*stepField=-1;
        tracks[0].*trackField=value;
        Require(LatexRun(220).hash==locked,std::string(label)+" step lock differs from track");
    };
    LockEqualsTrack(&StepParams::morph,&Track::morph,85,"GRIP");
    LockEqualsTrack(&StepParams::morph2,&Track::morph2,85,"SURFACE");
    LockEqualsTrack(&StepParams::coarse2,&Track::coarse2,85,"SPEED");
    LockEqualsTrack(&StepParams::fine2,&Track::fine2,85,"POSITION");
    LockEqualsTrack(&StepParams::volume2,&Track::volume2,85,"PUSH");
    LockEqualsTrack(&StepParams::fmFeedback,&Track::fmFeedback,85,"TENSION");
    Defaults();tracks[0].volume=0;
    Require(LatexRun(220).peak==0.0f,"output level zero leaked LATEX");
    tracks[0].noiseVolume=85;
    Require(LatexRun(220).peak>0.01f,"shared noise AHD path inaudible");
    tracks[0].masterVolume=0;
    Require(LatexRun(220).peak==0.0f,"master zero leaked LATEX");
    Defaults();Require(LatexRun(220,-1,3,55,30).hash!=def.hash,"PD/PT inactive");
    const Render soft=LatexRun(220,-1,1);
    for(int i=0;i<kFrames;++i)
        Require(std::fabs(soft.samples[i]-def.samples[i]*0.33f)<0.00001f,"velocity changed waveform");
    static SynthVoice retrigger;
    Defaults();retrigger=SynthVoice{};retrigger.Trigger(220,0,0,3);
    for(int i=0;i<1000;++i)Require(std::isfinite(retrigger.Process(0)),"before retrigger");
    retrigger.Trigger(330,0,0,3);
    for(int i=0;i<1000;++i)Require(std::isfinite(retrigger.Process(0)),"active retrigger");
    retrigger.Choke();
    for(int i=0;i<300;++i)Require(std::isfinite(retrigger.Process(0)),"choke nonfinite");
    Require(!retrigger.active,"choke failed");
    Defaults();tracks[0].sustain=99;tracks[0].sustain2=99;
    Require(LatexRun(220,9600).lateRms<0.005,"release failed");
    for(int rate:{32000,44100,48000,96000}) {
        g_sampleRate=rate;
        const float position=0.20f+0.60f*(35.0f/99.0f);
        const float minHz=rate*std::max(position,1.0f-position)/float(Latex::kSideSize-2);
        const float maxHz=rate*std::min(position,1.0f-position);
        std::cout<<"RANGE "<<rate<<" Hz model delay limits "<<minHz<<".."<<maxHz<<'\n';
        for(int filter=0;filter<5;++filter) {
            Defaults();auto& t=tracks[0];t.morph=99;t.morph2=99;t.coarse2=99;t.fine2=99;t.volume=99;t.volume2=99;t.fmFeedback=99;t.filterType=filter;t.filterResonance=99;
            for(float hz:{8.18f,220.0f,12543.85f})Require(LatexRun(hz).peak<1.1f,"extreme runaway");
        }
    }
    g_sampleRate=48000;Defaults();
    for(int t=1;t<8;++t){tracks[t]=tracks[0];g_trackVoiceMod[t]=TrackVoiceMod{};}
    static std::array<SynthVoice,32> voices;
    float checksum=0;
    for(int v=0;v<32;++v){voices[v]=SynthVoice{};voices[v].Trigger(110+v*7,0,0,3);}
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<8192;++i)for(int v=0;v<32;++v)checksum+=voices[v].Process(v/4);
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    Require(std::isfinite(checksum),"bench nonfinite");
    std::cout<<"BENCH 32 LATEX voices "<<ms<<" ms / 170.667 ms audio checksum="<<checksum<<'\n';
    std::cout<<"PASS LATEX waveguide, isolation, envelope, extremes\n";return 0;
 }catch(const std::exception& e){std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
