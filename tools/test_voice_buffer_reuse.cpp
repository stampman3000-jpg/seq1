// Compare real voice renders across reused String/LATEX/other-engine buffers.
#define main EngineLfoFixtureMain
#include "test_engine_lfo_dsp.cpp"
#undef main

int main() {
    InitSineLut(); InitVolumeCurve(); g_sampleRate=48000;
    static SynthVoice voice;
    uint64_t hash=1469598103934665603ull;
    // Reuse the same voice after it goes idle and during active algorithm
    // changes, including a full wrap of both LATEX half-buffers.
    for (int pass=0; pass<8; ++pass) {
        const int algo=pass%4==0?ALGO_COMB:pass%4==1?ALGO_LATEX:
                       pass%4==2?ALGO_PARALLEL:ALGO_COMB;
        Setup(algo);
        if (pass%2==0) {
            voice.stage1=SynthVoice::ENV1_IDLE; voice.stage2=SynthVoice::ENV2_IDLE;
            voice.noiseStage=SynthVoice::NOISE_IDLE; voice.filterStage=SynthVoice::FLT_IDLE;
            voice.active=false;
        }
        voice.Trigger(110.0f+pass*21.0f,0,0,3);
        const int frames=(pass==1)?70000:4096;
        for (int i=0;i<frames;++i) {
            const float sample=voice.Process(0);
            assert(std::isfinite(sample));
            uint32_t bits; std::memcpy(&bits,&sample,sizeof bits);
            hash=(hash^bits)*1099511628211ull;
        }
    }
    std::cout<<"VOICE_REUSE "<<hash<<'\n';
}
