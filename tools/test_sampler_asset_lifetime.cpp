// Exercises the real sample, pattern, project and sound loaders in disposable
// folders. No audio device or user files are opened.
#include "Globals.hpp"
#include "Sampler_Engine.hpp"
#include <cassert>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <utility>

extern void InitVolumeCurve();

static void Wav(const char* path) {
    std::ofstream f(path,std::ios::binary);
    auto u16=[&](uint16_t v){ f.put(v&255); f.put(v>>8); };
    auto u32=[&](uint32_t v){ u16(v&65535); u16(v>>16); };
    f.write("RIFF",4); u32(36+4096*2); f.write("WAVEfmt ",8); u32(16);
    u16(1); u16(1); u32(32000); u32(64000); u16(2); u16(16);
    f.write("data",4); u32(4096*2);
    for(int i=0;i<4096;++i) u16(uint16_t(int16_t((i%128)*100-6400)));
}

static void StartVoices() {
    g_globalActiveGrains=0;
    for(auto& row:g_samplerVoices) for(auto& v:row) v=SamplerVoice{};
    tracks[0]=Track{}; tracks[0].engineType=ENGINE_SAMPLER;
    tracks[0].algorithm=ALGO_GRANULAR; tracks[0].sampleSlot=0;
    tracks[0].sampleLength=99; tracks[0].volume=99; tracks[0].grainSize=30;
    tracks[0].grainDensity=99; tracks[0].localTick=0;
    tracks[1]=tracks[0]; tracks[1].sampleSlot=1;
    auto trigger=[](int track, int voice, int slot) {
        auto& data=g_samplePool[slot].pcmData;
        auto& v=g_samplerVoices[track][voice];
        v.Trigger(data.data(),uint32_t(data.size()),0,0,0,0,3);
        for(int i=0;i<200;++i) v.Process(track);
        assert(v.active);
    };
    trigger(0,0,0); trigger(0,1,0); trigger(1,0,1);
    assert(g_globalActiveGrains>0);
}

static int CountGrains(const SamplerVoice& voice) {
    int count=0; for(const auto& g:voice.grainPool) if(g.active) ++count;
    return count;
}
static void CheckSlot0Stopped(bool slot1ShouldContinue) {
    for(int n=0;n<2;++n) {
        auto& v=g_samplerVoices[0][n];
        assert(!v.active && !v.choking && !v.sampleBuffer && v.stage==SamplerVoice::ENV_IDLE);
        assert(CountGrains(v)==0 && v.Process(0)==0.0f);
    }
    auto& other=g_samplerVoices[1][0];
    if(slot1ShouldContinue) {
        assert(other.active && other.sampleBuffer==g_samplePool[1].pcmData.data());
        assert(g_globalActiveGrains==CountGrains(other));
        other.Process(1);
    } else {
        assert(!other.active && other.sampleBuffer==nullptr && g_globalActiveGrains==0);
    }
}
static void OldAssets() {
    g_samplePool[0].name="old";g_samplePool[0].pcmData.assign(4096,1000);
    g_samplePool[1].name="other";g_samplePool[1].pcmData.assign(4096,3000);
}
int main(int argc,char** argv) {
    if(argc!=2)return 2;
    std::filesystem::current_path(argv[1]);
    for(const auto* name:{"samples","presets","patterns","projects"})
        std::filesystem::create_directories(name);
    Wav("samples/new.wav");g_sampleRate=48000;InitVolumeCurve();

    OldAssets(); StartVoices();
    assert(!LoadSampleToPool(0,"missing"));
    assert(g_samplerVoices[0][0].active && g_samplerVoices[0][1].active);
    assert(LoadSampleToPool(0,"new")); CheckSlot0Stopped(true);

    // Save a pattern with a reference to new, then replace the current asset
    // and keep multiple voices live while the saved sample is restored.
    OldAssets(); tracks[0]=Track{}; tracks[0].engineType=ENGINE_SAMPLER;
    tracks[0].sampleSlot=0;g_samplePool[0].name="new";
    assert(SavePattern(0,0,"fixture"));
    OldAssets(); StartVoices();
    assert(LoadPattern(0,"slot_0_fixture")); CheckSlot0Stopped(true);

    // A missing pattern sample clears the old slot: its voices must stop too.
    OldAssets(); tracks[0]=Track{};tracks[0].engineType=ENGINE_SAMPLER;
    tracks[0].sampleSlot=0;g_samplePool[0].name="missing";
    assert(SavePattern(0,1,"missing"));
    OldAssets();StartVoices();
    assert(LoadPattern(0,"slot_1_missing"));CheckSlot0Stopped(true);

    OldAssets(); tracks[0]=Track{};tracks[0].engineType=ENGINE_SAMPLER;
    tracks[0].sampleSlot=0;g_samplePool[0].name="new";
    assert(SaveSoundPreset(0,0,"fixture"));
    OldAssets();StartVoices();
    assert(LoadSoundPreset(0,"slot_0_fixture"));CheckSlot0Stopped(true);

    OldAssets();g_samplePool[0].name="new";g_samplePool[1].name="Empty";
    assert(SaveProject(0,"fixture"));
    OldAssets();StartVoices();
    assert(LoadProject("slot_0_fixture"));CheckSlot0Stopped(false);
    std::cout<<"PASS: sample replacement, missing asset and pattern/project/preset loads safely retire matching voices and grains\n";
}
