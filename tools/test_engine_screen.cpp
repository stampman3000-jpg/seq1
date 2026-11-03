// Offline, real-framebuffer checks for every existing engine-page binding.
// Does not start audio, open a window, or load/write user data.
#include "Globals.hpp"
#include "UI_Draw.hpp"
#include "UI_Screens.hpp"
#include "Audio_Engine.hpp"
#include "UI_EngineScreen.hpp"
#include <array>
#include <cstdio>
#include <stdexcept>

static void Require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
static bool Same(Color a,Color b) { return a.r==b.r && a.g==b.g && a.b==b.b; }
static std::pair<int,int> Marker(bool sample,int row,int col) {
    if(!sample) {
        if(col==0) return {50,row==1?11:39};
        if(col<=3) return {69+(col-1)*17,row==1?25:53};
        if(col<=7) return {122+(col-4)*16,row==1?25:53};
        if(row==1) {
            if(col==8) return {193,25}; if(col==9) return {205,25};
            if(col==10) return {230,25}; return {252,11};
        }
        if(col<=10) return {196+(col-8)*16,53};
        return {252,39};
    }
    if(row==1) {
        if(col==0) return {15,46};
        if(col<=4) return {24+(col-1)*26,35};
        if(col<=8) return {122+(col-5)*16,25};
        if(col==9) return {193,25}; if(col==10) return {205,25};
        if(col==11) return {231,25}; return {252,11};
    }
    if(col==0) return {42,47}; if(col==1) return {79,54}; if(col==2) return {100,53};
    if(col==3) return {125,53}; if(col==4) return {149,53}; if(col==5) return {174,53};
    if(col==6) return {203,53}; if(col==7) return {227,53}; return {252,53};
}
int main() {
 try {
    std::string notes;
    UIState state{SCREEN_SYNTH,0,0,3,4,120.0,false,0,1,0,0,false,notes,false,0,"",0,0,"",0};
    g_samplePool[0].name="LONG_SAMPLE_NAME_FOR_EDGE_CHECK";
    g_samplePool[0].pcmData.resize(32000,100);
    g_samplePool[0].visualPeaks.fill(8);
    constexpr int counts[]={24,24,18,20,24,24,24,24,24,12,12,12,12};
    int tested=0;
    for(int engine=0;engine<LOGICAL_ENGINE_COUNT;++engine) {
        tracks[0]=Track{};SetLogicalEngine(tracks[0],engine);
        Track& track=tracks[0];StepParams& sp=track.steps[3].params;
        const bool sample=track.engineType==ENGINE_SAMPLER;
        int count=0;
        for(int row=1;row<=2;++row) for(int col=0;col<13;++col) {
            sp.reset();g_hardwareEncoderClicked=true;state.synthGridRow=row;state.synthGridCol=col;
            EngineUi::Context plain(state);
            if(!plain.p(row,col).valid) continue;
            ++count;
            const bool machineControl=TrackIsFMPlus(track) && col<4;
            const EngineUi::SynthBinding* binding=nullptr;
            if(sample) binding=row==1?EngineUi::SampleTopBinding(plain.algorithm,col):col==0?(plain.algorithm==ALGO_GRANULAR?&EngineUi::kGrainDirection:&EngineUi::kSampleTop[0]):&EngineUi::kSampleBottom[col];
            else if(TrackIsComb(track)) binding=row==1?&EngineUi::kStringTop[col]:&EngineUi::kStringBottom[col];
            else if(!machineControl) binding=row==1?&EngineUi::kVoiceTop[col]:&EngineUi::kVoiceBottom[col];
            int value=47;
            if(machineControl) { /* all eight controls accept 0..127 */ }
            else if(binding->step==&StepParams::algorithm) value=track.algorithm;
            else if(binding->step==&StepParams::sampleLoop) value=1;
            else if(binding->step==&StepParams::grainDirection) value=2;
            else if(binding->step==&StepParams::sampleSlot) value=0;
            else if(binding->step==&StepParams::sliceDivisions) value=8;
            else if(binding->step==&StepParams::coarse || binding->step==&StepParams::sampleTune) value=-24;
            else if(binding->step==&StepParams::fine && !TrackIsComb(track)) value=-37;
            else if(binding->step==&StepParams::fine2 && !TrackIsComb(track) && !TrackIsPrism(track) && !TrackIsLatex(track)) value=-49;
            else if(binding->step==&StepParams::coarse2) value=engine==LENG_DUAL_OSC?-12:0;
            CpuClearBackground(UI_BG);UiBeginFocusCapture();DrawSynthScreen(state);
            std::array<Color,OLED_WIDTH*OLED_HEIGHT> baseline;
            std::copy(std::begin(g_oledCPUPixels),std::end(g_oledCPUPixels),baseline.begin());
            if(machineControl) sp.fmPlus[FMPlusIndex(track.algorithm)][(row-1)*4+col]=value;
            else sp.*(binding->step)=value;
            EngineUi::Context locked(state);
            Require(locked.p(row,col).locked,"step lock flag missing");
            Require(locked.v(row,col)==value,"locked value did not resolve, including signed tuning");
            if(machineControl) Require(track.fmPlus[FMPlusIndex(track.algorithm)][(row-1)*4+col]==plain.v(row,col),"drawing altered a machine parameter");
            else Require(track.*(binding->track)==plain.v(row,col),"drawing altered a track parameter");
            CpuClearBackground(UI_BG);UiBeginFocusCapture();DrawSynthScreen(state);
            auto [x,y]=Marker(sample,row,col);
            if(TrackIsFMPlus(track)) {
                if(machineControl) {x=4+col*44+20;y=13+(row-1)*24;}
                else {x=185+(col-4)*17+11;y=42;}
            }
            if(sample&&row==2&&col==0) {x=engine==LENG_SAMPLE?2:15;y=engine==LENG_SAMPLE?44:46;}
            if(engine==LENG_GRAIN&&row==1&&col>=1&&col<=4) {
                const int xs[]={3,25,47,77};x=xs[col-1]+(col<=2?19:26);y=35;
            }
            for(int dy=0;dy<2;++dy)for(int dx=0;dx<2;++dx)
                if(!Same(g_oledCPUPixels[(y+dy)*256+x+dx],UI_ACTIVE)) {
                    fprintf(stderr,"Marker missing: engine %d row %d col %d at %d,%d\n",engine,row,col,x,y);
                    throw std::runtime_error("P-lock marker obscured");
                }
            // Moving focus must leave the other control's lock marker visible.
            state.synthGridCol=(col==0?1:0);
            CpuClearBackground(UI_BG);UiBeginFocusCapture();DrawSynthScreen(state);
            Require(Same(g_oledCPUPixels[y*256+x],UI_ACTIVE),"unfocused P-lock marker disappeared");
            state.synthGridCol=col;
            sp.reset();CpuClearBackground(UI_BG);UiBeginFocusCapture();DrawSynthScreen(state);
            Require(std::equal(baseline.begin(),baseline.end(),std::begin(g_oledCPUPixels),Same),"clearing lock left stale drawing");
            ++tested;
        }
        Require(count==counts[engine],"engine control coverage mismatch");
        // Algorithm locks switch the inspected layout, then releasing inspection
        // returns to the track's identity without changing the track algorithm.
        if(sample) {
            sp.reset();sp.algorithm=track.algorithm==ALGO_SAMPLE?ALGO_GRANULAR:ALGO_SAMPLE;
            g_hardwareEncoderClicked=true;
            EngineUi::Context locked(state);Require(locked.algorithm==sp.algorithm,"algorithm lock not shown");
            g_hardwareEncoderClicked=false;
            EngineUi::Context normal(state);Require(normal.algorithm==track.algorithm,"inspection release retained lock layout");
        }
    }
    // No inspection: show track values even when a step has a signed lock.
    tracks[0]=Track{};SetLogicalEngine(tracks[0],LENG_FM);
    tracks[0].fine=12;tracks[0].steps[3].params.fine=-37;
    g_hardwareEncoderClicked=false;
    EngineUi::Context normal(state);Require(normal.v(1,2)==12&&!normal.p(1,2).locked,"normal view leaked step value");
    printf("PASS: %d controls; signed values, focused/unfocused P-lock markers, clearing locks and algorithm inspection\n",tested);
    return 0;
 } catch(const std::exception& e) { fprintf(stderr,"FAIL: %s\n",e.what());return 1; }
}
