// Fixed pitch tour: differences are spectral, with no chorus/detune or effects.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main
int main(int argc,char** argv) {
 try {
    const fs::path out=argc>1?argv[1]:"build/prism/audio";fs::create_directories(out);
    g_sampleRate=48000;InitSineLut();InitVolumeCurve();
    std::vector<float> reel;
    const char* names[]={"01_glass_scan","02_vowel_scan","03_wire_scan","04_alien_scan","05_warp_grit"};
    for(int patch=0;patch<5;++patch) {
        Common(ALGO_PARALLEL);SetLogicalEngine(tracks[0],LENG_PRISM);auto& t=tracks[0];
        t.morph=0;t.morph2=patch<4?patch*33:66;t.coarse2=0;t.volume2=0;t.fmFeedback=0;t.fine2=0;
        t.attack=0;t.sustain=99;t.release=15;t.masterVolume=99;t.filterCutoff=99;t.filterResonance=0;
        static SynthVoice voice;voice=SynthVoice{};voice.Trigger(220,0,0,3);
        std::vector<float> clip;
        for(int i=0;i<96000;++i) {
            if(patch<4)t.morph=i*99/95999;
            else {t.morph=50;t.fmFeedback=i*99/95999;t.fine2=i*99/95999;}
            float x=voice.Process(0)*2.0f;
            Require(std::isfinite(x)&&fabsf(x)<1,"preview exceeded headroom");clip.push_back(x);
        }
        voice.Release();for(int i=0;i<9600;++i)clip.push_back(voice.Process(0)*2.0f);
        SaveWav(out/(std::string(names[patch])+".wav"),clip);
        reel.insert(reel.end(),clip.begin(),clip.end());reel.insert(reel.end(),4800,0.0f);
    }
    SaveWav(out/"PRISM_fixed_pitch_tour.wav",reel);
    std::cout<<"PRISM: four bank scans and warp/grit sweep, fixed 220 Hz, fixed +6 dB preview gain\n";
    return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
