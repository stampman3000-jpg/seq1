// Isolated routing and save checks; never opens a device or user slots.
#include "Globals.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
static void Verify(const Track& t) {
    assert(t.engineType==ENGINE_SYNTH && t.algorithm==ALGO_PRISM);
    assert(t.morph==76 && t.morph2==84 && t.coarse2==-65 && t.fine2==73 && t.fmFeedback==91);
    assert(t.steps[0].params.morph==12 && t.steps[0].params.coarse2==88 && t.steps[0].params.fine2==99);
    assert(ResolveTrackAlgorithm(t,t.steps[0].params)==ALGO_PRISM);
}
int main(int argc,char** argv) {
    assert(argc==2);std::filesystem::current_path(argv[1]);
    for(const char* d:{"presets","patterns","projects"})std::filesystem::create_directory(d);
    static_assert(ALGO_PRISM==5 && ALGO_RUNG==4 && ALGO_COMB==3 && LENG_PRISM==7,"existing engine IDs shifted");
    for(int engine=0;engine<LOGICAL_ENGINE_COUNT;++engine) {
        Track t;SetLogicalEngine(t,engine);SanitizeTrackEngine(t,0);
        assert(LogicalEngineFrom(t.engineType,t.algorithm)==engine);
    }
    tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_PRISM);auto& t=tracks[0];
    assert(t.coarse2==55 && t.fine2==0 && t.morph2==33 && t.noiseVolume==0);
    t.morph=76;t.morph2=84;t.coarse2=-65;t.fine2=73;t.fmFeedback=91;
    t.steps[0].params.morph=12;t.steps[0].params.coarse2=88;t.steps[0].params.fine2=99;
    t.steps[0].params.algorithm=ALGO_CARRIER_MOD;
    Verify(t);SetLogicalEngine(t,LENG_PRISM);Verify(t);
    assert(SavePattern(0,0,"prism"));assert(SaveSoundPreset(0,0,"prism"));
    patterns[1].tracks[0]=t;assert(SaveProject(0,"prism"));
    tracks[0]=Track{};assert(LoadPattern(0,"slot_0_prism"));Verify(tracks[0]);
    tracks[0]=Track{};assert(LoadProject("slot_0_prism"));Verify(patterns[1].tracks[0]);
    tracks[0]=Track{};assert(LoadSoundPreset(0,"slot_0_prism"));
    assert(tracks[0].algorithm==ALGO_PRISM && tracks[0].coarse2==-65 && tracks[0].fine2==73);
    Track dual;StepParams sp;sp.algorithm=ALGO_PRISM;
    assert(ResolveTrackAlgorithm(dual,sp)==ALGO_PARALLEL);
    std::cout<<"PASS PRISM routing, defaults, stable engine IDs, signed travel/grit save round trips and algorithm-lock isolation\n";
}
