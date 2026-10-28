// Offline PRISM voice test. Compile with AUDIO_ENGINE_SOURCE as test_perc_dsp.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main
#include "Prism_Engine.hpp"

#include <chrono>

static Render PrismRun(float hz, int velocity = 3, int releaseAt = -1,
                       int depth = 0, int sweep = 0) {
    static SynthVoice voice;
    voice = SynthVoice{};
    voice.Trigger(hz, depth, sweep, velocity);
    Render r;
    r.samples.reserve(kFrames);
    double early = 0.0, late = 0.0;
    for (int i = 0; i < kFrames; ++i) {
        if (i == releaseAt) voice.Release();
        const float x = voice.Process(0);
        Require(std::isfinite(x), "PRISM nonfinite output");
        r.samples.push_back(x);
        r.peak = std::max(r.peak, fabsf(x));
        if (i < 2400) early += double(x) * x;
        if (i >= 36000) late += double(x) * x;
        uint32_t bits;
        std::memcpy(&bits, &x, sizeof(bits));
        r.hash ^= bits;
        r.hash *= 1099511628211ull;
    }
    r.firstRms = std::sqrt(early / 2400.0);
    r.lateRms = std::sqrt(late / 12000.0);
    return r;
}

static void Defaults() {
    Common(ALGO_PRISM);
    Track& t = tracks[0];
    t.morph=25; t.morph2=33; t.coarse=0; t.fine=0;
    t.coarse2=55; t.fine2=0; t.fmFeedback=20;
    t.volume=85; t.volume2=25;
    t.attack=0; t.decay=65; t.sustain=70; t.release=25;
    t.attack2=0; t.decay2=70; t.sustain2=0; t.release2=30;
    t.filterCutoff=90; t.filterResonance=10;
    t.noiseVolume=0; t.masterVolume=99;
}

static void Report(const char* name, const Render& r, const fs::path& out) {
    std::cout << "PRISM " << name << " hash=" << r.hash
              << " peak=" << r.peak << " rms=" << r.firstRms << '\n';
    SaveWav(out / (std::string(name) + ".wav"), r.samples);
}

// Shape distance after removing gain. A hash difference alone can be a tiny
// phase/gain change; this measures timbre over a fixed-pitch, steady window.
static double ShapeDistance(const Render& a, const Render& b, int start=8000, int end=16000) {
    double aa=0, bb=0, ab=0;
    for (int i=start; i<end; ++i) {
        aa += double(a.samples[i])*a.samples[i];
        bb += double(b.samples[i])*b.samples[i];
        ab += double(a.samples[i])*b.samples[i];
    }
    Require(aa>1e-8 && bb>1e-8, "silent shape comparison");
    return std::sqrt(std::max(0.0, 2.0-2.0*ab/std::sqrt(aa*bb)));
}

static void Guard(const char* name, int algo) {
    Common(algo);
    tracks[0].volume2=75;
    const Render r=Run(220.0f,25,40,algo==ALGO_PERC);
    std::cout << "GUARD " << name << " hash=" << r.hash << '\n';
}

