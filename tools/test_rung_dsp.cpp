// Offline voice test: compile with AUDIO_ENGINE_SOURCE as in test_perc_dsp.cpp.
// No audio device is opened. The --guard-only output can be compared byte-for-byte
// against a build using build/orbit-start/Audio_Engine.cpp.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main

#include <chrono>

static Render RungRun(float hz, int velocity = 3, int releaseAt = -1,
                      int depth = 0, int sweep = 0) {
    static SynthVoice voice;
    voice = SynthVoice{};
    voice.Trigger(hz, depth, sweep, velocity);
    Render result;
    result.samples.reserve(kFrames);
    double energy = 0.0, late = 0.0;
    for (int i = 0; i < kFrames; ++i) {
        if (i == releaseAt) voice.Release();
        const float x = voice.Process(0);
        Require(std::isfinite(x), "RUNG emitted a nonfinite sample");
        result.samples.push_back(x);
        result.peak = std::max(result.peak, fabsf(x));
        if (i < 2400) energy += (double)x*x;
        if (i >= 36000) late += (double)x*x;
        uint32_t bits;
        std::memcpy(&bits, &x, sizeof(bits));
        result.hash ^= bits;
        result.hash *= 1099511628211ull;
    }
    result.firstRms = std::sqrt(energy / 2400.0);
    result.lateRms = std::sqrt(late / 12000.0);
    return result;
}

static void RungDefaults() {
    Common(ALGO_RUNG);
    Track& t = tracks[0];
    t.morph=30; t.morph2=25; t.coarse2=-12; t.fine2=7;
    t.volume=85; t.volume2=45; t.fmFeedback=40;
    t.attack=0; t.decay=55; t.sustain=70; t.release=25;
    t.attack2=0; t.decay2=65; t.sustain2=65; t.release2=30;
    t.filterCutoff=85;
}

static void RungReport(const char* name, const Render& r, const fs::path& out) {
    std::cout << "RUNG " << name << " hash=" << r.hash
              << " peak=" << r.peak << " early_rms=" << r.firstRms
              << " late_rms=" << r.lateRms << '\n';
    SaveWav(out / (std::string(name) + ".wav"), r.samples);
}

static void GuardReport(const char* name, int algo) {
    Common(algo);
    tracks[0].volume2=75;
    const Render r=Run(220.0f,25,40,algo==ALGO_PERC);
    std::cout << "GUARD " << name << " hash=" << r.hash << '\n';
}

