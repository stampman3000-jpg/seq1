// Reuse the real-voice offline fixtures and WAV writer; no audio device starts.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main

static Render CharacterRun(float hz,int depth,int sweep,bool perc,int velocity=3,int releaseAt=-1) {
    static SynthVoice voice;
    voice=SynthVoice{};
    voice.Trigger(hz,depth,sweep,velocity,false,0,0,perc);
    Render result;result.samples.reserve(kFrames);
    double energy=0,derivative=0;float previous=0;
    for(int i=0;i<kFrames;++i) {
        if(i==releaseAt)voice.Release();
        float x=voice.Process(0);
        Require(std::isfinite(x),"nonfinite character output");
        Require(!perc||fabsf(x)<=1.00001f,"Perc per-voice ceiling exceeded");
        result.samples.push_back(x);result.peak=std::max(result.peak,fabsf(x));
        energy+=(double)x*x;derivative+=(double)(x-previous)*(x-previous);previous=x;
        uint32_t bits;std::memcpy(&bits,&x,sizeof(bits));result.hash^=bits;result.hash*=1099511628211ull;
    }
    result.firstRms=std::sqrt(energy/kFrames);
    result.lateRms=energy>1e-15?std::sqrt(derivative/energy):0;
    return result;
}
static void CharacterReport(const char* name,const Render& r,const fs::path& out,bool raw=false) {
    std::cout<<"CHAR "<<name<<" hash="<<r.hash<<" peak="<<std::setprecision(9)<<r.peak
             <<" rms="<<r.firstRms<<" roughness="<<r.lateRms<<'\n';
    // Common 6 dB preview headroom: keep the gain comparison audible without
    // clipping a String transient in the 16-bit audition files.
    std::vector<float> preview=r.samples;
    for(float& x:preview)x*=0.5f;
    SaveWav(out/(std::string(name)+".wav"),preview);
    if(raw) {
        std::ofstream f(out/(std::string(name)+".f32"),std::ios::binary);
        f.write(reinterpret_cast<const char*>(r.samples.data()),r.samples.size()*sizeof(float));
    }
}
int main(int argc,char** argv) {
 try {
    const fs::path out=argc>1?fs::path(argv[1]):fs::path("build/audio-character/current");
    fs::create_directories(out);g_sampleRate=48000;InitVolumeCurve();InitSineLut();
    Common(ALGO_CARRIER_MOD);tracks[0].volume2=75;CharacterReport("FM",CharacterRun(220,25,40,false),out);
    Common(ALGO_PARALLEL);tracks[0].volume2=75;CharacterReport("DUAL",CharacterRun(220,25,40,false),out);

    Common(ALGO_PERC);CharacterReport("CLEAN_KICK",CharacterRun(55,53,30,true),out);
    Common(ALGO_PERC);tracks[0].volume2=85;tracks[0].fmFeedback=45;tracks[0].morph2=66;tracks[0].fine2=23;
    CharacterReport("CLEAN_FB45",CharacterRun(180,15,20,true),out);
    Common(ALGO_PERC);tracks[0].volume2=94;tracks[0].coarse2=9;tracks[0].fine2=35;
    tracks[0].fmFeedback=95;tracks[0].morph2=90;tracks[0].decay=75;tracks[0].decay2=70;
    CharacterReport("RUST_CLANG",CharacterRun(220,0,0,true),out);
    Common(ALGO_PERC);tracks[0].volume2=75;tracks[0].coarse2=3;tracks[0].fine2=-37;
    tracks[0].fmFeedback=85;tracks[0].decay=90;tracks[0].decay2=90;
    CharacterReport("BROKEN_BELL",CharacterRun(330,0,0,true),out);
    Common(ALGO_PERC);tracks[0].volume2=99;tracks[0].coarse2=16;tracks[0].fine2=-29;
    tracks[0].fmFeedback=99;tracks[0].morph=66;tracks[0].morph2=80;
    tracks[0].decay2=35;tracks[0].noiseVolume=25;
    CharacterReport("WIRE_SNAP",CharacterRun(150,20,22,true),out);
    Common(ALGO_PERC);tracks[0].volume2=65;tracks[0].coarse2=0;tracks[0].fine2=13;
    tracks[0].fmFeedback=94;tracks[0].decay=80;tracks[0].decay2=65;tracks[0].morph2=50;
    CharacterReport("BASS_FRACTURE",CharacterRun(65,65,60,true),out);

    for(int patch=0;patch<3;++patch) {
        Common(ALGO_COMB);Track& t=tracks[0];t.volume2=75;t.fmFeedback=80;
        t.morph=patch==0?15:patch==1?55:85;t.morph2=patch==0?50:85;
        t.fine=patch==0?0:20;t.fine2=patch==2?85:45;t.decay=85;t.decay2=60;
        const std::string name="STRING_"+std::to_string(patch);
        CharacterReport(name.c_str(),CharacterRun(patch==0?110:patch==1?220:440,0,0,false),out,true);
    }
    Common(ALGO_COMB);tracks[0].masterVolume=0;
    Require(CharacterRun(220,0,0,false).peak==0,"String master zero leaked");
    Common(ALGO_PERC);tracks[0].volume2=90;tracks[0].fmFeedback=99;
    tracks[0].sustain=99;tracks[0].sustain2=99;tracks[0].release=55;tracks[0].release2=55;
    Render held=CharacterRun(220,0,0,true,3,9600);
    double tail=0;for(int i=40000;i<kFrames;++i)tail+=(double)held.samples[i]*held.samples[i];
    Require(std::sqrt(tail/(kFrames-40000))<0.001,"experimental Perc did not release");
    CharacterReport("PERC_RELEASE",held,out);
    // FB has no audible path at MIX=0, and a per-step FB override must be
    // exactly equivalent to the same track value for a freshly triggered hit.
    Common(ALGO_PERC);Render isolated=CharacterRun(110,25,40,true);
    tracks[0].fmFeedback=99;
    Require(CharacterRun(110,25,40,true).hash==isolated.hash,"FB changed isolated body at MIX=0");
    tracks[0].volume2=85;tracks[0].coarse2=7;tracks[0].fine2=23;
    Render trackFeedback=CharacterRun(180,0,0,true);
    tracks[0].fmFeedback=0;tracks[0].steps[0].params.fmFeedback=99;
    Require(CharacterRun(180,0,0,true).hash==trackFeedback.hash,"FB P-lock did not select experimental range");
    Common(ALGO_COMB);tracks[0].volume2=75;tracks[0].fmFeedback=80;
    Render fullVelocity=CharacterRun(220,0,0,false);
    Render softVelocity=CharacterRun(220,0,0,false,1);
    for(int i=0;i<kFrames;++i)
        Require(fabsf(softVelocity.samples[i]-fullVelocity.samples[i]*0.33f)<0.00001f,"String velocity dynamics changed");
    // Parameter extremes at three actual processing rates and all filter types.
    for(int rate : {44100,48000,96000}) {
        g_sampleRate=rate;
        for(int filterType=0;filterType<5;++filterType) {
            Common(ALGO_PERC);Track& t=tracks[0];
            t.volume=99;t.volume2=99;t.fmFeedback=99;t.morph=99;t.morph2=99;
            t.coarse2=16;t.fine2=99;t.filterType=filterType;t.filterResonance=99;
            t.noiseVolume=99;t.decay=99;t.decay2=99;t.noiseDecay=99;
            CharacterRun(rate*.35f,99,0,true);
        }
    }
    // Relative DSP cost only: 32 sustained Perc voices, excluding allocation,
    // WAV writing and the master FX. This is a Mac bench, not a Pi deadline test.
    g_sampleRate=48000;Common(ALGO_PERC);
    tracks[0].fmFeedback=99;tracks[0].volume2=90;tracks[0].coarse2=7;
    tracks[0].sustain=99;tracks[0].sustain2=99;
    for(int t=1;t<8;++t) {tracks[t]=tracks[0];g_trackVoiceMod[t]=TrackVoiceMod{};}
    static std::array<SynthVoice,32> benchVoices;
    double best=1000000.0;float checksum=0;
    for(int pass=0;pass<3;++pass) {
        for(int v=0;v<32;++v) {
            benchVoices[v]=SynthVoice{};
            benchVoices[v].Trigger(110.0f+v*7.0f,0,0,3,false,0,0,true);
        }
        for(int i=0;i<256;++i)for(int v=0;v<32;++v)checksum+=benchVoices[v].Process(v/4);
        auto start=std::chrono::steady_clock::now();
        for(int i=0;i<8192;++i)for(int v=0;v<32;++v)checksum+=benchVoices[v].Process(v/4);
        double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        best=std::min(best,seconds);
    }
    Require(std::isfinite(checksum),"nonfinite polyphonic benchmark");
    std::cout<<"BENCH 32 sustained Perc voices: "<<best*1000.0<<" ms / 170.667 ms audio (voice DSP only) checksum="<<checksum<<'\n';
    std::cout<<"PASS character fixtures, velocity, zero master, note-off, MIX isolation, FB P-locks and extremes at 44.1/48/96 kHz\n";
    return 0;
 } catch(const std::exception& e) {std::cerr<<"FAIL: "<<e.what()<<'\n';return 1;}
}
