// Exercise the real input handlers without starting audio or touching saved data.
#define main SoundboyInteractiveMain
#include "../src/main.cpp"
#undef main
#include <cassert>
#include "UI_EngineScreen.hpp"

int main() {
    // Keyboard state defaults to released; encoder input needs no window.
    selectedTrack = 0;
    cursorStep = 0;
    currentScreen = SCREEN_SYNTH;
    Track& trk = tracks[0];
    trk.engineType = ENGINE_SAMPLER;
    trk.algorithm = ALGO_SAMPLE;
    StepParams& sp = trk.steps[0].params;
    sp.algorithm = -1;
    synthGridRow = 2;
    synthGridCol = 8;
    ClampSynthGridForTrack(0);
    assert(synthGridCol == 5);
    assert(SynthMaxColForTrack(trk, 1) == 12);

    sp.algorithm = ALGO_GRANULAR;
    g_hardwareEncoderClicked = true;
    assert(SynthMaxColForTrack(trk, 2) == 8);
    synthGridCol = 2;
    ClampSynthGridForTrack(0);
    assert(synthGridCol == 3);
    synthGridCol = 7;
    const int originalDensity = trk.grainDensity;
    sp.grainDensity = 30;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.grainDensity == 31 && trk.grainDensity == originalDensity);
    g_hardwareEncoderClicked = false;
    ClampSynthGridForTrack(0);
    assert(synthGridCol == 5);

    trk.algorithm = ALGO_GRANULAR;
    sp.algorithm = ALGO_SAMPLE;
    g_hardwareEncoderClicked = true;
    synthGridCol = 8;
    ClampSynthGridForTrack(0);
    assert(synthGridCol == 5);

    // Sampler loop remains the same single input target, including P-locks.
    g_hardwareEncoderClicked = false;
    trk.algorithm = ALGO_SAMPLE;
    sp.reset();
    trk.sampleLoop = 0;
    synthGridRow = 2;
    synthGridCol = 0;
    HandleParameterEditingInput(1, false, false, false, 0.016f);
    assert(trk.sampleLoop == 1 && trk.grainDirection == 0);
    HandleParameterEditingInput(-1, false, false, false, 0.016f);
    assert(trk.sampleLoop == 0);
    g_hardwareEncoderClicked = true;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.sampleLoop == 1 && trk.sampleLoop == 0);

    // Effective Grain algorithm edits its separate controls, not Sample loops.
    sp.algorithm = ALGO_GRANULAR;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.grainDirection == 1 && trk.grainDirection == 0 && sp.sampleLoop == 1);
    synthGridRow = 1;
    synthGridCol = 3;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.grainPitchScatter == 1 && trk.grainPitchScatter == 0 && sp.loopStart == -1);
    synthGridCol = 4;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.grainSpray == 1 && trk.grainSpray == 0 && sp.loopEnd == -1);
    g_hardwareEncoderClicked = false;
    trk.algorithm = ALGO_GRANULAR;
    synthGridRow = 2;
    synthGridCol = 0;
    HandleParameterEditingInput(1, false, false, false, 0.016f);
    assert(trk.grainDirection == 1 && trk.sampleLoop == 0);
    synthGridRow = 1;
    synthGridCol = 3;
    HandleParameterEditingInput(1, false, false, false, 0.016f);
    assert(trk.grainPitchScatter == 1);
    synthGridCol = 4;
    HandleParameterEditingInput(1, false, false, false, 0.016f);
    assert(trk.grainSpray == 1);

    // A step-locked FM operator must edit a ratio, even on a Dual track.
    g_hardwareEncoderClicked = true;
    trk.engineType = ENGINE_SYNTH;
    trk.algorithm = ALGO_PARALLEL;
    sp.algorithm = ALGO_CARRIER_MOD;
    sp.coarse2 = 16;
    synthGridRow = 2;
    synthGridCol = 1;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.coarse2 == 16);
    sp.algorithm = ALGO_PARALLEL;
    sp.coarse2 = 16;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.coarse2 == 17);
    // Walk the same navigation helper used by arrow keys, in both directions.
    // Every drawn control must be reachable; holes must never receive focus.
    g_hardwareEncoderClicked = false;
    for(int engine=0;engine<LOGICAL_ENGINE_COUNT;++engine) {
        trk=Track{};SetLogicalEngine(trk,engine);
        for(int row=1;row<=2;++row) for(int direction : {-1,1}) {
            const int min=SynthMinColForTrack(trk,row),max=SynthMaxColForTrack(trk,row);
            bool visited[13]={};synthGridRow=row;synthGridCol=min;
            for(int n=0;n<max-min+1;++n) {
                auto param=EngineUi::SynthParameter(trk,trk.steps[0].params,trk.algorithm,false,row,synthGridCol);
                assert(param.valid);visited[synthGridCol]=true;
                NavigateSynthGrid(0,direction);
            }
            for(int col=0;col<13;++col) {
                auto param=EngineUi::SynthParameter(trk,trk.steps[0].params,trk.algorithm,false,row,col);
                assert(visited[col]==param.valid);
            }
        }
    }
    for(int engine=LENG_FM_STATIC;engine<=LENG_SUPER_SAW;++engine) {
        trk=Track{};SetLogicalEngine(trk,engine);
        const int machine=engine-LENG_FM_STATIC;
        for(int param=0;param<8;++param) {
            const int row=1+param/4, col=param%4;
            synthGridRow=row;synthGridCol=col;
            trk.fmPlus[machine][param]=100;
            g_hardwareEncoderClicked=false;
            HandleParameterEditingInput(1,false,false,false,0.016f);
            assert(trk.fmPlus[machine][param]==101);
            g_hardwareEncoderClicked=true;
            HandleParameterEditingInput(1,true,false,false,0.016f);
            assert(trk.steps[0].params.fmPlus[machine][param]==102 && trk.fmPlus[machine][param]==101);
        }
        synthGridRow=1;synthGridCol=4;
        trk.attack=35;g_hardwareEncoderClicked=false;
        HandleParameterEditingInput(1,false,false,false,0.016f);assert(trk.attack==36);
        g_hardwareEncoderClicked=true;
        HandleParameterEditingInput(1,true,false,false,0.016f);
        assert(trk.steps[0].params.attack==37 && trk.attack==36);
        trk.steps[0].params.reset();
        for(int param=0;param<8;++param) assert(trk.steps[0].params.fmPlus[machine][param]==-1);
    }
    trk=Track{};SetLogicalEngine(trk,LENG_GRAIN);
    synthGridRow=1;synthGridCol=1;NavigateSynthGrid(1,0);
    NavigateSynthGrid(0,-1);assert(synthGridRow==2&&synthGridCol==0);
    NavigateSynthGrid(1,0);assert(synthGridRow==1&&synthGridCol==1);
    // RUNG's clock can reach subaudio offsets without FM ratio clamping.
    g_hardwareEncoderClicked=false;
    trk=Track{};SetLogicalEngine(trk,LENG_RUNG);
    synthGridRow=2;synthGridCol=1;trk.coarse2=-95;
    HandleParameterEditingInput(-1,false,false,false,0.016f);
    assert(trk.coarse2==-96);
    g_hardwareEncoderClicked=true;
    trk.steps[0].params.coarse2=-48;
    HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(trk.steps[0].params.coarse2==-47 && trk.coarse2==-96);
    synthGridCol=0;HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(trk.steps[0].params.morph2==26 && trk.morph2==25);
    // PRISM's travel and grit are independent timbral controls, not pitch.
    g_hardwareEncoderClicked=false;
    trk=Track{};SetLogicalEngine(trk,LENG_PRISM);
    synthGridRow=2;synthGridCol=1;trk.coarse2=98;
    HandleParameterEditingInput(1,false,false,false,0.016f);assert(trk.coarse2==99);
    trk.coarse2=-98;HandleParameterEditingInput(-1,false,false,false,0.016f);assert(trk.coarse2==-99);
    synthGridCol=2;HandleParameterEditingInput(-1,false,false,false,0.016f);assert(trk.fine2==0);
    g_hardwareEncoderClicked=true;HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(trk.steps[0].params.fine2==1 && trk.fine2==0);
    enginePopupCursor=LENG_PRISM-1;g_enginePopupEncWasDown=false;
    HandleEnginePopupInputs(1,false,false);assert(enginePopupCursor==LENG_PRISM);
    enginePopupCursor=LOGICAL_ENGINE_COUNT-1;
    HandleEnginePopupInputs(1,false,false);assert(enginePopupCursor==0);
    HandleEnginePopupInputs(-1,false,false);assert(enginePopupCursor==LOGICAL_ENGINE_COUNT-1);
    g_hardwareEncoderClicked=false;
    trk=Track{};SetLogicalEngine(trk,LENG_LATEX);synthGridRow=2;synthGridCol=1;
    trk.coarse2=0;HandleParameterEditingInput(-1,false,false,false,0.016f);assert(trk.coarse2==0);
    trk.coarse2=98;HandleParameterEditingInput(1,false,false,false,0.016f);assert(trk.coarse2==99);
    synthGridCol=2;trk.fine2=0;HandleParameterEditingInput(-1,false,false,false,0.016f);assert(trk.fine2==0);
    g_hardwareEncoderClicked=true;HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(trk.steps[0].params.fine2==1 && trk.fine2==0);
    // The clear shortcut must affect only its explicit target, never reset the
    // track's sound or spill onto the other 16-step page.
    trk=Track{};trk.morph=61;selectedTrack=0;
    for (int s=0;s<32;++s) {
        trk.steps[s].note=60;trk.steps[s].velocity=3;
        trk.steps[s].chordType=1;trk.steps[s].chordNotes[0]=64;
        trk.steps[s].params.filterCutoff=23;
    }
    currentScreen=SCREEN_SEQ_1_4;activePage=1;cursorStep=20;
    ClearShiftBackspace(false);
    assert(trk.morph==61 && std::string(menuFeedback)=="PAGE 2 TRIGS RESET");
    for (int s=0;s<32;++s) {
        const Step& step=trk.steps[s];
        if (s<16) assert(step.note==60 && step.params.filterCutoff==23 && step.chordNotes[0]==64);
        else assert(step.note==-1 && step.params.filterCutoff==-1 && step.chordType==0 && step.chordNotes[0]==-1);
    }
    for(int s=0;s<32;++s) {trk.steps[s].note=60;trk.steps[s].params.filterCutoff=23;}
    activePage=0;ClearShiftBackspace(false);
    for(int s=0;s<32;++s) {
        assert(trk.steps[s].note==(s<16?-1:60));
        assert(trk.steps[s].params.filterCutoff==(s<16?-1:23));
    }
    assert(std::string(menuFeedback)=="PAGE 1 TRIGS RESET");
    // X+Shift clear only selected step locks, on sequencer and parameter pages.
    for (int screen : {SCREEN_SEQ_1_4, SCREEN_SYNTH, SCREEN_TRACK_PARAMS, SCREEN_PLACEHOLDER, SCREEN_GLOBAL_FX}) {
        currentScreen=static_cast<Screen>(screen);activePage=1;cursorStep=20;
        trk.steps[19].params.filterCutoff=12;trk.steps[20].params.filterCutoff=13;
        trk.steps[21].params.filterCutoff=14;trk.steps[20].note=61;
        ClearShiftBackspace(true);
        assert(trk.steps[19].params.filterCutoff==12 && trk.steps[20].params.filterCutoff==-1);
        assert(trk.steps[21].params.filterCutoff==14 && trk.steps[20].note==61);
        assert(trk.morph==61 && std::string(menuFeedback)=="STEP LOCKS CLEARED");
    }
    // Normal parameter-page clear does not erase notes, sound, or other page.
    currentScreen=SCREEN_SYNTH;activePage=1;
    for(int s=0;s<32;++s) {trk.steps[s].note=63;trk.steps[s].params.filterCutoff=21;}
    ClearShiftBackspace(false);
    for(int s=0;s<32;++s) {
        assert(trk.steps[s].note==63);
        assert(trk.steps[s].params.filterCutoff==(s<16?21:-1));
    }
    assert(trk.morph==61 && std::string(menuFeedback)=="PAGE 2 PARAM LOCKS RESET");
    activePage=0;ClearShiftBackspace(false);
    for(int s=0;s<16;++s) assert(trk.steps[s].params.filterCutoff==-1);
    assert(std::string(menuFeedback)=="PAGE 1 PARAM LOCKS RESET");
    // Step navigation wraps the whole pattern and keeps the visible page.
    cursorStep=15;activePage=0;MoveStepCursor(1);assert(cursorStep==16&&activePage==1);
    MoveStepCursor(-1);assert(cursorStep==15&&activePage==0);
    cursorStep=31;MoveStepCursor(1);assert(cursorStep==0&&activePage==0);
    MoveStepCursor(-1);assert(cursorStep==31&&activePage==1);
    // USB-specific clamping happens on the engine page, not shared FX/filter.
    trk.engineType=ENGINE_USB;
    for (int screen : {SCREEN_TRACK_PARAMS,SCREEN_PLACEHOLDER,SCREEN_GLOBAL_FX}) {
        currentScreen=static_cast<Screen>(screen);synthGridRow=3;synthGridCol=8;
        ClampSynthGridOnSynthPage();assert(synthGridRow==3&&synthGridCol==8);
    }
    currentScreen=SCREEN_SYNTH;synthGridRow=3;synthGridCol=8;
    ClampSynthGridOnSynthPage();assert(synthGridRow==1&&synthGridCol==0);
    NavigateSynthGrid(0,1);assert(synthGridCol==1);
    NavigateSynthGrid(0,1);assert(synthGridCol==0);
    NavigateSynthGrid(0,-1);assert(synthGridCol==1);
    puts("PASS: engine navigation, clear shortcuts, 32-step navigation and USB focus");
}
