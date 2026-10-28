// Real callback fixture. Compile with AUDIO_ENGINE_SOURCE as test_perc_dsp.
// No device is started; output comes from the real voice/insert/send path.
#define main OriginalPercTestMain
#include "test_perc_dsp.cpp"
#undef main

int main(int argc,char** argv) {
 try {
    if(argc<2)return 2;
    const std::string mode=argv[1];
    g_sampleRate=48000;InitSineLut();InitVolumeCurve();
    globalFX.reverbMix=0;globalFX.delayMix=0;globalFX.satMix=0;globalFX.autoPanMix=0;
    Common(ALGO_PARALLEL);
    Track& t=tracks[0];t.muted=false;t.sustain=99;t.sustain2=99;t.decay=99;t.decay2=99;
    t.morph=27;t.volume2=35;t.masterVolume=85;t.localTick=0;
    for(int i=1;i<8;++i)tracks[i].muted=true;
    t.reverbSend=t.delaySend=t.saturationSend=t.autoPanSend=0;
    t.trackFxType=TRACK_FX_TAPE;t.tapeMix=75;t.tapeMemory=20;t.tapeHeads=2;
    t.tapeSpeed=74;t.tapeFeedback=45;t.tapeSpread=20;
    if(mode=="tape_lock") {t.tapeMix=0;t.steps[0].params.tapeMix=75;}
    if(mode=="tape_lfo") {
        t.tapeMix=45;t.lfo1Wave=3;t.lfo1Speed=50;t.lfo1Depth=99;
        t.lfo1Slots[0].destType=1;t.lfo1Slots[0].destTrack=0;
        t.lfo1Slots[0].destParam=DEST_TAPE_MIX;t.lfo1Slots[0].depth=35;
    }
    if(mode=="dry") {
        t.trackFxType=TRACK_FX_NONE;
#ifdef TRACK_INSERT_BASELINE
        t.tapeMix=0;
#else
        t.tapeMix=75; // nonzero hidden Tape cannot leak when None is selected
#endif
    }
    if(mode=="send") {globalFX.reverbMix=99;t.reverbSend=70;EnsureFxRate();}
    if(mode=="comb"||mode=="comb_lock"||mode=="comb_lfo") {
        t.trackFxType=TRACK_FX_COMB;t.fxCombTune=47;t.fxCombFeedback=88;
        t.fxCombDamp=25;t.fxCombDrive=22;t.fxCombMix=80;
        if(mode=="comb_lock") {
            t.fxCombTune=10;t.fxCombFeedback=50;t.fxCombDamp=80;t.fxCombDrive=0;t.fxCombMix=0;
            auto& p=t.steps[0].params;p.fxCombTune=47;p.fxCombFeedback=88;
            p.fxCombDamp=25;p.fxCombDrive=22;p.fxCombMix=80;
        }
        if(mode=="comb_lfo") {
            t.lfo1Wave=3;t.lfo1Speed=50;t.lfo1Depth=99;
            t.lfo1Slots[0].destType=1;t.lfo1Slots[0].destTrack=0;
            t.lfo1Slots[0].destParam=DEST_COMB_TUNE;t.lfo1Slots[0].depth=35;
        }
    }
    if(mode=="form"||mode=="form_lock"||mode=="form_lfo") {
        t.trackFxType=TRACK_FX_FORMANT;t.fxFormVowel=42;t.fxFormShift=50;
        t.fxFormReso=70;t.fxFormDrive=22;t.fxFormMix=80;
        if(mode=="form_lock") {
            t.fxFormVowel=0;t.fxFormShift=0;t.fxFormReso=0;t.fxFormDrive=0;t.fxFormMix=0;
            auto& p=t.steps[0].params;p.fxFormVowel=42;p.fxFormShift=50;
            p.fxFormReso=70;p.fxFormDrive=22;p.fxFormMix=80;
        }
        if(mode=="form_lfo") {
            t.lfo1Wave=3;t.lfo1Speed=50;t.lfo1Depth=99;
            t.lfo1Slots[0].destType=1;t.lfo1Slots[0].destTrack=0;
            t.lfo1Slots[0].destParam=DEST_FORM_VOWEL;t.lfo1Slots[0].depth=35;
        }
    }
    if(mode=="verb"||mode=="verb_lock"||mode=="verb_lfo") {
        t.trackFxType=TRACK_FX_REVERB;t.fxVerbSize=55;t.fxVerbDecay=75;
        t.fxVerbDamp=30;t.fxVerbDiffuse=75;t.fxVerbMix=80;
        if(mode=="verb_lock") {
            t.fxVerbSize=0;t.fxVerbDecay=0;t.fxVerbDamp=0;t.fxVerbDiffuse=0;t.fxVerbMix=0;
            auto& p=t.steps[0].params;p.fxVerbSize=55;p.fxVerbDecay=75;
            p.fxVerbDamp=30;p.fxVerbDiffuse=75;p.fxVerbMix=80;
        }
        if(mode=="verb_lfo") {
            t.lfo1Wave=3;t.lfo1Speed=50;t.lfo1Depth=99;
            t.lfo1Slots[0].destType=1;t.lfo1Slots[0].destTrack=0;
            t.lfo1Slots[0].destParam=DEST_VERB_SIZE;t.lfo1Slots[0].depth=35;
        }
    }
    if(mode=="prism_base" || mode=="prism_shape" || mode=="prism_motion") {
        SetLogicalEngine(t,LENG_PRISM);t.trackFxType=TRACK_FX_NONE;
        t.localTick=0;t.sustain=99;t.sustain2=99;t.coarse2=0;t.fmFeedback=0;
        t.volume2=0;t.noiseVolume=0;t.filterCutoff=99;t.filterResonance=0;
        if(mode!="prism_base") {
            // Source is a different track, to exercise actual cross-track routing.
            Track& source=tracks[1];source=Track{};source.muted=false;
            source.lfo1Wave=3;source.lfo1Speed=0;source.lfo1Depth=99;
            source.lfo1Slots[0].destType=1;source.lfo1Slots[0].destTrack=0;
            source.lfo1Slots[0].destParam=mode=="prism_shape"?DEST_ENGINE_SHAPE:DEST_ENGINE_MOTION;
            source.lfo1Slots[0].depth=35;
        }
    }
    if(mode=="dual_zero_motion") {
        // Assigned route with a zero-valued LFO must still protect the high
        // oscillator from phase growth when the base pitch exceeds Nyquist.
        t.trackFxType=TRACK_FX_NONE;t.coarse2=24;t.fine2=99;
        Track& source=tracks[1];source=Track{};source.muted=false;
        source.lfo1Depth=0;source.lfo1Slots[0].destType=1;
        source.lfo1Slots[0].destTrack=0;source.lfo1Slots[0].destParam=DEST_ENGINE_MOTION;
        source.lfo1Slots[0].depth=99;
    }
    g_trackTapeFX[0].reset();
    if(mode=="stress" || mode=="stress_reverb") {
        t.trackFxType=mode=="stress"?TRACK_FX_COMB:TRACK_FX_REVERB;t.fxCombTune=50;t.fxCombFeedback=85;
        t.fxCombDamp=35;t.fxCombDrive=25;t.fxCombMix=60;
        t.reverbSend=35;globalFX.reverbMix=99;EnsureFxRate();
        for(int i=1;i<8;++i)tracks[i]=t;
        for(int i=0;i<8;++i) {
            tracks[i].lfo1Wave=0;tracks[i].lfo1Speed=99;tracks[i].lfo1Depth=99;
            tracks[i].lfo1Slots[0].destType=1;tracks[i].lfo1Slots[0].destTrack=i;
            tracks[i].lfo1Slots[0].destParam=mode=="stress"?DEST_COMB_TUNE:DEST_VERB_SIZE;tracks[i].lfo1Slots[0].depth=70;
            for(int v=0;v<4;++v) {
                g_trackVoices[i][v]=SynthVoice{};
                g_trackVoices[i][v].Trigger(110.0f+float(i*11+v*13),0,0,3);
            }
        }
    } else {
        g_trackVoices[0][0]=SynthVoice{};
        g_trackVoices[0][0].Trigger(mode=="dual_zero_motion"?12543.85f:220.0f,0,0,3);
    }
    const auto start=std::chrono::steady_clock::now();
    uint64_t hash=1469598103934665603ull;double energy=0;float peak=0;
    constexpr int frameCount=64;float samples[frameCount*2];
    for(int block=0;block<750;++block) {
        ma_audio_callback(nullptr,samples,nullptr,frameCount);
        if(mode=="dual_zero_motion")
            Require(g_trackVoices[0][0].phase2>=0.0f && g_trackVoices[0][0].phase2<1.0f,
                    "zero-valued motion route failed to bound oscillator phase");
        for(float x:samples) {
            Require(std::isfinite(x),"callback nonfinite");
            uint32_t bits;std::memcpy(&bits,&x,sizeof(bits));hash=(hash^bits)*1099511628211ull;
            energy+=double(x)*x;peak=std::max(peak,fabsf(x));
        }
    }
    Require(energy>0.001 && peak<2.0f,"callback is silent or unbounded");
    const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    std::cout<<"CALLBACK "<<mode<<" hash="<<hash<<" rms="<<sqrt(energy/(750*frameCount*2))<<" peak="<<peak;
    if(mode=="stress" || mode=="stress_reverb")std::cout<<" seconds_per_audio_second="<<elapsed<<" deadline_misses="<<g_audioDeadlineMisses;
    std::cout<<'\n';
    return 0;
 }catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
}
