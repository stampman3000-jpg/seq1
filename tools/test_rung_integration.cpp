// Isolated routing/save compatibility test; no device and no user slots.
#include "Globals.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>

static void Verify(const Track& t) {
    assert(t.engineType==ENGINE_SYNTH && t.algorithm==ALGO_RUNG);
    assert(t.coarse2==-72 && t.morph2==99 && t.fmFeedback==88);
    assert(t.steps[0].params.coarse2==-48);
    assert(t.steps[0].params.morph2==65);
    assert(t.steps[0].params.fmFeedback==99);
    assert(ResolveTrackAlgorithm(t,t.steps[0].params)==ALGO_RUNG);
}
int main(int argc,char** argv) {
    assert(argc==2);std::filesystem::current_path(argv[1]);
    for(const char* d:{"presets","patterns","projects"})std::filesystem::create_directory(d);
    static_assert(ALGO_RUNG==4 && ALGO_COMB==3 && LENG_RUNG==6,"existing enum IDs shifted");
    for(int engine=0;engine<LOGICAL_ENGINE_COUNT;++engine) {
        Track t;SetLogicalEngine(t,engine);
        assert(LogicalEngineFrom(t.engineType,t.algorithm)==engine);
        SanitizeTrackEngine(t,0);assert(LogicalEngineFrom(t.engineType,t.algorithm)==engine);
    }
    tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_RUNG);
    auto& t=tracks[0];t.coarse2=-72;t.morph2=99;t.fmFeedback=88;
    t.steps[0].params.coarse2=-48;t.steps[0].params.morph2=65;t.steps[0].params.fmFeedback=99;
    // Leftover Dual/FM algorithm locks cannot hijack this engine.
    t.steps[0].params.algorithm=ALGO_CARRIER_MOD;
    Verify(t);
    SetLogicalEngine(t,LENG_RUNG);Verify(t); // reselecting preserves the patch
    assert(SavePattern(0,0,"rung"));assert(SaveSoundPreset(0,0,"rung"));
    patterns[1].tracks[0]=t;assert(SaveProject(0,"rung"));
    tracks[0]=Track{};assert(LoadPattern(0,"slot_0_rung"));Verify(tracks[0]);
    tracks[0]=Track{};assert(LoadProject("slot_0_rung"));Verify(patterns[1].tracks[0]);
    tracks[0]=Track{};assert(LoadSoundPreset(0,"slot_0_rung"));
    assert(tracks[0].algorithm==ALGO_RUNG && tracks[0].coarse2==-72 && tracks[0].morph2==99 && tracks[0].fmFeedback==88);
    Track dual;dual.algorithm=ALGO_PARALLEL;StepParams sp;sp.algorithm=ALGO_RUNG;
    assert(ResolveTrackAlgorithm(dual,sp)==ALGO_PARALLEL);
    std::cout<<"PASS RUNG routing, defaults, stable enum IDs, preset/pattern/project round trips and algorithm-lock isolation\n";
}
