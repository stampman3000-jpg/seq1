// Uses an isolated temporary working directory, never the user's project slots.
#include "Globals.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

static void CheckTrack(const Track& track,int machine,bool expectLocks) {
    assert(track.algorithm==ALGO_FM_STATIC+machine);
    for(int e=0;e<4;++e) for(int p=0;p<8;++p)
        assert(track.fmPlus[e][p]==(machine*31+e*13+p*7)%128);
    if(expectLocks) for(int s : {0,7,31}) for(int e=0;e<4;++e) for(int p=0;p<8;++p)
        assert(track.steps[s].params.fmPlus[e][p]==(s+e*19+p*11)%128);
    assert(track.lfo1Slots[0].destParam==DEST_FMPLUS_1+machine);
}
int main(int argc,char** argv) {
    assert(argc==2);std::filesystem::current_path(argv[1]);
    for(const char* name:{"patterns","projects","presets"}) std::filesystem::create_directories(name);
    for(int t=0;t<4;++t) {
        tracks[t]=Track{};SetLogicalEngine(tracks[t],LENG_FM_STATIC+t);
        for(int e=0;e<4;++e) for(int p=0;p<8;++p)
            tracks[t].fmPlus[e][p]=(t*31+e*13+p*7)%128;
        for(int s:{0,7,31}) for(int e=0;e<4;++e) for(int p=0;p<8;++p)
            tracks[t].steps[s].params.fmPlus[e][p]=(s+e*19+p*11)%128;
        tracks[t].lfo1Slots[0]=ModSlot{1,t,DEST_FMPLUS_1+t,55};
        patterns[1].tracks[t]=tracks[t];
    }
    assert(SavePattern(0,0,"machines") && SaveProject(0,"machines"));
    for(int t=0;t<4;++t) assert(SaveSoundPreset(t,t,"machine"));
    for(int t=0;t<4;++t) tracks[t]=Track{};
    assert(LoadPattern(0,"slot_0_machines"));
    for(int t=0;t<4;++t) CheckTrack(tracks[t],t,true);
    assert(LoadProject("slot_0_machines"));
    for(int t=0;t<4;++t) CheckTrack(patterns[1].tracks[t],t,true);
    for(int t=0;t<4;++t) {
        tracks[t]=Track{};
        assert(LoadSoundPreset(t,"slot_"+std::to_string(t)+"_machine"));
        CheckTrack(tracks[t],t,false);
    }
    // A truncated optional preset tail must not replace the live sound.
    const auto source=std::filesystem::path("presets/slot_0_machine.snd");
    std::ifstream input(source,std::ios::binary);
    std::string data((std::istreambuf_iterator<char>(input)),{});
    assert(data.size()>4);data.resize(data.size()-4);
    std::ofstream bad("presets/partial.snd",std::ios::binary);bad<<data;bad.close();
    tracks[0].fmPlus[0][0]=77;
    assert(!LoadSoundPreset(0,"partial") && tracks[0].fmPlus[0][0]==77);
    std::cout<<"PASS: four engines: pattern/project/preset round trips, P-locks, LFO routes and truncated-tail safety\n";
}
