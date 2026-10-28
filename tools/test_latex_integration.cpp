// Engine routing and save round trips in isolated slots.
#include "Globals.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
static void Verify(const Track& t) {
    assert(t.algorithm==ALGO_LATEX && t.engineType==ENGINE_SYNTH);
    assert(t.morph==72 && t.morph2==85 && t.coarse2==80 && t.fine2==45 && t.volume2==90 && t.fmFeedback==88);
    assert(t.steps[0].params.morph==99 && t.steps[0].params.coarse2==25 && t.steps[0].params.fine2==0);
    assert(ResolveTrackAlgorithm(t,t.steps[0].params)==ALGO_LATEX);
}
int main(int argc,char** argv) {
    assert(argc==2);std::filesystem::current_path(argv[1]);
    for(const char* d:{"presets","patterns","projects"})std::filesystem::create_directory(d);
    static_assert(ALGO_LATEX==6 && ALGO_PRISM==5 && ALGO_RUNG==4 && LENG_LATEX==8,"engine IDs shifted");
    for(int id=0;id<LOGICAL_ENGINE_COUNT;++id) {
        Track t;SetLogicalEngine(t,id);SanitizeTrackEngine(t,0);
        assert(LogicalEngineFrom(t.engineType,t.algorithm)==id);
    }
    tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_LATEX);auto& t=tracks[0];
    assert(t.coarse2==60 && t.fine2==35 && t.morph==60 && t.noiseVolume==0);
    t.morph=72;t.morph2=85;t.coarse2=80;t.fine2=45;t.volume2=90;t.fmFeedback=88;
    t.steps[0].params.morph=99;t.steps[0].params.coarse2=25;t.steps[0].params.fine2=0;
    t.steps[0].params.algorithm=ALGO_PARALLEL;Verify(t);SetLogicalEngine(t,LENG_LATEX);Verify(t);
    assert(SavePattern(0,0,"latex"));assert(SaveSoundPreset(0,0,"latex"));
    patterns[1].tracks[0]=t;assert(SaveProject(0,"latex"));
    tracks[0]=Track{};assert(LoadPattern(0,"slot_0_latex"));Verify(tracks[0]);
    tracks[0]=Track{};assert(LoadProject("slot_0_latex"));Verify(patterns[1].tracks[0]);
    tracks[0]=Track{};assert(LoadSoundPreset(0,"slot_0_latex"));
    assert(tracks[0].algorithm==ALGO_LATEX && tracks[0].coarse2==80 && tracks[0].fine2==45 && tracks[0].volume2==90);
    Track dual;StepParams sp;sp.algorithm=ALGO_LATEX;
    assert(ResolveTrackAlgorithm(dual,sp)==ALGO_PARALLEL);
    std::cout<<"PASS LATEX routing, defaults, enum IDs, control/lock save round trips and algorithm isolation\n";
}
