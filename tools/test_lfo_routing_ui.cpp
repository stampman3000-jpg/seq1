// Offline contextual LFO routing and shared Filter/ENV render checks.
#define main SoundboyInteractiveMain
#include "../src/main.cpp"
#undef main
#include <cassert>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>

static bool Same(Color a, Color b) { return a.r==b.r && a.g==b.g && a.b==b.b; }
static Color Pixel(int x, int y) { return g_oledCPUPixels[y*OLED_WIDTH+x]; }
static bool Has(const Track& target, int id) { return VoiceDestinationAvailable(target,id); }
static UIState State(Screen s, int row, int col) {
    static std::string notes;
    return UIState{s,0,0,0,4,120.0f,false,0,row,col,0,false,notes,false,0,"",0,0,"",0};
}
static void SaveFrame(const char* path) {
    FILE* f=std::fopen(path,"wb"); assert(f);
    std::fprintf(f,"P6\n%d %d\n255\n",OLED_WIDTH,OLED_HEIGHT);
    for(Color p:g_oledCPUPixels) {unsigned char rgb[3]={p.r,p.g,p.b};std::fwrite(rgb,1,3,f);}
    std::fclose(f);
}
int main(int argc, char** argv) {
    const std::string out = argc > 1 ? argv[1] : "build/track-fx/lfo-ui";
    std::filesystem::create_directories(out);
    selectedTrack=0; cursorStep=0; lfoPopupLfoIdx=0;
    Track& source=tracks[0]; source=Track{};
    Track& target=tracks[3]; target=Track{};
    SetLogicalEngine(target,LENG_PRISM);
    target.trackFxType=TRACK_FX_COMB;
    ModSlot& m=source.lfo1Slots[0]; m.destType=1; m.destTrack=3;
    m.destParam=DEST_MORPH1; m.depth=40;
    assert(Has(target,DEST_MORPH1) && Has(target,DEST_COMB_TUNE));
    assert(!Has(target,DEST_TAPE_MEM) && !Has(target,DEST_SAMP_START));
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH1),"SCAN")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH2),"BANK")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_FINE2),"GRIT")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_VOLUME2),"SUB")==0);
    assert(NextVoiceDestination(target,DEST_COMB_MIX,1)==DEST_CUTOFF);
    assert(NextVoiceDestination(target,DEST_CUTOFF,-1)==DEST_COMB_MIX);
    assert(NextVoiceDestination(target,DEST_TAPE_MEM,1)==DEST_COMB_TUNE);

    // Actual popup edit uses destTrack=3, even while source/selectedTrack=0.
    lfoPopupSlot=0; lfoPopupField=2;
    OpenLfoPopup(0, false);
    lfoPopupField=2;
    HandleLfoPopupInputs(1,false,false);
    assert(m.destParam==DEST_MORPH2);
    lfoPopupField=1;
    HandleLfoPopupInputs(-1,false,false); assert(m.destTrack==2);
    HandleLfoPopupInputs(1,false,false); assert(m.destTrack==3);
    lfoPopupField=3;
    HandleLfoPopupInputs(3,false,false); assert(m.depth==43);
    lfoPopupField=2;
    m.destParam=DEST_TAPE_MEM; // saved route from an earlier insert
    CpuClearBackground(UI_BG); DrawModulationPopup(State(SCREEN_TRACK_PARAMS,1,0));
    SaveFrame((out+"/saved-route.ppm").c_str());
    assert(m.destParam==DEST_TAPE_MEM); // draw never rewrites persisted IDs
    HandleLfoPopupInputs(1,false,false);
    assert(Has(target,m.destParam) && m.destParam==DEST_COMB_TUNE);
    m.destParam=DEST_MORPH1;
    CpuClearBackground(UI_BG); DrawModulationPopup(State(SCREEN_TRACK_PARAMS,1,0));
    SaveFrame((out+"/prism-comb.ppm").c_str());
    std::array<Color,OLED_WIDTH*OLED_HEIGHT> paramFocus;
    std::copy(std::begin(g_oledCPUPixels),std::end(g_oledCPUPixels),paramFocus.begin());
    NavigateLfoPopupFocus(0,1);
    assert(lfoPopupField==3);
    CpuClearBackground(UI_BG); DrawModulationPopup(State(SCREEN_TRACK_PARAMS,1,0));
    assert(!std::equal(paramFocus.begin(),paramFocus.end(),std::begin(g_oledCPUPixels),Same));
    NavigateLfoPopupFocus(-1,0); assert(lfoPopupSlot==2);
    NavigateLfoPopupFocus(0,1); assert(lfoPopupField==0);
    // Opening while clicked must wait for release; the next click closes.
    OpenLfoPopup(0,true);
    HandleLfoPopupInputs(0,true,false); assert(lfoPopupOpen);
    HandleLfoPopupInputs(0,false,false); assert(lfoPopupOpen);
    HandleLfoPopupInputs(0,true,false); assert(!lfoPopupOpen);
    OpenLfoPopup(0,false);
    assert(LfoPopupCloseRequested(false,true,false)); // Space/Enter action route
    HandleLfoPopupInputs(0,false,false); // no stale click after action close

    // Target engine/insert changes narrow choices without destroying route.
    m.destParam=DEST_MORPH1;
    SetLogicalEngine(target,LENG_SAMPLE); target.trackFxType=TRACK_FX_NONE;
    assert(Has(target,DEST_SAMP_POS) && Has(target,DEST_SAMP_START));
    assert(!Has(target,DEST_COMB_TUNE) && !Has(target,DEST_GRAN_SIZE));
    SetLogicalEngine(target,LENG_GRAIN);
    assert(Has(target,DEST_GRAN_SIZE) && Has(target,DEST_GRAN_DENS) && Has(target,DEST_GRAN_SCAT));
    SetLogicalEngine(target,LENG_LATEX);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH1),"GRIP")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH2),"SURF")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_FINE2),"POS")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_VOLUME2),"PUSH")==0);
    SetLogicalEngine(target,LENG_RUNG);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH1),"EDGE")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH2),"MEM")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_VOLUME2),"LOG")==0);
    SetLogicalEngine(target,LENG_FM);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH1),"C.WAVE")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_MORPH2),"M.WAVE")==0);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_VOLUME),"C.LEV")==0);
    SetLogicalEngine(target,LENG_COMB);
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_VOLUME),"EXCITE")==0);
    assert(!Has(target,DEST_FINE1) && !Has(target,DEST_FINE2));
    target.engineType=ENGINE_USB; target.trackFxType=TRACK_FX_NONE;
    int ids[32]; assert(BuildVoiceDestinations(target,ids,32)==3);
    assert(Has(target,DEST_CUTOFF) && Has(target,DEST_RESONANCE) && Has(target,DEST_VOLUME));
    assert(!Has(target,DEST_PITCH));
    target.trackFxType=TRACK_FX_COMB; assert(Has(target,DEST_COMB_MIX) && !Has(target,DEST_TAPE_MEM));
    target.trackFxType=TRACK_FX_TAPE; assert(Has(target,DEST_TAPE_MEM) && !Has(target,DEST_COMB_MIX));
    target.trackFxType=TRACK_FX_FORMANT;
    assert(Has(target,DEST_FORM_VOWEL) && Has(target,DEST_FORM_MIX));
    assert(!Has(target,DEST_VERB_SIZE) && !Has(target,DEST_COMB_TUNE));
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_FORM_SHIFT),"F.SHFT")==0);
    target.trackFxType=TRACK_FX_REVERB;
    assert(Has(target,DEST_VERB_SIZE) && Has(target,DEST_VERB_MIX));
    assert(!Has(target,DEST_FORM_VOWEL) && !Has(target,DEST_TAPE_MEM));
    assert(std::strcmp(VoiceDestinationLabel(target,DEST_VERB_DIFFUSE),"V.DIFF")==0);
    m.destType=1; m.destTrack=3; m.destParam=DEST_FORM_VOWEL;
    CpuClearBackground(UI_BG); DrawModulationPopup(State(SCREEN_TRACK_PARAMS,1,0));
    SaveFrame((out+"/saved-formant-route.ppm").c_str());
    assert(m.destParam==DEST_FORM_VOWEL);
    assert(NextVoiceDestination(target,m.destParam,1)==DEST_VERB_SIZE);
    OpenLfoPopup(0,false); lfoPopupField=2;
    HandleLfoPopupInputs(1,false,false);
    assert(m.destParam==DEST_VERB_SIZE);
    // New engine controls use appended IDs and only advertise implemented DSP.
    const char* shapeLabels[LOGICAL_ENGINE_COUNT] = {
        "ANLG", "FB", nullptr, nullptr, "FB", "FB", "RUNG", "WARP", "TENS"};
    const char* motionLabels[LOGICAL_ENGINE_COUNT] = {
        "OSC B", "RATIO", nullptr, nullptr, "RATIO", nullptr, "CLK", "TRVL", "SPD"};
    target.trackFxType=TRACK_FX_NONE;
    for (int engine=0; engine<LOGICAL_ENGINE_COUNT; ++engine) {
        SetLogicalEngine(target,engine);
        const bool synth = target.engineType == ENGINE_SYNTH;
        const bool legacySynth = synth && !TrackIsFMPlus(target);
        assert(Has(target,DEST_ENGINE_SHAPE)==legacySynth);
        assert(Has(target,DEST_ENGINE_MOTION)==(legacySynth && engine!=LENG_COMB));
        for(int parameter=0;parameter<8;++parameter) {
            const int id=DEST_FMPLUS_1+parameter;
            assert(Has(target,id)==TrackIsFMPlus(target));
            if(TrackIsFMPlus(target))
                assert(std::strcmp(VoiceDestinationLabel(target,id),FMPlusControlName(FMPlusIndex(target.algorithm),parameter))==0);
        }
        if (shapeLabels[engine])
            assert(std::strcmp(VoiceDestinationLabel(target,DEST_ENGINE_SHAPE),shapeLabels[engine])==0);
        if (motionLabels[engine])
            assert(std::strcmp(VoiceDestinationLabel(target,DEST_ENGINE_MOTION),motionLabels[engine])==0);
    }
    SetLogicalEngine(target,LENG_PRISM);
    assert(NextVoiceDestination(target,DEST_FINE2,1)==DEST_ENGINE_SHAPE);
    assert(NextVoiceDestination(target,DEST_ENGINE_SHAPE,1)==DEST_ENGINE_MOTION);
    assert(NextVoiceDestination(target,DEST_ENGINE_MOTION,1)==DEST_CUTOFF);
    target.engineType=ENGINE_USB;
    assert(!Has(target,DEST_ENGINE_SHAPE) && !Has(target,DEST_ENGINE_MOTION));
    // Global FX routing is unchanged by target context.
    m.destType=2; m.destParam=DEST_REV_MIX; lfoPopupSlot=0; lfoPopupField=2;
    ApplyLfoPopupEdit(-1); assert(m.destParam==DEST_PAN_MIX);

    // Shared filter envelope keeps its P-lock dots as focus moves.
    currentScreen=SCREEN_TRACK_PARAMS;
    source.steps[0].params.filterAttack=75;
    source.steps[0].params.filterCutoff=40;
    g_hardwareEncoderClicked=true;
    CpuClearBackground(UI_BG); DrawFilterLfoPage(State(SCREEN_TRACK_PARAMS,3,0));
    SaveFrame((out+"/filter-env.ppm").c_str());
    assert(Same(Pixel(19,57),UI_VALUE) && Same(Pixel(22,27),UI_VALUE));
    const int focusedAttackX = 6 + 75 * 19 / 99;
    assert(Same(Pixel(focusedAttackX,41),UI_ACTIVE));
    std::array<Color,OLED_WIDTH*OLED_HEIGHT> envFocused;
    std::copy(std::begin(g_oledCPUPixels),std::end(g_oledCPUPixels),envFocused.begin());
    CpuClearBackground(UI_BG); DrawFilterLfoPage(State(SCREEN_TRACK_PARAMS,3,1));
    assert(Same(Pixel(19,57),UI_VALUE));
    assert(!std::equal(envFocused.begin(),envFocused.end(),std::begin(g_oledCPUPixels),Same));
    assert(Same(Pixel(3,39),UI_CHROME));
    // The shared-page route affordances reflect active slots, not a fake target.
    g_hardwareEncoderClicked=false;
    source.lfo1Slots[1].destType=0;
    source.lfo2Slots[0].destType=0;
    CpuClearBackground(UI_BG); DrawFilterLfoPage(State(SCREEN_TRACK_PARAMS,1,0));
    std::array<Color,OLED_WIDTH*OLED_HEIGHT> routeCounts;
    std::copy(std::begin(g_oledCPUPixels),std::end(g_oledCPUPixels),routeCounts.begin());
    source.lfo1Slots[1].destType=1;
    source.lfo2Slots[0].destType=1;
    CpuClearBackground(UI_BG); DrawFilterLfoPage(State(SCREEN_TRACK_PARAMS,1,0));
    SaveFrame((out+"/filter-routes.ppm").c_str());
    auto ChangedIn = [&](int y0) {
        for (int y=y0; y<y0+5; ++y) for (int x=175; x<185; ++x)
            if (!Same(routeCounts[y*OLED_WIDTH+x], Pixel(x,y))) return true;
        return false;
    };
    assert(ChangedIn(27) && ChangedIn(54));
    puts("PASS: contextual cross-track LFO routing, saved routes, focus and Filter/ENV framebuffer");
}
