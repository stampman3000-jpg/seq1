// Isolated track-insert path checks: old tape equivalence and switching.
#include "../src/Track_Insert_FX.hpp"
#include <cmath>
#include <cstdio>
#include <stdexcept>
static void Check(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
int main() {
 try {
    TapeBufferFX oldTape, insertedTape;
    TrackInsertFX fx;
    TrackInsertParams p;p.type=TRACK_FX_TAPE;p.tapeMix=75;p.memory=20;p.heads=2;p.tapeFeedback=45;p.spread=20;
    fx.setParameters(p,48000);
    for(int i=0;i<60000;++i) {
        float in=.2f*sinf(i*.02f);
        float old=oldTape.process(in,p.memory,p.heads,p.spread,p.speed,p.tether,p.drift,p.driftRate,
            p.tapeFeedback,p.fbSpread,p.fbSource,p.freeze,p.smearRate,p.smearSize,p.tapeMix,48000);
        float now=fx.process(in,insertedTape,48000);
        Check(now==old,"legacy Tape output differs");
    }
    // Change type at a continuous input; first sample comes from old effect,
    // and a bounded crossfade reaches the new dry path after 5 ms.
    p.type=TRACK_FX_NONE;fx.setParameters(p,48000);
    for(int i=0;i<245;++i) {
        float in=.2f*sinf((60000+i)*.02f);float out=fx.process(in,insertedTape,48000);
        Check(std::isfinite(out),"nonfinite transition");
        if(i>=240)Check(out==in,"None failed to bypass after fade");
    }
    p.type=TRACK_FX_COMB;p.combFeedback=90;p.combMix=85;fx.setParameters(p,48000);
    float difference=0;
    for(int i=0;i<12000;++i) {
        float in=.2f*sinf(i*.024f);float out=fx.process(in,insertedTape,48000);
        Check(std::isfinite(out),"nonfinite Comb output");
        if(i>240)difference+=fabsf(out-in);
    }
    Check(difference>5,"Comb has no audible effect");
    p.type=TRACK_FX_NONE;fx.setParameters(p,48000);
    for(int i=0;i<250;++i) {
        float in=.2f*sinf(i*.024f);float out=fx.process(in,insertedTape,48000);
        Check(std::isfinite(out),"nonfinite Comb transition");
        if(i>=240)Check(out==in,"None failed after Comb fade");
    }
    // A new selection halfway through a fade waits; it cannot jump to the
    // previously fading-in effect on the next sample.
    TapeBufferFX tapeA,tapeB;TrackInsertFX rapid,reference;
    TrackInsertParams q;q.type=TRACK_FX_TAPE;q.tapeMix=90;q.memory=4;
    rapid.setParameters(q,48000);reference.setParameters(q,48000);
    for(int i=0;i<16000;++i) {
        const float x=.24f*sinf(i*.02f);
        Check(rapid.process(x,tapeA,48000)==reference.process(x,tapeB,48000),"fixture mismatch");
    }
    q.type=TRACK_FX_COMB;q.combMix=99;q.combFeedback=90;
    rapid.setParameters(q,48000);reference.setParameters(q,48000);
    for(int i=0;i<120;++i) {
        const float x=.24f*sinf((16000+i)*.02f);
        Check(rapid.process(x,tapeA,48000)==reference.process(x,tapeB,48000),"first fade mismatch");
    }
    q.type=TRACK_FX_NONE;rapid.setParameters(q,48000);
    for(int i=120;i<=240;++i) {
        const float x=.24f*sinf((16000+i)*.02f);
        Check(rapid.process(x,tapeA,48000)==reference.process(x,tapeB,48000),"rapid selection interrupted the fade");
    }
    // Returning after bypass must never resurrect a frozen Comb tail.
    TapeBufferFX freshTape;TrackInsertFX tail;TrackInsertParams tailP;
    tailP.type=TRACK_FX_COMB;tailP.combMix=99;tailP.combFeedback=99;tailP.combDamp=0;
    tail.setParameters(tailP,48000);tail.process(1.0f,freshTape,48000);
    for(int i=0;i<1000;++i)tail.process(0.0f,freshTape,48000);
    tailP.type=TRACK_FX_NONE;tail.setParameters(tailP,48000);
    for(int i=0;i<1000;++i)tail.process(0.0f,freshTape,48000);
    tailP.type=TRACK_FX_COMB;tail.setParameters(tailP,48000);
    for(int i=0;i<6000;++i)Check(tail.process(0.0f,freshTape,48000)==0.0f,"old Comb tail returned");
    for(int effect : {TRACK_FX_FORMANT,TRACK_FX_REVERB}) {
        TrackInsertFX newFx;TapeBufferFX newTape;TrackInsertParams newP;
        newP.type=effect;newP.formMix=99;newP.verbMix=99;newP.verbDecay=99;
        newFx.setParameters(newP,48000);
        for(int i=0;i<12000;++i) {
            float x=i<6000?.2f*sinf(i*.07f):0.0f;
            Check(std::isfinite(newFx.process(x,newTape,48000)),"new insert nonfinite");
        }
        newP.type=TRACK_FX_NONE;newFx.setParameters(newP,48000);
        for(int i=0;i<300;++i)newFx.process(0.0f,newTape,48000);
        newP.type=effect;newFx.setParameters(newP,48000);
        for(int i=0;i<10000;++i)Check(newFx.process(0.0f,newTape,48000)==0.0f,"old insert tail returned");
    }
    puts("PASS: legacy Tape, None, transitions, rapid changes and cleared insert tails");
 }catch(const std::exception& e){fprintf(stderr,"FAIL: %s\n",e.what());return 1;}
}
