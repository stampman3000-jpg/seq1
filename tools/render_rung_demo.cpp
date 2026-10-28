// Four short patches, rendered by the real synth voice without a device.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main

int main(int argc,char** argv) {
 try {
    const fs::path out=argc>1?argv[1]:"build/rung/audio";fs::create_directories(out);
    g_sampleRate=48000;InitSineLut();InitVolumeCurve();
    const char* names[]={"01_wire_bass","02_clockwork","03_glass_bugs","04_locked_register"};
    const int notes[4][8]={{36,36,43,36,39,36,46,43},{45,45,45,48,45,45,52,48},{60,67,72,63,70,60,75,67},{48,48,55,48,51,48,58,55}};
    std::vector<float> reel;
    for(int patch=0;patch<4;++patch) {
        Common(ALGO_PARALLEL);SetLogicalEngine(tracks[0],LENG_RUNG);
        auto& t=tracks[0];t.localTick=0;t.release=15;t.release2=18;
        t.volume2=patch==0?35:75;t.noiseVolume=0;
        t.fmFeedback=patch==0?18:patch==1?78:patch==2?95:68;
        t.morph=patch==0?50:patch==1?30:patch==2?80:55;
        t.morph2=patch==0?50:patch==1?30:patch==2?10:99;
        t.coarse2=patch==0?-12:patch==1?-48:patch==2?12:-24;
        t.filterCutoff=patch==0?75:patch==1?90:patch==2?80:85;
        t.filterResonance=patch==0?20:30;
        t.decay=55;t.sustain=45;t.decay2=65;t.sustain2=60;
        static SynthVoice voice;voice=SynthVoice{};
        std::vector<float> clip;clip.reserve(204000);
        constexpr int framesPerStep=12000;
        for(int step=0;step<16;++step) {
            float hz=440.0f*powf(2.0f,(notes[patch][step%8]-69)/12.0f);
            if(patch==2)t.steps[0].params.fmFeedback=step%4==0?45:95;
            voice.Trigger(hz,0,0,step%4==0?3:2);
            for(int i=0;i<framesPerStep;++i) {
                if(i==8400)voice.Release();
                float x=voice.Process(0)*0.7f;
                Require(std::isfinite(x)&&fabsf(x)<1,"demo output invalid");clip.push_back(x);
            }
        }
        voice.Release();for(int i=0;i<12000;++i)clip.push_back(voice.Process(0)*0.7f);
        SaveWav(out/(std::string(names[patch])+".wav"),clip);
        reel.insert(reel.end(),clip.begin(),clip.end());reel.insert(reel.end(),6000,0.0f);
    }
    SaveWav(out/"RUNG_audition.wav",reel);
    std::cout<<"Wrote four patches and RUNG_audition.wav (fixed -3 dB preview trim)\n";
    return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
