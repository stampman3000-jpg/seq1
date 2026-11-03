// Exercises Soundboy's actual synth voice and display without opening a device.
#ifndef AUDIO_ENGINE_SOURCE
#error "Set AUDIO_ENGINE_SOURCE to an absolute Audio_Engine.cpp path"
#endif
#include AUDIO_ENGINE_SOURCE
#include "UI_Draw.hpp"
#include "UI_Screens.hpp"
#include <array>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <thread>

static uint64_t Render(int machine,int rate,int base,int lock,float modulation,int drive=0,bool hiddenLocks=false) {
    tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_FM_STATIC+machine);
    Track& trk=tracks[0];trk.localTick=0;
    trk.fmPlus[machine][0]=base;
    trk.steps[0].params.fmPlus[machine][0]=lock;
    if(hiddenLocks) {
        trk.volume=0;trk.steps[0].params.volume=0;
        trk.coarse=24;trk.fine=99;trk.steps[0].params.coarse=-12;trk.steps[0].params.fine=32;
        trk.noiseVolume=99;trk.steps[0].params.noiseVolume=99;
    }
    if(machine==3) trk.fmPlus[machine][3]=drive;
    g_trackVoiceMod[0]=TrackVoiceMod{};g_trackVoiceMod[0].fmPlus[0]=modulation;
    g_sampleRate=rate;g_fmPlusKernel.prepare(rate);
    static SynthVoice voice;
    voice=SynthVoice{};voice.Trigger(440.0f,0,0,3);
    double energy=0.0;float peak=0.0f;
    uint64_t hash=1469598103934665603ull;
    for(int i=0;i<8192;++i) {
        if(i==6000) voice.Release();
        const float x=voice.Process(0);assert(std::isfinite(x));
        energy+=double(x)*x;peak=std::max(peak,std::abs(x));
        uint32_t bits;std::memcpy(&bits,&x,sizeof(bits));hash=(hash^bits)*1099511628211ull;
    }
    if(g_fmPlusTablesReady) {
        assert(energy>1e-7 && peak<3.0f);
    } else assert(energy==0.0);
    return hash;
}
static void CheckTables(const std::filesystem::path& file,const std::filesystem::path& tmp) {
    assert(FMPlus::LoadTables(file.string().c_str(),g_fmPlusTables));
    std::ifstream in(file,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(in)),{});
    assert(data.size()>100);
    auto corrupt=data;corrupt[100]^=1;
    {std::ofstream out(tmp/"corrupt.bin",std::ios::binary);out.write(corrupt.data(),corrupt.size());}
    {std::ofstream out(tmp/"truncated.bin",std::ios::binary);out.write(data.data(),data.size()-10);}
    auto candidate=std::make_unique<FMPlus::Tables>();
    assert(!FMPlus::LoadTables((tmp/"corrupt.bin").string().c_str(),*candidate));
    assert(!FMPlus::LoadTables((tmp/"truncated.bin").string().c_str(),*candidate));
    assert(!FMPlus::LoadTables((tmp/"missing.bin").string().c_str(),*candidate));
    std::filesystem::remove(tmp/"corrupt.bin");std::filesystem::remove(tmp/"truncated.bin");
}
static void Screens(const std::filesystem::path& out) {
    std::filesystem::create_directories(out);
    std::string notes;
    UIState state{SCREEN_SYNTH,0,0,3,4,120.0,false,0,1,0,0,false,notes,false,0,"",0,0,"",0};
    constexpr int scale=3,gap=12,w=OLED_WIDTH*scale,h=OLED_HEIGHT*scale;
    const int sw=w*2+gap,sh=h*2+gap;
    std::vector<Color> sheet(size_t(sw)*sh,UI_BG);
    const char* names[]={"fm-static","fm-parallel","fm-dynamic","superwave-saw"};
    for(int machine=0;machine<4;++machine) {
        tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_FM_STATIC+machine);
        tracks[0].steps[3].params.fmPlus[machine][2]=100;
        g_hardwareEncoderClicked=true;
        CpuClearBackground(UI_BG);UiBeginFocusCapture();DrawSynthScreen(state);
        Image single{};single.data=g_oledCPUPixels;single.width=OLED_WIDTH;single.height=OLED_HEIGHT;
        single.mipmaps=1;single.format=PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
        assert(ExportImage(single,(out/(std::string(names[machine])+".png")).string().c_str()));
        const int ox=(machine%2)*(w+gap),oy=(machine/2)*(h+gap);
        for(int y=0;y<OLED_HEIGHT;++y) for(int x=0;x<OLED_WIDTH;++x)
            for(int dy=0;dy<scale;++dy) for(int dx=0;dx<scale;++dx)
                sheet[(oy+y*scale+dy)*sw+ox+x*scale+dx]=g_oledCPUPixels[y*OLED_WIDTH+x];
    }
    Image combined{};combined.data=sheet.data();combined.width=sw;combined.height=sh;
    combined.mipmaps=1;combined.format=PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    assert(ExportImage(combined,(out/"all-four.png").string().c_str()));
    g_hardwareEncoderClicked=false;
}
static double CarrierFrequency(int rate) {
    FMPlus::Player player;FMPlus::ResamplerKernel kernel;kernel.prepare(rate);
    const int controls[8]={60,64,0,0,80,0,98,64};
    const int locks[8]={-1,-1,-1,-1,-1,-1,-1,-1};const float modulation[8]={};
    double first=0,last=0;int crossings=0;float previous=0;
    for(int i=0;i<rate;++i) {
        const float x=player.sample(0,440.0f,controls,locks,modulation,g_fmPlusTables,rate,kernel);
        if(i>rate/10 && previous<0 && x>=0) {
            const double position=i-double(x)/(double(x)-previous);
            if(crossings++==0) first=position;last=position;
        }
        previous=x;
    }
    assert(crossings>300);
    return (crossings-1)*double(rate)/(last-first);
}
static void Benchmark() {
    static SynthVoice voices[32];
    for(int machine=0;machine<4;++machine) {
        tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_FM_STATIC+machine);
        tracks[0].localTick=0;g_trackVoiceMod[0]=TrackVoiceMod{};
        g_sampleRate=44100;g_fmPlusKernel.prepare(g_sampleRate);
        for(auto& voice:voices) {voice=SynthVoice{};voice.Trigger(220.0f,0,0,3);}
        constexpr int frames=4410; // 100 ms of 32 simultaneous voices
        volatile float sink=0.0f;
        const auto start=std::chrono::steady_clock::now();
        for(int i=0;i<frames;++i) for(auto& voice:voices) sink+=voice.Process(0);
        const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
        std::cout<<"Mac 32-voice CPU, machine "<<machine<<": "<<seconds*1000.0<<" ms per 100 ms audio\n";
        (void)sink;
    }
}
static void CheckLfoRouting() {
    for(auto& track:tracks) track=Track{};
    SetLogicalEngine(tracks[3],LENG_FM_DYNAMIC);
    for(int p=0;p<8;++p) {
        tracks[0].lfo1Slots[0]=ModSlot{1,3,DEST_FMPLUS_1+p,99};
        g_globalLFOValues[0][0]=0.5f;
        AccumulateTrackVoiceMods();
        for(int i=0;i<8;++i)
            assert(g_trackVoiceMod[3].fmPlus[i]==(i==p?63.5f:0.0f));
        assert(g_trackVoiceMod[0].fmPlus[p]==0.0f);
    }
}
static void CheckSilentVoiceStops() {
    tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_FM_STATIC);tracks[0].localTick=0;
    tracks[0].attack=0;tracks[0].decay=0;tracks[0].sustain=0;
    g_trackVoiceMod[0]=TrackVoiceMod{};g_sampleRate=44100;
    static SynthVoice voice;voice=SynthVoice{};voice.Trigger(440.0f,0,0,3);
    for(int i=0;i<22050;++i) voice.Process(0);
    assert(!voice.active);
}
static void CheckRealCallback() {
    globalFX.reverbMix=globalFX.delayMix=globalFX.satMix=globalFX.autoPanMix=0;
    for(int machine=0;machine<4;++machine) for(int rate:{44100,48000}) {
        for(auto& track:tracks) {track=Track{};track.muted=true;}
        Track& track=tracks[0];SetLogicalEngine(track,LENG_FM_STATIC+machine);
        track.muted=false;track.localTick=0;track.trackFxType=TRACK_FX_NONE;
        g_sampleRate=rate;g_fmPlusKernel.prepare(rate);EnsureFxRate();
        for(auto& voice:g_trackVoices[0]) voice=SynthVoice{};
        g_trackVoices[0][0].Trigger(440.0f,0,0,3);
        float samples[128];double energy=0.0;
        for(int block=0;block<200;++block) {
            ma_audio_callback(nullptr,samples,nullptr,64);
            for(float sample:samples) {assert(std::isfinite(sample));energy+=double(sample)*sample;}
        }
        assert(energy>1e-6);
    }
}
int main(int argc,char** argv) {
    if(argc==2 && std::strcmp(argv[1],"--startup-only")==0) {
        // Opt-in live device probe. No project is loaded and no note is played.
        InitAudioEngine();
        const bool opened=g_audioInitialized, tables=FMPlusTablesReady();
        const ma_context* context=opened ? ma_device_get_context(&g_audioDevice) : nullptr;
        const bool hardware=context && context->backend!=ma_backend_null;
        const char* backend=context ? ma_get_backend_name(context->backend) : "none";
        const int rate=GetAudioSampleRate(),period=GetAudioPeriodFrames();
        if(opened) std::this_thread::sleep_for(std::chrono::milliseconds(250));
        ShutdownAudioEngine();
        std::cout<<"Audio backend: "<<backend<<"; device: "<<(opened?"opened":"FAILED")
                 <<"; tables: "<<(tables?"ready":"MISSING")<<"; "<<rate<<" Hz / "<<period<<" frames\n";
        return opened && tables && hardware ? 0 : 1;
    }
    assert(argc==4);
    InitSineLut();InitVolumeCurve();
    CheckTables(argv[1],argv[2]);g_fmPlusTablesReady=true;
    for(int machine=0;machine<4;++machine) for(int rate:{44100,48000}) {
        const uint64_t ordinary=Render(machine,rate,70,-1,0);
        assert(Render(machine,rate,30,70,0)==ordinary);
        assert(Render(machine,rate,30,-1,40)==ordinary);
        assert(Render(machine,rate,30,-1,0)!=ordinary);
        assert(Render(machine,rate,70,-1,0,0,true)==ordinary);
    }
    assert(Render(3,44100,70,-1,0,0)!=Render(3,44100,70,-1,0,100));
    g_fmPlusTablesReady=false;
    Render(0,44100,70,-1,0);
    g_fmPlusTablesReady=true;
    CheckLfoRouting();CheckSilentVoiceStops();CheckRealCallback();
    const double hz441=CarrierFrequency(44100),hz480=CarrierFrequency(48000);
    assert(std::abs(hz441-440.0)<2.0 && std::abs(hz480-hz441)<0.1);
    std::cout<<"Carrier pitch: "<<hz441<<" Hz at 44.1 kHz, "<<hz480<<" Hz at 48 kHz\n";
    Screens(argv[3]);Benchmark();
    std::cout<<"PASS: Soundboy voice and callback at 44.1/48 kHz, controls, P-locks, LFO, SAW drive, missing/corrupt tables and OLEDs\n";
}
