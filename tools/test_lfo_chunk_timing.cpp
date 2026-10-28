// Exercise the actual callback with irregular device frame counts, without a device.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main

int main() {
    try {
        g_sampleRate=48000; InitSineLut(); InitVolumeCurve();
        Common(ALGO_PARALLEL);
        for (int t=1;t<8;++t) tracks[t].muted=true;
        Track& trk=tracks[0]; trk.muted=false; trk.localTick=0;
        trk.lfo1Phase=0; trk.lfo2Phase=0;
        trk.lfo1Speed=50; trk.lfo2Speed=75;
        trk.lfo1Trigger=0; trk.lfo2Trigger=0;
        float output[1024]{};
        int total=0;
        for (int frames : {32,100,512,1,63,64,257}) {
            ma_audio_callback(nullptr,output,nullptr,frames);
            total+=frames;
            for (int lfo=0;lfo<2;++lfo) {
                const int speed=lfo==0?trk.lfo1Speed:trk.lfo2Speed;
                const float actual=lfo==0?trk.lfo1Phase:trk.lfo2Phase;
                const float hz=0.05f*powf(400.0f,speed/99.0f);
                const float expected=2.0f*3.14159265f*hz*total/48000.0f;
                Require(fabsf(actual-expected)<1e-5f,"LFO advanced by incorrect frame count");
            }
        }
        std::cout<<"PASS: LFO phase tracks actual callback frame counts (1 to 512)\n";
        return 0;
    } catch (const std::exception& e) {
        std::cerr<<"FAIL "<<e.what()<<'\n'; return 1;
    }
}
