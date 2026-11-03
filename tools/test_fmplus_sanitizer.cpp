// Standalone boundary/fuzz exercise, intended for ASan and UBSan builds.
#include "../src/FMPlus_Player.hpp"
#include "../src/FMPlus_Tables.hpp"
#include <array>
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>

int main(int argc,char** argv) {
    assert(argc==2);
    FMPlus::Tables tables;assert(FMPlus::LoadTables(argv[1],tables));
    std::mt19937 random(0x5a17cafe);
    constexpr int notes[]={0,12,36,60,96,120,127};
    for(int machine=0;machine<4;++machine) for(int rate:{32000,44100,48000,96000}) {
        FMPlus::ResamplerKernel kernel;kernel.prepare(rate);
        for(int caseNumber=0;caseNumber<20;++caseNumber) {
            FMPlus::Player player;
            int controls[8],locks[8];float lfo[8];
            for(int i=0;i<8;++i) {
                controls[i]=caseNumber==0?0:caseNumber==1?127:int(random()%128);
                locks[i]=-1;lfo[i]=0;
            }
            int note=notes[caseNumber%7];
            for(int i=0;i<2048;++i) {
                if(i%257==0) {
                    const int p=int(random()%8);
                    controls[p]=int(random()%128);
                    locks[p]=(random()%2)?-1:int(random()%128);
                    lfo[p]=float(int(random()%255)-127);
                }
                if(i%997==0) {note=notes[random()%7];player.trigger();}
                const float frequency=440.0f*std::pow(2.0f,float(note-69)/12.0f);
                const float sample=player.sample(machine,frequency,controls,locks,lfo,tables,rate,kernel);
                assert(std::isfinite(sample));
            }
        }
    }
    std::cout<<"PASS: extreme notes, parameter automation, retriggers and four sample rates under sanitizers\n";
}