int main(int argc, char** argv) {
 try {
    g_sampleRate=48000; InitSineLut(); InitVolumeCurve();
    Guard("FM",ALGO_CARRIER_MOD);
    Guard("DUAL",ALGO_PARALLEL);
    Guard("PERC",ALGO_PERC);
    Guard("COMB",ALGO_COMB);
    Guard("RUNG",ALGO_RUNG);
    if (argc>1 && std::string(argv[1])=="--guard-only") return 0;
    const fs::path out=argc>1?fs::path(argv[1]):fs::path("build/engine-previews/prism");
    fs::create_directories(out);

    Defaults(); const Render def=PrismRun(220.0f);
    Require(def.firstRms>0.01 && def.peak<2.0f,"default PRISM level");
    Report("default_vowel",def,out);

    Defaults(); tracks[0].coarse2=0; tracks[0].volume2=0; tracks[0].sustain=99;
    tracks[0].fmFeedback=0; tracks[0].morph=0; tracks[0].morph2=0;
    const Render glass=PrismRun(220.0f);
    Report("glass",glass,out);
    tracks[0].morph=99; const Render glassEnd=PrismRun(220.0f);
    Report("glass_scan99",glassEnd,out);
    Require(ShapeDistance(glass,glassEnd)>0.30,"SCAN failed to change timbre strongly");
    tracks[0].morph=0; tracks[0].morph2=33; const Render vowel=PrismRun(220.0f);
    Report("vowel",vowel,out);
    tracks[0].morph2=66; const Render wire=PrismRun(220.0f);
    Report("wire",wire,out);
    tracks[0].morph2=99; const Render alien=PrismRun(220.0f);
    Report("alien",alien,out);
    Require(ShapeDistance(glass,vowel)>0.30 && ShapeDistance(vowel,wire)>0.30
            && ShapeDistance(wire,alien)>0.30,"BANK failed to change timbre strongly");

    Defaults(); tracks[0].coarse2=0; tracks[0].volume2=0;
    const Render travel0=PrismRun(220.0f);
    tracks[0].coarse2=99; const Render travel99=PrismRun(220.0f);
    Require(ShapeDistance(travel0,travel99,400,2400)>0.15,"TRAVEL failed to move scan");
    Report("travel99",travel99,out);

    Defaults(); tracks[0].coarse2=0; tracks[0].volume2=0; tracks[0].fmFeedback=0;
    const Render warp0=PrismRun(220.0f);
    tracks[0].fmFeedback=99; const Render warp99=PrismRun(220.0f);
    Require(ShapeDistance(warp0,warp99)>0.30,"WARP failed to change timbre strongly");
    Report("warp99",warp99,out);
    double warpMean=0.0;
    for(int i=12000;i<36000;++i) warpMean+=warp99.samples[i];
    Require(fabs(warpMean/24000.0)<0.01,"WARP added sustained DC");
    Defaults(); tracks[0].coarse2=0; tracks[0].volume2=0;
    const Render grit0=PrismRun(220.0f);
    tracks[0].fine2=99; const Render grit99=PrismRun(220.0f);
    Require(ShapeDistance(grit0,grit99)>0.05,"GRIT failed to change timbre");
    Report("grit99",grit99,out);
    double gritMean=0.0;
    for(int i=12000;i<36000;++i) gritMean+=grit99.samples[i];
    Require(fabs(gritMean/24000.0)<0.01,"GRIT added sustained DC");

    // A pitch or warp sweep across a mip boundary must fade between tables.
    // Hold phase fixed so a discontinuity cannot hide behind normal cycling.
    for(float warp : {0.0f,0.4f,1.0f}) {
        float last=0.0f;
        bool first=true;
        for(float hz=40.0f; hz<=4000.0f; hz+=0.25f) {
            const float pos=Prism::SafeMip(hz,48000.0f,warp);
            const int m=int(pos);
            const float a=Prism::Lookup(0.237f,0.48f,0.52f,m);
            const float b=Prism::Lookup(0.237f,0.48f,0.52f,std::min(m+1,Prism::kMipCount-1));
            const float x=a+(b-a)*(pos-float(m));
            Require(std::isfinite(x),"mip sweep nonfinite");
            if(!first) Require(fabsf(x-last)<0.02f,"mip boundary discontinuity");
            last=x; first=false;
        }
    }

    Defaults(); tracks[0].volume=0; tracks[0].volume2=85;
    Require(PrismRun(220.0f).peak>0.01,"SUB inaudible with main at zero");
    tracks[0].volume2=0;
    Require(PrismRun(220.0f).peak==0.0f,"both layers muted but PRISM leaked");
    tracks[0].noiseVolume=85;
    Require(PrismRun(220.0f).peak>0.01,"noise AHD path inaudible");
    tracks[0].masterVolume=0;
    Require(PrismRun(220.0f).peak==0.0f,"master zero leaked PRISM");

    Defaults(); const Render normal=PrismRun(220.0f);
    Require(PrismRun(220.0f,3,-1,55,30).hash!=normal.hash,"PD/PT path inactive");
    const Render soft=PrismRun(220.0f,1);
    for(int i=0;i<kFrames;++i)
        Require(fabsf(soft.samples[i]-normal.samples[i]*0.33f)<0.00001f,"velocity changed");
    tracks[0].steps[0].params.fmFeedback=90;
    const Render lock=PrismRun(220.0f);
    tracks[0].steps[0].params.fmFeedback=-1; tracks[0].fmFeedback=90;
    Require(PrismRun(220.0f).hash==lock.hash,"WARP step lock differs from track");
    Defaults(); tracks[0].steps[0].params.morph2=99;
    const Render bankLock=PrismRun(220.0f);
    tracks[0].steps[0].params.morph2=-1; tracks[0].morph2=99;
    Require(PrismRun(220.0f).hash==bankLock.hash,"BANK step lock differs from track");
    Defaults(); tracks[0].sustain=99; tracks[0].sustain2=99;
    Require(PrismRun(220.0f,3,9600).lateRms<0.001,"release failed");
    static SynthVoice retrigger;
    retrigger=SynthVoice{}; retrigger.Trigger(220,0,0,3);
    for(int i=0;i<1000;++i) Require(std::isfinite(retrigger.Process(0)),"before retrigger");
    retrigger.Trigger(330,0,0,3);
    for(int i=0;i<1000;++i) Require(std::isfinite(retrigger.Process(0)),"active retrigger");
    retrigger.Choke();
    for(int i=0;i<300;++i) Require(std::isfinite(retrigger.Process(0)),"choke");
    Require(!retrigger.active,"choke failed");

    for(int rate : {44100,48000,96000}) {
        g_sampleRate=rate;
        for(int f=0;f<5;++f) {
            Defaults(); Track& t=tracks[0];
            t.volume=99; t.volume2=99; t.fmFeedback=99; t.fine2=99;
            t.morph=99; t.morph2=99; t.coarse=24; t.filterType=f;
            t.filterResonance=99; t.noiseVolume=99;
            for(float hz : {20.0f,14000.0f})
                Require(PrismRun(hz).peak<4.0f,"extreme output runaway");
        }
    }
    g_sampleRate=48000;
    Defaults(); tracks[0].sustain=99; tracks[0].sustain2=99;
    for(int t=1;t<8;++t) {tracks[t]=tracks[0];g_trackVoiceMod[t]=TrackVoiceMod{};}
    static std::array<SynthVoice,32> voices;
    float checksum=0.0f;
    for(int v=0;v<32;++v) {voices[v]=SynthVoice{}; voices[v].Trigger(110.0f+v*7.0f,0,0,3);}
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<8192;++i) for(int v=0;v<32;++v) checksum+=voices[v].Process(v/4);
    const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    Require(std::isfinite(checksum),"polyphonic benchmark nonfinite");
    std::cout << "BENCH 32 PRISM voices: " << ms << " ms / 170.667 ms audio checksum=" << checksum << '\n';
    std::cout << "PASS PRISM fixed-pitch timbre, isolation, envelopes, locks, extremes\n";
    return 0;
 } catch(const std::exception& e) {std::cerr << "FAIL: " << e.what() << '\n'; return 1;}
}
