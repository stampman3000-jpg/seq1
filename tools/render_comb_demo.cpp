// Same short synthetic loop, dry and through two real Comb insert settings.
#include "../src/Comb_Filter_FX.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <vector>
int main(int argc,char** argv) {
    const std::filesystem::path path=argc>1?argv[1]:"build/track-fx/comb_audition.wav";
    std::filesystem::create_directories(path.parent_path());
    constexpr int sr=48000,n=sr*2;constexpr float tau=6.283185307f;
    std::vector<float> input(n),reel;unsigned seed=0x134679u;float phase=0;
    const int notes[]={0,0,7,3,0,10,7,3};
    for(int i=0;i<n;++i) {
        const int step=i/12000;const float local=float(i%12000)/12000.0f;
        const float hz=110.0f*std::pow(2.0f,float(notes[step])/12.0f);
        phase+=hz/sr;if(phase>=1)phase-=1;
        seed=1664525u*seed+1013904223u;
        const float noise=float((seed>>8)&0xffffffu)/8388607.5f-1;
        input[i]=.18f*std::sin(tau*phase)*std::exp(-local*2.5f)
            +.08f*std::sin(tau*phase*3)*std::exp(-local*7)
            +.06f*noise*std::exp(-local*28);
    }
    CombFilterFX fx;
    for(int part=0;part<3;++part) {
        fx.initialize(sr);
        for(int i=0;i<n;++i) {
            float x=input[i];
            if(part>0) {
                const int tune=part==1?42:70+(int)(15*std::sin(tau*i/(float)sr*.4f));
                x=fx.process(x,tune,part==1?93:8,part==1?18:40,part==1?15:38,70,sr);
            }
            const float fade=std::min(1.0f,std::min(i/240.0f,(n-1-i)/480.0f));
            reel.push_back(x*.45f*fade);
        }
        for(int i=0;i<sr/5;++i)reel.push_back(0);
    }
    std::ofstream f(path,std::ios::binary);if(!f)return 1;
    auto u16=[&](uint16_t x){f.put(char(x&255));f.put(char(x>>8));};
    auto u32=[&](uint32_t x){u16(x&65535);u16(x>>16);};
    f.write("RIFF",4);u32(36+reel.size()*2);f.write("WAVEfmt ",8);u32(16);u16(1);u16(1);
    u32(sr);u32(sr*2);u16(2);u16(16);f.write("data",4);u32(reel.size()*2);
    float peak=0;for(float x:reel){peak=std::max(peak,std::fabs(x));u16((uint16_t)(int16_t)std::lround(std::clamp(x,-1.0f,1.0f)*32767));}
    if(!f.good()||peak>1)return 2;
    std::cout<<"Wrote dry, positive-feedback, and modulated negative-feedback tour, peak="<<peak<<'\n';
}
