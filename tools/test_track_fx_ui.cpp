// Offline track-insert UI test: real handlers and 256x64 CPU framebuffer.
#define main SoundboyInteractiveMain
#include "../src/main.cpp"
#undef main
#include <cassert>
#include <array>
#include <cstdio>
#include <filesystem>

static bool Same(Color a, Color b) { return a.r == b.r && a.g == b.g && a.b == b.b; }
static Color Pixel(int x, int y) { return g_oledCPUPixels[y * OLED_WIDTH + x]; }
static UIState FxState(int row, int col) {
    static std::string notes;
    return UIState{SCREEN_PLACEHOLDER, 0, 0, 0, 4, 120.0f, false, 0,
        row, col, 0, false, notes, false, 0, "", 0, 0, "", 0};
}
static void DrawFx(int row, int col) {
    CpuClearBackground(UI_BG);
    DrawPlaceholderPage(FxState(row, col));
}
static void SaveFrame(const char* path) {
    FILE* f = std::fopen(path, "wb");
    assert(f);
    std::fprintf(f, "P6\n%d %d\n255\n", OLED_WIDTH, OLED_HEIGHT);
    for (Color p : g_oledCPUPixels) {
        const unsigned char rgb[3] = {p.r, p.g, p.b};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}
int main(int argc,char** argv) {
    const std::string out = argc>1 ? argv[1] : "build/track-fx/ui";
    std::filesystem::create_directories(out);
    selectedTrack = 0;
    cursorStep = 0;
    currentScreen = SCREEN_PLACEHOLDER;
    Track& trk = tracks[0];
    trk = Track{};
    StepParams& sp = trk.steps[0].params;

    // Popup uses its own cursor and preserves the SOUND choice.
    enginePopupOpen = true;
    enginePopupTab = 1;
    enginePopupCursor = LENG_PRISM;
    fxPopupCursor = TRACK_FX_NONE;
    g_enginePopupEncWasDown = true;
    HandleEnginePopupInputs(1, false, false);
    assert(fxPopupCursor == TRACK_FX_TAPE && enginePopupCursor == LENG_PRISM);
    HandleEnginePopupInputs(-1, false, false);
    assert(fxPopupCursor == TRACK_FX_NONE);
    HandleEnginePopupInputs(-1, false, false);
    assert(fxPopupCursor == TRACK_FX_REVERB);
    HandleEnginePopupInputs(1, false, false);
    assert(fxPopupCursor == TRACK_FX_NONE);
    for (int type : {TRACK_FX_NONE, TRACK_FX_TAPE, TRACK_FX_COMB,
                     TRACK_FX_FORMANT, TRACK_FX_REVERB}) {
        enginePopupOpen = true;
        fxPopupCursor = type;
        ConfirmEnginePopup();
        assert(!enginePopupOpen && trk.trackFxType == type);
        CpuClearBackground(UI_BG);
        DrawEnginePopup(FxState(1,7));
        assert(Same(Pixel(76,15 + type * 9),UI_ACTIVE));
    }
    fxPopupCursor = TRACK_FX_COMB;
    ConfirmEnginePopup();
    assert(!enginePopupOpen && trk.trackFxType == TRACK_FX_COMB);

    // Walk the arrow handler's focus helper through every visible control.
    for (int type : {TRACK_FX_NONE, TRACK_FX_TAPE, TRACK_FX_COMB,
                     TRACK_FX_FORMANT, TRACK_FX_REVERB}) {
        trk.trackFxType = type;
        for (int row : {1, 3}) {
            synthGridRow = row;
            synthGridCol = 7;
            std::array<bool, 9> visited{};
            do {
                assert(TrackFxFocusExists(type, row, synthGridCol));
                visited[synthGridCol] = true;
                NavigateTrackFxGrid(0, 1);
            } while (synthGridCol != 7);
            for (int col = 0; col < 9; ++col)
                assert(visited[col] == TrackFxFocusExists(type, row, col));
            synthGridCol = 7;
            do {
                assert(TrackFxFocusExists(type, row, synthGridCol));
                NavigateTrackFxGrid(0, -1);
            } while (synthGridCol != 7);
        }
        synthGridRow=1; synthGridCol=7;
        NavigateTrackFxGrid(1,0);
        assert(synthGridRow==3 && synthGridCol==7);
        if (type == TRACK_FX_COMB || type == TRACK_FX_FORMANT || type == TRACK_FX_REVERB) {
            synthGridRow=1; synthGridCol=2;
            NavigateTrackFxGrid(1,0);
            assert(synthGridRow==3 && synthGridCol==1);
        }
    }

    // Comb parameters and locks use independent storage; sends remain live.
    trk.trackFxType = TRACK_FX_COMB;
    const int oldTape = trk.tapeMemory;
    synthGridRow = 1; synthGridCol = 0;
    HandleParameterEditingInput(1, false, false, false, 0.016f);
    assert(trk.fxCombTune == 51 && trk.tapeMemory == oldTape);
    g_hardwareEncoderClicked = true;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.fxCombTune == 52 && trk.fxCombTune == 51);
    synthGridCol = 1; HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.fxCombFeedback == 51);
    synthGridCol = 2; HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.fxCombDamp == 46);
    synthGridRow = 3; synthGridCol = 0;
    HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.fxCombDrive == 1);
    synthGridCol = 1; HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.fxCombMix == 51);
    synthGridCol = 7; HandleParameterEditingInput(1, true, false, false, 0.016f);
    assert(sp.saturationSend == trk.saturationSend + 1);
    g_hardwareEncoderClicked = false;
    synthGridCol = 8; HandleParameterEditingInput(1, false, false, false, 0.016f);
    assert(trk.autoPanSend == 1);

    // Each new insert has five independent controls and P-locks.
    trk.trackFxType = TRACK_FX_FORMANT;
    synthGridRow=1; synthGridCol=0;
    HandleParameterEditingInput(1,false,false,false,0.016f);
    assert(trk.fxFormVowel==1 && sp.fxFormVowel==-1);
    g_hardwareEncoderClicked=true;
    HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxFormVowel==2 && trk.fxFormVowel==1);
    synthGridCol=1; HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxFormShift==51);
    synthGridCol=2; HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxFormReso==56);
    synthGridRow=3; synthGridCol=0;
    HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxFormDrive==1);
    synthGridCol=1; HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxFormMix==51);
    DrawFx(1,0);
    SaveFrame((out+"/formant.ppm").c_str());
    assert(Same(Pixel(41,25),UI_VALUE) && Same(Pixel(96,25),UI_VALUE));

    trk.trackFxType = TRACK_FX_REVERB;
    g_hardwareEncoderClicked=false;
    synthGridRow=1; synthGridCol=0;
    HandleParameterEditingInput(1,false,false,false,0.016f);
    assert(trk.fxVerbSize==56 && sp.fxVerbSize==-1);
    g_hardwareEncoderClicked=true;
    HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxVerbSize==57 && trk.fxVerbSize==56);
    synthGridCol=1; HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxVerbDecay==61);
    synthGridCol=2; HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxVerbDamp==46);
    synthGridRow=3; synthGridCol=0;
    HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxVerbDiffuse==76);
    synthGridCol=1; HandleParameterEditingInput(1,true,false,false,0.016f);
    assert(sp.fxVerbMix==36);
    DrawFx(1,0);
    SaveFrame((out+"/reverb.ppm").c_str());
    assert(Same(Pixel(41,25),UI_VALUE) && Same(Pixel(96,25),UI_VALUE));

    // Real framebuffer: selection and independent lock dots on the Comb page.
    g_hardwareEncoderClicked = true;
    DrawFx(1, 0);
    SaveFrame((out+"/comb.ppm").c_str());
    assert(Same(Pixel(41, 25), UI_VALUE) && Same(Pixel(96, 25), UI_VALUE));
    std::array<Color, OLED_WIDTH * OLED_HEIGHT> focused;
    std::copy(std::begin(g_oledCPUPixels), std::end(g_oledCPUPixels), focused.begin());
    DrawFx(1, 1);
    assert(!std::equal(focused.begin(), focused.end(), std::begin(g_oledCPUPixels), Same));
    assert(Same(Pixel(41, 25), UI_VALUE));
    g_hardwareEncoderClicked = false;
    trk.trackFxType = TRACK_FX_NONE;
    DrawFx(1, 7);
    SaveFrame((out+"/none.ppm").c_str());
    std::array<Color, OLED_WIDTH * OLED_HEIGHT> noneFrame;
    std::copy(std::begin(g_oledCPUPixels), std::end(g_oledCPUPixels), noneFrame.begin());
    trk.trackFxType = TRACK_FX_TAPE;
    DrawFx(1, 7);
    assert(!std::equal(noneFrame.begin(), noneFrame.end(), std::begin(g_oledCPUPixels), Same));
    puts("PASS: FX modal, focus navigation, Comb edits/locks, sends, CPU framebuffer");
}