int main(int argc,char** argv) {
 try {
    g_sampleRate=48000; InitSineLut(); InitVolumeCurve();
    GuardReport("FM",ALGO_CARRIER_MOD);
    GuardReport("DUAL",ALGO_PARALLEL);
    GuardReport("PERC",ALGO_PERC);
    GuardReport("COMB",ALGO_COMB);
    if (argc>1 && (std::string(argv[1])=="--guard-only" || std::string(argv[1])=="--guards")) return 0;
    const fs::path out=argc>1?fs::path(argv[1]):fs::path("build/engine-previews/rung");
    fs::create_directories(out);

    RungDefaults();
    Render pitched=RungRun(220.0f);
    Require(pitched.firstRms>0.01 && pitched.peak<2.0f,"default RUNG level is wrong");
    RungReport("pitched",pitched,out);

    RungDefaults(); tracks[0].morph=75; tracks[0].fmFeedback=80; tracks[0].morph2=10;
    Render moving=RungRun(110.0f);
    Require(moving.hash!=pitched.hash,"RUNG colour/depth controls had no effect");
    RungReport("moving",moving,out);

    RungDefaults(); tracks[0].morph=99; tracks[0].fmFeedback=99;
    tracks[0].morph2=0; tracks[0].coarse2=12; tracks[0].fine2=-33;
    Render wild=RungRun(330.0f);
    Require(wild.peak<2.0f,"wild RUNG exceeded voice headroom");
    RungReport("wild",wild,out);

    // The upper MEMORY endpoint must recirculate the exact same eight bits.
    RungDefaults(); tracks[0].morph2=99; tracks[0].sustain=99; tracks[0].sustain2=99;
    static SynthVoice ring;
    ring=SynthVoice{}; ring.Trigger(880.0f,0,0,3);
#ifndef RUNG_GUARD_ONLY
    uint8_t initial=ring.rungBits;
#endif
    int edges=0; float lastPhase=ring.phase2;
    for(int i=0;i<48000 && edges<32;++i) {
        const float x=ring.Process(0);
        Require(std::isfinite(x),"MEMORY ring nonfinite");
        if(ring.phase2<lastPhase) {
            ++edges;
#ifndef RUNG_GUARD_ONLY
            if(edges%8==0) Require(ring.rungBits==initial,"MEMORY 99 failed exact 8-step repeat");
#endif
        }
        lastPhase=ring.phase2;
    }
    Require(edges==32,"MEMORY ring clock failed");
#ifndef RUNG_GUARD_ONLY
    Require(ring.rungSeed!=0,"MEMORY ring seed failed");
#endif
    RungReport("memory",RungRun(220.0f),out);

    RungDefaults(); tracks[0].volume2=0;
    Render noLogic=RungRun(220.0f);
    tracks[0].morph2=99; tracks[0].coarse2=24; tracks[0].fine2=-80;
    // With no logic and no feedback, CLOCK/MEM cannot affect the main layer.
    tracks[0].fmFeedback=0;
    Render cleanA=RungRun(220.0f);
    tracks[0].morph2=0; tracks[0].coarse2=-96; tracks[0].fine2=80;
    Render cleanB=RungRun(220.0f);
    Require(cleanA.hash==cleanB.hash,"CLOCK/MEM leaked into clean main oscillator");
    Require(noLogic.peak>0.01f,"main layer muted unexpectedly");
    tracks[0].volume2=85; tracks[0].morph2=99; tracks[0].coarse2=-12;
    Render clockSlow=RungRun(220.0f);
    tracks[0].coarse2=12;
    Require(RungRun(220.0f).hash!=clockSlow.hash,"CLOCK tune had no audible effect");
    tracks[0].volume=0; tracks[0].volume2=85;
    Require(RungRun(220.0f).peak>0.01f,"logic layer inaudible with main at zero");
    tracks[0].volume2=0; tracks[0].noiseVolume=0;
    Require(RungRun(220.0f).peak==0.0f,"both layer volumes at zero leaked");
    tracks[0].noiseVolume=85;
    Require(RungRun(220.0f).peak>0.01f,"noise AHD path inaudible");
    tracks[0].noiseVolume=0;
    tracks[0].volume2=85; tracks[0].masterVolume=0;
    Require(RungRun(220.0f).peak==0.0f,"master zero leaked RUNG");

    RungDefaults(); Render normal=RungRun(220.0f);
    Require(RungRun(220.0f,3,-1,55,30).hash!=normal.hash,"pitch sweep path inactive");
    Render soft=RungRun(220.0f,1);
    for(int i=0;i<kFrames;++i)
        Require(fabsf(soft.samples[i]-normal.samples[i]*0.33f)<0.00001f,"RUNG velocity changed");
    tracks[0].steps[0].params.fmFeedback=90;
    Render lock=RungRun(220.0f);
    Require(lock.hash!=normal.hash,"RUNG amount step lock inactive");
    tracks[0].steps[0].params.fmFeedback=-1;
    tracks[0].fmFeedback=90;
    Require(RungRun(220.0f).hash==lock.hash,"RUNG step lock differs from track value");
    RungDefaults(); tracks[0].steps[0].params.morph2=99;
    Render memoryLock=RungRun(220.0f);
    tracks[0].steps[0].params.morph2=-1; tracks[0].morph2=99;
    Require(RungRun(220.0f).hash==memoryLock.hash,"MEMORY step lock differs from track value");
    RungDefaults(); tracks[0].steps[0].params.coarse2=-36;
    Render clockLock=RungRun(220.0f);
    tracks[0].steps[0].params.coarse2=-1; tracks[0].coarse2=-36;
    Require(RungRun(220.0f).hash==clockLock.hash,"CLOCK step lock differs from track value");
    RungDefaults(); tracks[0].sustain=99; tracks[0].sustain2=99;
    Render released=RungRun(220.0f,3,9600);
    Require(released.lateRms<0.001,"RUNG failed to release");
    static SynthVoice retrigger;
    retrigger=SynthVoice{}; retrigger.Trigger(220.0f,0,0,3);
    for(int i=0;i<1000;++i) Require(std::isfinite(retrigger.Process(0)),"RUNG pre-retrigger nonfinite");
    retrigger.Trigger(330.0f,0,0,3);
    for(int i=0;i<1000;++i) Require(std::isfinite(retrigger.Process(0)),"RUNG active retrigger nonfinite");
    retrigger.Choke();
    for(int i=0;i<300;++i) Require(std::isfinite(retrigger.Process(0)),"RUNG choke nonfinite");
    Require(!retrigger.active,"RUNG choke failed to silence voice");

    RungDefaults(); tracks[0].coarse2=-96;
    Require(RungRun(220.0f).peak>0.01f,"slow CLOCK interrupted main layer");

    for(int rate : {44100,48000,96000}) {
        g_sampleRate=rate;
        for(int filterType=0;filterType<5;++filterType) {
            RungDefaults(); Track& t=tracks[0];
            t.volume=99; t.volume2=99; t.fmFeedback=99;
            t.morph=99; t.morph2=99; t.coarse2=24; t.fine2=99;
            t.filterType=filterType; t.filterResonance=99; t.noiseVolume=99;
            for(float hz : {20.0f,14000.0f}) {
                Render extreme=RungRun(hz);
                Require(extreme.peak<4.0f,"RUNG extreme output runaway");
            }
        }
    }
    g_sampleRate=48000;

    // Relative Mac cost only; the Pi audio deadline needs an on-device play test.
    RungDefaults(); tracks[0].sustain=99; tracks[0].sustain2=99;
    for(int t=1;t<8;++t) {tracks[t]=tracks[0];g_trackVoiceMod[t]=TrackVoiceMod{};}
    static std::array<SynthVoice,32> voices;
    float checksum=0.0f;
    for(int v=0;v<32;++v) {voices[v]=SynthVoice{};voices[v].Trigger(110.0f+v*7.0f,0,0,3);}
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<8192;++i)for(int v=0;v<32;++v)checksum+=voices[v].Process(v/4);
    double elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    Require(std::isfinite(checksum),"RUNG polyphonic benchmark nonfinite");
    std::cout<<"BENCH 32 RUNG voices: "<<elapsed*1000.0<<" ms / 170.667 ms audio checksum="<<checksum<<'\n';
    std::cout<<"PASS RUNG demos, MEMORY repeat, layer isolation, mute, release, velocity, lock, extremes\n";
    return 0;
 } catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
