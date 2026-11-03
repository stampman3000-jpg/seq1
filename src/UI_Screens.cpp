#include "UI_Screens.hpp"
#include "UI_Draw.hpp"
#include "Globals.hpp"
#include <string>
#include <algorithm>
#include <iterator>
#include <cstring>
#include <cstdio> // Required for snprintf
#include <cmath>
#include "Audio_Engine.hpp"
#include "Sampler_Engine.hpp"
#include "Midi_Manager.hpp"

int enginePopupTab = 0;
int fxPopupCursor = 0;

// Helper function to build the active/queued pattern indicator string dynamically
static std::string GetPatternHeaderString() {
    std::string patStr = "P" + std::to_string(activePattern + 1);
    if (queuedPattern != -1) {
        patStr += "->P" + std::to_string(queuedPattern + 1); // e.g. "P1->P2"
    }
    return patStr;
}

static void DrawMicrotimingPopup(const UIState& state) {
    int mx = 38, my = 4;

    bool bodyFocused = (settingsHubOpen && settingsHubKind == 0 && settingsHubTab == 1 && settingsHubFocus == 1);
    const Track& trk = tracks[state.selectedTrack];

    auto DrawRowLabel = [&](const char* label, int y, bool selected) {
        DrawSelectableLabel3x5(label, mx + 8, y, selected, UI_VALUE);
    };

    bool row0Selected = (bodyFocused && stepUtilFocus == 0);
    int row0Y = my + 15;
    DrawRowLabel("TRACK LEN", row0Y, row0Selected);
    char lenBuf[16];
    snprintf(lenBuf, sizeof(lenBuf), "[ %2d STEPS ]", trk.stepLength);
    Draw3x5String(lenBuf, mx + 96, row0Y, row0Selected ? UI_VALUE : UI_CHROME);

    bool row1Selected = (bodyFocused && stepUtilFocus == 1);
    int row1Y = my + 25;
    DrawRowLabel("GLOBAL LEN", row1Y, row1Selected);
    char globBuf[16];
    if (masterLength == 0) {
        snprintf(globBuf, sizeof(globBuf), "[   INF   ]");
    } else {
        snprintf(globBuf, sizeof(globBuf), "[ %2d STEPS ]", masterLength);
    }
    Draw3x5String(globBuf, mx + 96, row1Y, row1Selected ? UI_VALUE : UI_CHROME);

    bool row2Selected = (bodyFocused && stepUtilFocus == 2);
    int row2Y = my + 35;
    DrawRowLabel("SWING", row2Y, row2Selected);
    int sw = std::clamp(trk.swing, 0, 99);
    char swBuf[8];
    snprintf(swBuf, sizeof(swBuf), "%d", sw);
    Draw3x5String(swBuf, mx + 150, row2Y, row2Selected ? UI_VALUE : UI_CHROME);
    int lineY = row2Y + 2;
    int lineX0 = mx + 62;
    int lineX1 = mx + 142;
    DrawPixelLine(lineX0, lineY, lineX1, lineY, row2Selected ? UI_VALUE : UI_CHROME);
    int cursorX = lineX0 + (sw * (lineX1 - lineX0)) / 99;
    DrawRectangle(cursorX - 1, lineY - 2, 3, 5, row2Selected ? UI_VALUE : UI_CHROME);

    bool row3Selected = (bodyFocused && stepUtilFocus == 3);
    int row3Y = my + 45;
    DrawRowLabel("KEY", row3Y, row3Selected);
    int root = (trk.keyScope == 0) ? globalKeyRoot : trk.keyRoot;
    int lock = (trk.keyScope == 0) ? globalKeyLock : trk.keyLock;
    root = std::clamp(root, 0, 11);
    if (lock == 0) {
        Draw3x5String("CHR", mx + 96, row3Y, row3Selected ? UI_VALUE : UI_CHROME);
    } else {
        Draw3x5String(scaleNotes[root].c_str(), mx + 96, row3Y, row3Selected ? UI_VALUE : UI_CHROME);
        Draw3x5String("MAJ", mx + 116, row3Y, row3Selected ? UI_VALUE : UI_CHROME);
    }
    Draw3x5String(trk.keyScope == 0 ? "GLB" : "TRK", mx + 140, row3Y, row3Selected ? UI_VALUE : UI_CHROME);
}

// Complete main rendering engine for Page 1: SEQ
void DrawSequencerScreen(const UIState& state) {
    std::string patStr = GetPatternHeaderString();
    
    // Append page indicator (P1 or P2) cleanly into the header title
    std::string pageIndicator = (activePage == 0) ? " P1" : " P2";
    std::string headerTitle = (state.currentScreen == SCREEN_SEQ_1_4) ? "TRK 1-4 " + patStr + pageIndicator : "TRK 5-8 " + patStr + pageIndicator;

    Draw5x5String(headerTitle.c_str(), 2, 1, UI_VALUE);
    Draw5x5String(state.isPlaying ? "[PLAY]" : "[STOP]", 84, 1, state.isPlaying ? UI_ACTIVE : UI_LABEL);

    std::string octStr = "OCT:" + std::to_string(state.currentOctave);
    Draw5x5String(octStr.c_str(), 124, 1, UI_LABEL);

    if (!state.activeNotesString.empty()) {
        std::string displayStr = "KEYS:[" + state.activeNotesString + "]";
        Draw5x5String(displayStr.c_str(), 162, 1, UI_VALUE);
    } else {
        // Displays active state on the Note page when no keys are pressed
        Draw5x5String(liveKeyboardActive ? "KB: ON" : "KB: OFF", 162, 1, UI_LABEL);
    }

    std::string bpmStr = std::to_string((int)state.tempo) + "BPM";
    Draw5x5String(bpmStr.c_str(), 218, 1, UI_LABEL);

    DrawVDivider(29);

    int trackOffset = (state.currentScreen == SCREEN_SEQ_5_8) ? 4 : 0;

    // Loop 1: Draw Track Names & Mute Strikethrough with Active Highlights
    for (int track = 0; track < 4; ++track) {
        int y = 9 + (track * 13) + 4;
        int absTrack = trackOffset + track;
        
        bool isSelected = (absTrack == state.selectedTrack);
        DrawSelectableLabel(tracks[absTrack].name.c_str(), 2, y, isSelected, UI_VALUE);

        if (tracks[absTrack].muted) {
            Color strikeColor = isSelected ? UI_BG : UI_VALUE;
            DrawPixelLine(2, y + 2, 24, y + 2, strikeColor);
        }
    }

    // Resolve current visual page offset (0 or 16)
    int stepOffset = activePage * 16;

    // Loop 2: Draw Steps Grid
    for (int track = 0; track < 4; ++track) {
        int absTrack = trackOffset + track;
        
        // Calculate playhead locally for this track (rests on step 1 when stopped)
        int localPlayhead = (tracks[absTrack].localTick < 0) ? 0 : (tracks[absTrack].localTick / 6) % tracks[absTrack].stepLength;

        for (int step = 0; step < 16; ++step) {
            int absStep = stepOffset + step;
            int x = 31 + (step * 14);
            int y = 9 + (track * 13);

            // Locate Sequencer cell draw inside DrawSequencerScreen:
                        bool stepOutOfBounds = (absStep >= tracks[absTrack].stepLength);
                        bool isCurrentPlayhead = (absStep == localPlayhead);
                        Step& s = tracks[absTrack].steps[absStep];

                        bool drawActive = (s.velocity > 0 && s.note >= 0); // Sentinel check
                        bool isStepCursor = (absStep == state.cursorStep && track == state.cursorTrack);
                        if (isStepCursor) {
                            char lbl[24], val[16];
                            snprintf(lbl, sizeof(lbl), "S%02d  VEL%d", absStep + 1, s.velocity);
                            snprintf(val, sizeof(val), "%s", (s.note >= 0) ? MidiToNote(s.note).c_str() : "---");
                            UiCaptureFocusText(lbl, val);
                        }
                        if (isStepCursor && state.blinkOn) {
                            drawActive = !drawActive;
                        }

                        if (stepOutOfBounds) {
                            DrawRectangleLines(x, y, 13, 13, UI_CHROME);
                            DrawPixel(x + 6, y + 6, UI_CHROME);
                        } else {
                            bool lit = isCurrentPlayhead && state.isPlaying;

                            if (drawActive) {
                                DrawRectangle(x, y, 13, 13, lit ? UI_ACTIVE : UI_VALUE);
                                
                                // Convert integer to string dynamically for drawing
                                std::string noteName = (s.note >= 0) ? MidiToNote(s.note) : "";

                                if (lit) {
                                    DrawRectangle(x + 1, y + 1, 11, 11, UI_BG);
                                    ParseAndDrawNote(noteName.c_str(), s.velocity, false, x, y, UI_ACTIVE);
                                } else {
                                    ParseAndDrawNote(noteName.c_str(), s.velocity, false, x, y, UI_BG);
                                }
                            } else {
                                // Empty steps recede to chrome so the filled ones carry the eye
                    DrawRectangle(x, y, 13, 13, lit ? UI_ACTIVE : UI_CHROME);
                    DrawRectangle(x + 1, y + 1, 11, 11, UI_BG);
                    
                    if (lit) {
                        DrawRectangle(x + 4, y + 4, 5, 5, UI_ACTIVE);
                    }
                }

                // Draw Microtiming Early/Late indicators inside Step frames
                if (s.microtiming != 0) {
                    Color mtColor = drawActive ? UI_BG : UI_VALUE;
                    if (isCurrentPlayhead && state.isPlaying && drawActive) mtColor = UI_VALUE;

                    if (s.microtiming < 0) {
                        DrawPixel(x + 2, y + 11, mtColor);
                        DrawPixel(x + 3, y + 11, mtColor);
                    } else {
                        DrawPixel(x + 9, y + 11, mtColor);
                        DrawPixel(x + 10, y + 11, mtColor);
                    }
                }
            }
        }
    }
}
// Complete main rendering engine for Page 2: TRIGS
/*void DrawTriggersScreen(const UIState& state) {
    std::string patStr = GetPatternHeaderString();
    
    // Append page indicator (P1 or P2) cleanly into the header title
    std::string pageIndicator = (activePage == 0) ? " P1" : " P2";
    std::string headerTitle = (state.currentScreen == SCREEN_TRIG_1_4) ? "TRIG 1-4 " + patStr + pageIndicator : "TRIG 5-8 " + patStr + pageIndicator;

    Draw5x5String(headerTitle.c_str(), 2, 1, UI_VALUE);
    Draw5x5String(state.isPlaying ? "[PLAY]" : "[STOP]", 84, 1, UI_VALUE);

    std::string octStr = "OCT:" + std::to_string(state.currentOctave);
    Draw5x5String(octStr.c_str(), 124, 1, UI_VALUE);

    if (!state.activeNotesString.empty()) {
        std::string displayStr = "KEYS:[" + state.activeNotesString + "]";
        Draw5x5String(displayStr.c_str(), 162, 1, UI_VALUE);
    } else {
        // Displays active state on the Trigger page when no keys are pressed
        Draw5x5String(liveKeyboardActive ? "KB: ON" : "KB: OFF", 162, 1, UI_VALUE);
    }

    std::string bpmStr = std::to_string((int)state.tempo) + "BPM";
    Draw5x5String(bpmStr.c_str(), 218, 1, UI_VALUE);

    DrawVDivider(29);

    int trackOffset = (state.currentScreen == SCREEN_TRIG_5_8) ? 4 : 0;

    // Loop 1: Draw Track Names & Mute Strikethrough with Active Highlights
    for (int track = 0; track < 4; ++track) {
        int y = 9 + (track * 13) + 4;
        int absTrack = trackOffset + track;
        
        bool isSelected = (absTrack == state.selectedTrack);
        DrawSelectableLabel(tracks[absTrack].name.c_str(), 2, y, isSelected, UI_VALUE);

        if (tracks[absTrack].muted) {
            Color strikeColor = isSelected ? UI_BG : UI_VALUE;
            DrawPixelLine(2, y + 2, 24, y + 2, strikeColor);
        }
    }

    // Resolve current visual page offset (0 or 16)
    int stepOffset = activePage * 16;

    // Loop 2: Draw Triggers Grid
    for (int track = 0; track < 4; ++track) {
        int absTrack = trackOffset + track;
        
        // Calculate playhead locally for this track (rests on step 1 when stopped)
        int localPlayhead = (tracks[absTrack].localTick < 0) ? 0 : (tracks[absTrack].localTick / 6) % tracks[absTrack].stepLength;

        for (int step = 0; step < 16; ++step) {
            // Map the screen column directly to our absolute step index (0..31)
            int absStep = stepOffset + step;
            int x = 31 + (step * 14);
            int y = 9 + (track * 13);

            bool stepOutOfBounds = (absStep >= tracks[absTrack].stepLength);
            bool isCurrentPlayhead = (absStep == localPlayhead);
            Step& s = tracks[absTrack].steps[absStep];

            // Sync triggers display directly with active notes
            bool drawActive = (s.velocity > 0 && !s.note.empty());
            bool isStepCursor = (absStep == state.cursorStep && track == state.cursorTrack);
            if (isStepCursor && state.blinkOn) {
                drawActive = !drawActive;
            }

            if (stepOutOfBounds) {
                // Draw a beautiful, dimmed hollow box with center dot for inactive polymetric steps
                DrawRectangleLines(x, y, 13, 13, UI_CHROME);
                DrawPixel(x + 6, y + 6, UI_CHROME);
            } else {
                if (drawActive) {
                    DrawRectangle(x, y, 13, 13, UI_VALUE);
                    
                    if (isCurrentPlayhead && state.isPlaying) {
                        DrawRectangle(x + 1, y + 1, 11, 11, UI_BG);
                        DrawTrigInBox(s.condition.c_str(), s.retrigger, x, y, UI_VALUE);
                    } else {
                        DrawTrigInBox(s.condition.c_str(), s.retrigger, x, y, UI_BG);
                    }
                } else {
                    DrawRectangle(x, y, 13, 13, UI_VALUE);
                    DrawRectangle(x + 1, y + 1, 11, 11, UI_BG);
                    
                    if (isCurrentPlayhead && state.isPlaying) {
                        DrawRectangle(x + 4, y + 4, 5, 5, UI_VALUE);
                    }
                }
            }
        }
    }

    // Draw Microtiming Popup overlay when editing on this page
    bool isShiftHeld = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool isAltHeld = IsKeyDown(KEY_X);
    if (isShiftHeld && isAltHeld) {
        DrawMicrotimingPopup(state);
    }
}*/
// One screen per engine, with the existing input grid and lock semantics.
#include "UI_EngineScreen.hpp"

static void DrawExistingUsbScreen(const UIState& state) {
    std::string headerTrack = "T" + std::to_string(state.selectedTrack + 1) + " " + GetPatternHeaderString();
    Draw5x5String(headerTrack.c_str(), 2, 1, UI_VALUE);
    
    std::string bpmStr = std::to_string((int)state.tempo) + "BPM";
    Draw5x5String(bpmStr.c_str(), 218, 1, UI_VALUE);

    int row1Y = 8;
    int row2Y = 36;

    const Track& trk = tracks[state.selectedTrack];
    const StepParams& sp = trk.steps[state.cursorStep].params; // Read overrides from active step

    extern bool g_hardwareEncoderClicked;
    bool isAltHeld = IsKeyDown(KEY_X) || g_hardwareEncoderClicked;
    const int visibleAlgorithm = isAltHeld ? ResolveTrackAlgorithm(trk, sp) : trk.algorithm;
    auto GetEffectiveVal = [&](int stepVal, int trackVal, int drawX, int drawY, bool& isLocked) {
        if (!isAltHeld) {
            isLocked = false;
            return trackVal;
        }
        if (stepVal == -1) {
            isLocked = false;
            return trackVal;
        }
        isLocked = true;
        DrawRectangle(drawX, drawY, 2, 2, UI_VALUE); // 2x2 dot
        return stepVal;
    };

    if (trk.engineType == ENGINE_USB) {
        Draw5x5String("ENG: USB IN", 76, 1, UI_LABEL);

        int displayStep = isAltHeld ? (state.cursorStep + 1) : (state.playhead + 1);
        std::string stepStr = "STEP: " + std::to_string(displayStep);
        Draw5x5String(stepStr.c_str(), 168, 1, UI_VALUE);

        bool srcSelected = (state.synthGridRow == 1 && state.synthGridCol == 0);
        bool lvlSelected = (state.synthGridRow == 1 && state.synthGridCol == 1);

        bool lLvl = false;
        int effLvl = GetEffectiveVal(sp.masterVolume, trk.masterVolume, 214, 54, lLvl);

        DrawSelectableLabel("SRC", 8, 20, srcSelected, UI_LABEL);
        const char* capName = GetUsbCaptureName(GetUsbCaptureIndex());
        char nameBuf[29];
        int n = 0;
        for (; capName[n] != '\0' && n < 28; ++n) nameBuf[n] = capName[n];
        nameBuf[n] = '\0';
        Draw3x5String(nameBuf, 8, 32, srcSelected ? UI_ACTIVE : UI_VALUE);
        char rateBuf[24];
        snprintf(rateBuf, sizeof(rateBuf), "%d %d", GetAudioSampleRate(), GetAudioPeriodFrames());
        Draw3x5String(rateBuf, 8, 42, UI_CHROME);
        if (GetUsbCaptureCount() <= 0) {
            Draw3x5String("SILENCE", 80, 42, UI_CHROME);
        }

        DrawLevelBars(effLvl, 214, 18, 13, 28, lvlSelected, UI_VALUE);
        DrawSelectableLabel3x5("LVL", 212, 54, lvlSelected, UI_LABEL);
    }
    if (state.synthGridCol == 0) {
        char source[16]; snprintf(source, sizeof(source), "%d", GetUsbCaptureIndex()+1);
        UiCaptureFocusText("USB SOURCE", source);
    } else {
        char value[16]; snprintf(value, sizeof(value), "%d", isAltHeld && sp.masterVolume != -1 ? sp.masterVolume : trk.masterVolume);
        UiCaptureFocusText("LEVEL", value);
    }
}

void DrawSynthScreen(const UIState& state) {
    if (tracks[state.selectedTrack].engineType == ENGINE_USB) {
        DrawExistingUsbScreen(state);
        return;
    }
    EngineUi::Draw(state);
}

void DrawFilterLfoPage(const UIState& state) {
    const Track& trk = tracks[state.selectedTrack];
    const StepParams& sp = trk.steps[state.cursorStep].params; // Overrides on active editing step

    // Local helper: gets effective value & renders dot next to label if locked
    bool isAltHeld = (IsKeyDown(KEY_X) && !IsKeyDown(KEY_LEFT_SHIFT) && !IsKeyDown(KEY_RIGHT_SHIFT)) ||
                     g_hardwareEncoderClicked;
    auto GetEffectiveVal = [&](int stepVal, int trackVal, int drawX, int drawY, bool& isLocked) {
        if (!isAltHeld) {
            isLocked = false;
            return trackVal;
        }
        if (stepVal == -1) {
            isLocked = false;
            return trackVal;
        }
        isLocked = true;
        DrawRectangle(drawX, drawY, 2, 2, UI_VALUE); // 2x2 dot
        return stepVal;
    };

    bool lType = false;
    int effType = GetEffectiveVal(sp.filterType, trk.filterType, 79, 27, lType);
    if (effType < 0) effType = 0;
    if (effType > 4) effType = 4;

    // Labels stay LPF/HPF/BPF; 24 dB reuses LPF/HPF (steeper curve distinguishes).
    const char* typeStr = "BPF";
    if (effType == 0 || effType == 3) typeStr = "LPF";
    else if (effType == 1 || effType == 4) typeStr = "HPF";

    // Track & Pattern Header (x=2)
    std::string headerTrack = "TRACK " + std::to_string(state.selectedTrack + 1) + " " + GetPatternHeaderString();
    Draw5x5String(headerTrack.c_str(), 2, 1, UI_VALUE);

    // Active Filter Type (x=76)
    std::string filterTypeStr = std::string("TYPE: ") + typeStr;
    Draw5x5String(filterTypeStr.c_str(), 76, 1, UI_VALUE);

    // Dynamic Step Counter (x=168)
    int displayStep = isAltHeld ? (state.cursorStep + 1) : (state.playhead + 1);
    std::string stepStr = "STEP: " + std::to_string(displayStep);
    Draw5x5String(stepStr.c_str(), 168, 1, UI_VALUE);

    // BPM Header (x=218)
    std::string bpmStr = std::to_string((int)state.tempo) + "BPM";
    Draw5x5String(bpmStr.c_str(), 218, 1, UI_VALUE);

    // Symmetrical single dividing line down the exact middle of the screen
    DrawVDivider(128);

    bool lCut = false, lRes = false;
    int effCut = GetEffectiveVal(sp.filterCutoff, trk.filterCutoff, 22, 27, lCut);
    int effRes = GetEffectiveVal(sp.filterResonance, trk.filterResonance, 50, 27, lRes);

    // Dim graph frames keep the active curves as the sharpest marks on OLED.
    DrawPixelRectLines(3, 10, 85, 16, UI_CHROME);
    DrawFilterCurve(effCut, effRes, effType, 4, 11, 80, 14, UI_VALUE);

    bool lFAtk = false, lFDec = false, lFSus = false, lFRel = false;
    int effFAtk = GetEffectiveVal(sp.filterAttack, trk.filterAttack, 19, 57, lFAtk);
    int effFDec = GetEffectiveVal(sp.filterDecay, trk.filterDecay, 43, 57, lFDec);
    int effFSus = GetEffectiveVal(sp.filterSustain, trk.filterSustain, 67, 57, lFSus);
    int effFRel = GetEffectiveVal(sp.filterRelease, trk.filterRelease, 91, 57, lFRel);

    Draw3x5String("ENV", 5, 34, UI_LABEL);
    DrawPixelRectLines(3, 39, 85, 16, UI_CHROME);
    const int envX = 6, envY = 41, envW = 79, envH = 12;
    const int ax = envX + std::clamp(effFAtk, 0, 99) * 19 / 99;
    const int dx = ax + std::clamp(effFDec, 0, 99) * 19 / 99;
    const int sy = envY + (99 - std::clamp(effFSus, 0, 99)) * (envH - 2) / 99;
    const int rx = envX + envW - 1 - std::clamp(effFRel, 0, 99) * 19 / 99;
    DrawPixelLine(envX, envY + envH - 1, ax, envY, UI_VALUE);
    DrawPixelLine(ax, envY, dx, sy, UI_VALUE);
    DrawPixelLine(dx, sy, rx, sy, UI_VALUE);
    DrawPixelLine(rx, sy, envX + envW - 1, envY + envH - 1, UI_VALUE);
    if (state.synthGridRow == 3 && state.synthGridCol >= 0 && state.synthGridCol <= 3) {
        const int nodeX[4] = {ax, dx, rx, envX + envW - 1};
        const int nodeY[4] = {envY, sy, sy, envY + envH - 1};
        DrawRectangle(nodeX[state.synthGridCol] - 1, nodeY[state.synthGridCol] - 1,
                      3, 3, UI_ACTIVE);
    }

    auto DrawLeftLabel = [&](const char* lbl, int lx, int ly, bool selected, int boxW) {
        DrawSelectableLabel3x5(lbl, lx, ly, selected, UI_VALUE);
    };

    DrawLeftLabel("CUT", 4, 26, (state.synthGridRow == 1 && state.synthGridCol == 0), 19);
    DrawLeftLabel("RES", 32, 26, (state.synthGridRow == 1 && state.synthGridCol == 1), 19);
    {
        bool typSel = (state.synthGridRow == 1 && state.synthGridCol == 2);
        DrawLeftLabel("TYP", 60, 26, typSel, 19);
        if (typSel) {
            // Overlay shows 12 vs 24 so the two LPF/HPF slots are distinguishable
            const char* slope = (effType >= 3) ? "24" : "12";
            UiCaptureFocusText("TYP", slope);
        }
    }
    DrawLeftLabel("DPT", 94, 26, (state.synthGridRow == 1 && state.synthGridCol == 3), 19);

    bool lFDpt = false;
    int effFDpt = GetEffectiveVal(sp.filterEnvDepth, trk.filterEnvDepth, 114, 27, lFDpt);
    DrawDepthWedgeGraphic(effFDpt, 97, 11, 24, 14, (state.synthGridRow == 1 && state.synthGridCol == 3), UI_VALUE);

    // A, D, S, R are squeezed leftward to clear Column 3
    DrawLeftLabel("A", 12, 56, (state.synthGridRow == 3 && state.synthGridCol == 0), 7);
    DrawLeftLabel("D", 36, 56, (state.synthGridRow == 3 && state.synthGridCol == 1), 7);
    DrawLeftLabel("S", 60, 56, (state.synthGridRow == 3 && state.synthGridCol == 2), 7);
    DrawLeftLabel("R", 84, 56, (state.synthGridRow == 3 && state.synthGridCol == 3), 7);

    // Draw VOY (Voice Count) and PRT (Portamento Glide) Stacked block (Row 3, Col 4)
        bool voyPrtSelected = (state.synthGridRow == 3 && state.synthGridCol == 4);
        bool isShiftHeld = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);

        // Resolve Voice effective value
        bool lVoy = false;
        int effVoy = GetEffectiveVal(sp.polyMode, trk.polyMode, 114, 39, lVoy);
        if (effVoy < 1) effVoy = 1;
        if (effVoy > 4) effVoy = 4;

        // Resolve Glide effective value
        bool lPrt = false;
        int effPrt = GetEffectiveVal(sp.glideTime, trk.glideTime, 114, 49, lPrt);

        // Draw clean bounding box outline around the entire block when focused
        if (voyPrtSelected) {
            DrawPixelRectLines(92, 36, 33, 21, UI_ACTIVE);
        }

    // 1. Draw Voice Limit (VOY)
        Draw3x5String("VOY:", 94, 39, UI_LABEL);
        // VOY is highlighted whenever focused (with or without Shift)
        if (voyPrtSelected) {
            DrawRectangle(113, 38, 11, 7, UI_ACTIVE);
            Draw3x5Char('0' + effVoy, 114, 39, UI_BG);
        } else {
            Draw3x5Char('0' + effVoy, 114, 39, UI_VALUE);
        }

        // 2. Draw Portamento Glide (PRT)
        Draw3x5String("PRT:", 94, 49, UI_LABEL);
        // PRT is highlighted ONLY when focused AND Shift is held
        if (effPrt == 0) {
            DrawSelectableLabel3x5("--", 114, 49, voyPrtSelected && isShiftHeld, UI_LABEL);
        } else {
            char prtBuf[8];
            snprintf(prtBuf, sizeof(prtBuf), "%02d", effPrt);
            DrawSelectableLabel3x5(prtBuf, 114, 49, voyPrtSelected && isShiftHeld, UI_VALUE);
        }

    // Spacious LFO Layout on the Right Half of the screen (x = 128 to 255)
    auto DrawLfoRow = [&](int rowNum, int yPos, int lfoWave, int lfoSpeed, int lfoDepth, int lfoTrig, int lfoSync, const char* modDesc) {
        // Offset visual column checks by 1 if processing LFO 2 (Row 3)
        int colOffset = (rowNum == 3) ? 1 : 0;

        bool wSelected = (state.synthGridRow == rowNum && state.synthGridCol == 4 + colOffset);
        bool sSelected = (state.synthGridRow == rowNum && state.synthGridCol == 5 + colOffset);
        bool dSelected = (state.synthGridRow == rowNum && state.synthGridCol == 6 + colOffset);
        bool tSelected = (state.synthGridRow == rowNum && state.synthGridCol == 7 + colOffset);
        bool sySelected = (state.synthGridRow == rowNum && state.synthGridCol == 8 + colOffset);

        // --- FETCH EFFECTIVE VALUE LOCKS ---
        bool lLWave = false, lLSpeed = false, lLDepth = false, lLTrig = false, lLSync = false;
        int effLWave = (rowNum == 1) ? GetEffectiveVal(sp.lfo1Wave, lfoWave, 134, yPos + 10, lLWave) : GetEffectiveVal(sp.lfo2Wave, lfoWave, 134, yPos + 10, lLWave);
        int effLSpeed = (rowNum == 1) ? GetEffectiveVal(sp.lfo1Speed, lfoSpeed, 159, yPos + 10, lLSpeed) : GetEffectiveVal(sp.lfo2Speed, lfoSpeed, 159, yPos + 10, lLSpeed);
        int effLDepth = (rowNum == 1) ? GetEffectiveVal(sp.lfo1Depth, lfoDepth, 185, yPos + 10, lLDepth) : GetEffectiveVal(sp.lfo2Depth, lfoDepth, 185, yPos + 10, lLDepth);
        int effLTrig = (rowNum == 1) ? GetEffectiveVal(sp.lfo1Trigger, lfoTrig, 211, yPos + 10, lLTrig) : GetEffectiveVal(sp.lfo2Trigger, lfoTrig, 211, yPos + 10, lLTrig);
        int effLSync = (rowNum == 1) ? GetEffectiveVal(sp.lfo1Sync, lfoSync, 229, yPos + 10, lLSync) : GetEffectiveVal(sp.lfo2Sync, lfoSync, 229, yPos + 10, lLSync);

        if (wSelected) DrawRectangle(134, yPos, 16, 8, UI_VALUE);
        if (effLWave == 0)      Draw3x5String("SIN", 135, yPos + 1, wSelected ? UI_BG : UI_LABEL);
                else if (effLWave == 1) Draw3x5String("TRI", 135, yPos + 1, wSelected ? UI_BG : UI_LABEL);
                else if (effLWave == 2) Draw3x5String("SAW", 135, yPos + 1, wSelected ? UI_BG : UI_LABEL);
                else if (effLWave == 3) Draw3x5String("SQR", 135, yPos + 1, wSelected ? UI_BG : UI_LABEL);
                else if (effLWave == 4) Draw3x5String("S&H", 135, yPos + 1, wSelected ? UI_BG : UI_LABEL);
                else                    Draw3x5String("SEQ", 135, yPos + 1, wSelected ? UI_BG : UI_LABEL); // ADDED: "SEQ" label [1]

        DrawOctagonKnob(168, yPos + 4, effLSpeed / 99.0f, sSelected, UI_VALUE);
        
        DrawDepthWedgeGraphic(effLDepth, 186, yPos, 16, 8, dSelected, UI_VALUE);

        DrawPixelRectLines(213, yPos, 10, 8, UI_CHROME);
        if (effLTrig) DrawRectangle(215, yPos + 2, 6, 4, UI_VALUE);

        DrawPixelRectLines(231, yPos, 10, 8, UI_CHROME);
        if (effLSync) DrawRectangle(233, yPos + 2, 6, 4, UI_VALUE);

        auto DrawMidLabel = [&](const char* lbl, int lx, int ly, bool selected, int boxW) {
            DrawSelectableLabel3x5(lbl, lx, ly, selected, UI_VALUE);
        };

        DrawMidLabel("WAV", 134, yPos + 10, wSelected, 18);
        DrawMidLabel("SPD", 159, yPos + 10, sSelected, 18);
        DrawMidLabel("DPT", 185, yPos + 10, dSelected, 18);
        DrawMidLabel("TRG", 211, yPos + 10, tSelected, 18);
        DrawMidLabel("SYN", 229, yPos + 10, sySelected, 18);

        bool routingSelected = false;
        if (rowNum == 1 && state.synthGridRow == 2) routingSelected = true;
        if (rowNum == 3 && state.synthGridRow == 4) routingSelected = true;

        DrawSelectableLabel3x5(modDesc, 134, yPos + 17, routingSelected, UI_VALUE);
    }; // Semicolon explicitly closes DrawLfoRow

    const int route1Count = std::count_if(std::begin(trk.lfo1Slots), std::end(trk.lfo1Slots),
        [](const ModSlot& slot) { return slot.destType != 0; });
    const int route2Count = std::count_if(std::begin(trk.lfo2Slots), std::end(trk.lfo2Slots),
        [](const ModSlot& slot) { return slot.destType != 0; });
    std::string mod1Text = "LFO1 ROUTE " + std::to_string(route1Count) + "/3 >";
    std::string mod2Text = "LFO2 ROUTE " + std::to_string(route2Count) + "/3 >";

    DrawLfoRow(1, 10, trk.lfo1Wave, trk.lfo1Speed, trk.lfo1Depth, trk.lfo1Trigger, trk.lfo1Sync, mod1Text.c_str());
    DrawLfoRow(3, 37, trk.lfo2Wave, trk.lfo2Speed, trk.lfo2Depth, trk.lfo2Trigger, trk.lfo2Sync, mod2Text.c_str());
}// Complete main rendering engine for Page 5: GLOBAL MASTER EFFECTS
void DrawGlobalFXPage(const UIState& state) {
    std::string patStr = GetPatternHeaderString();
    Draw5x5String(("GLOBAL MASTER FX " + patStr).c_str(), 2, 1, UI_VALUE); // Draws clean header

    // Standardized Step Indicator
    bool isAltHeld = IsKeyDown(KEY_X) && !IsKeyDown(KEY_LEFT_SHIFT) && !IsKeyDown(KEY_RIGHT_SHIFT);
    int displayStep = isAltHeld ? (state.cursorStep + 1) : (state.playhead + 1);
    std::string stepStr = "STEP: " + std::to_string(displayStep);
    Draw5x5String(stepStr.c_str(), 168, 1, UI_VALUE);

    std::string bpmStr = std::to_string((int)state.tempo) + "BPM";
    Draw5x5String(bpmStr.c_str(), 218, 1, UI_VALUE);

    // Symmetrical vertical columns dividers
    DrawVDivider(64);
    DrawVDivider(128);
    DrawVDivider(192);

    // Loop over the 4 master blocks (Width of each column = 64 pixels)
    for (int col = 0; col < 4; ++col) {
        int baseX = col * 64;
        
        // Pass max value (99) to force static fully drawn peak icons!
        if (col == 0)      DrawWavesIcon(baseX + 22, 11, 99, UI_VALUE);
        else if (col == 1) DrawSunIcon(baseX + 22, 11, 99, UI_VALUE);
        else if (col == 2) DrawRainIcon(baseX + 22, 11, 99, UI_VALUE);
        else               DrawTornadoIcon(baseX + 22, 11, 99, UI_VALUE);

        // Helper lambda to procedurally render sliders & selection labels
        auto DrawFXControl = [&](const char* label, int val, int minVal, int maxVal, int gridX, int gridY, int xOffset) {
            bool selected = (state.synthGridRow == gridY && state.synthGridCol == gridX);
            int sx = baseX + xOffset;
            
            // Spaced out vertical coordinates completely eliminates text overlapping:
            // Row 1 Slider at y=28, Label at y=35
            // Row 2 Slider at y=44, Label at y=51
            int sy = (gridY == 1) ? 28 : 44;
            
            // Draw compact slider with showValue = false to remove numerical overlays
            DrawSlider(val, minVal, maxVal, sx, sy, 21, selected, false, UI_VALUE);
            
            // Render selection label
            int lx = sx + 10 - MeasureText3x5(label) / 2;
            DrawSelectableLabel3x5(label, lx, sy + 7, selected, UI_VALUE);
        };

        // Render parameters contextually per column
        if (col == 0) {
            DrawFXControl("DEC", globalFX.reverbDecay, 0, 99, 0, 1, 6);
            DrawFXControl("SIZ", globalFX.reverbSize, 0, 99, 1, 1, 36);
            DrawFXControl("PRE", globalFX.reverbPredelay, 0, 99, 0, 2, 6);
            DrawFXControl("MIX", globalFX.reverbMix, 0, 99, 1, 2, 36);
        } else if (col == 1) {
            DrawFXControl("SAT", globalFX.satLevel, 0, 99, 2, 1, 6);
            DrawFXControl("SYM", globalFX.satSymmetry, 0, 99, 3, 1, 36);
            DrawFXControl("TGT",  globalFX.satOverdrive, 0, 99, 2, 2, 6);
            DrawFXControl("MIX", globalFX.satMix, 0, 99, 3, 2, 36);
        } else if (col == 2) {
            DrawFXControl("TIM", globalFX.delayTime, 0, 99, 4, 1, 6);
            DrawFXControl("FB",  globalFX.delayFeedback, 0, 99, 5, 1, 36);
            DrawFXControl("PNG", globalFX.delayPingPong, 0, 1, 4, 2, 6);
            DrawFXControl("MIX", globalFX.delayMix, 0, 99, 5, 2, 36);
        } else {
                    DrawFXControl("RAT", globalFX.autoPanTime, 0, 99, 6, 1, 6);
                    DrawFXControl("VOI", globalFX.autoPanFeedback, 0, 99, 7, 1, 36);
                    DrawFXControl("DEP", globalFX.autoPanWidth, 0, 99, 6, 2, 6);
                    DrawFXControl("MIX", globalFX.autoPanMix, 0, 99, 7, 2, 36);
                }
            }
        }
void DrawPlaceholderPage(const UIState& state) {
    // 1. Header
    std::string headerTrack = "TRACK " + std::to_string(state.selectedTrack + 1) + " " + GetPatternHeaderString();
    Draw5x5String(headerTrack.c_str(), 2, 1, UI_VALUE);

    // Standardized Step Indicator (Declared once at the top)
    bool isAltHeld = (IsKeyDown(KEY_X) && !IsKeyDown(KEY_LEFT_SHIFT) && !IsKeyDown(KEY_RIGHT_SHIFT)) ||
                     g_hardwareEncoderClicked;
    int displayStep = isAltHeld ? (state.cursorStep + 1) : (state.playhead + 1);
    std::string stepStr = "STEP: " + std::to_string(displayStep);
    Draw5x5String(stepStr.c_str(), 168, 1, UI_VALUE);

    std::string bpmStr = std::to_string((int)state.tempo) + "BPM";
    Draw5x5String(bpmStr.c_str(), 218, 1, UI_VALUE);

    // 2. Draw Left-Hand Side Tape Buffer Panel (x = 0 to 173)
    DrawPixelRectLines(3, 11, 169, 48, UI_CHROME);

    const Track& trk = tracks[state.selectedTrack];
    const StepParams& sp = trk.steps[state.cursorStep].params;

    auto GetEffectiveVal = [&](int stepVal, int trackVal, int drawX, int drawY, bool& isLocked) {
        if (!isAltHeld) {
            isLocked = false;
            return trackVal;
        }
        if (stepVal == -1) {
            isLocked = false;
            return trackVal;
        }
        isLocked = true;
        DrawRectangle(drawX, drawY, 2, 2, UI_VALUE); // 2x2 dot
        return stepVal;
    };

    auto DrawEncoder = [&](const char* label, int val, int minVal, int maxVal, int cx, int cy, int gridCol, int gridRow, bool locked) {
        bool selected = (state.synthGridRow == gridRow && state.synthGridCol == gridCol);
        
        // Draw the octagonal knob representing encoder state
        float norm = (float)(val - minVal) / (maxVal - minVal);
        DrawOctagonKnob(cx, cy, norm, selected, UI_VALUE);

        // Draw selection label box and 3x5 text
        int lx = cx - 5;
        int ly = (gridRow == 1) ? 26 : 53;
        
        DrawSelectableLabel3x5(label, lx, ly, selected, UI_VALUE);
    };

    if (trk.trackFxType == TRACK_FX_NONE) {
        Draw5x5String("ADD TRACK FX", 50, 32, UI_VALUE);
    } else if (trk.trackFxType == TRACK_FX_COMB ||
               trk.trackFxType == TRACK_FX_FORMANT || trk.trackFxType == TRACK_FX_REVERB) {
        const bool comb = trk.trackFxType == TRACK_FX_COMB;
        const bool formant = trk.trackFxType == TRACK_FX_FORMANT;
        const char* title = comb ? "COMB FILTER" : formant ? "FORMANT FILTER" : "DENSE REVERB";
        Draw3x5String(title, formant ? 52 : 58, 13, UI_LABEL);
        if (comb) DrawPixelLine(15, 20, 160, 20, UI_CHROME);
        else if (formant) {
            DrawPixelLine(15, 20, 160, 20, UI_CHROME);
            for (int x : {28, 144}) {
                DrawPixelLine(x - 3, 20, x, 17, UI_LABEL);
                DrawPixelLine(x, 17, x + 3, 20, UI_LABEL);
            }
        } else {
            for (int x = 16; x <= 158; x += 8) DrawPixelLine(x, 20, x + 3, 20, UI_CHROME);
            for (int x : {42, 86, 130}) DrawPixelLine(x, 18, x, 22, UI_LABEL);
        }
        const char* combLabels[5] = {"TUNE", "FDB", "DAMP", "DRIVE", "MIX"};
        const char* formLabels[5] = {"VOW", "SHF", "RES", "DRV", "MIX"};
        const char* verbLabels[5] = {"SIZE", "DEC", "DAMP", "DIFF", "MIX"};
        const char* const* labels = comb ? combLabels : formant ? formLabels : verbLabels;
        const int trackVals[5] = {
            comb ? trk.fxCombTune : formant ? trk.fxFormVowel : trk.fxVerbSize,
            comb ? trk.fxCombFeedback : formant ? trk.fxFormShift : trk.fxVerbDecay,
            comb ? trk.fxCombDamp : formant ? trk.fxFormReso : trk.fxVerbDamp,
            comb ? trk.fxCombDrive : formant ? trk.fxFormDrive : trk.fxVerbDiffuse,
            comb ? trk.fxCombMix : formant ? trk.fxFormMix : trk.fxVerbMix};
        const int stepVals[5] = {
            comb ? sp.fxCombTune : formant ? sp.fxFormVowel : sp.fxVerbSize,
            comb ? sp.fxCombFeedback : formant ? sp.fxFormShift : sp.fxVerbDecay,
            comb ? sp.fxCombDamp : formant ? sp.fxFormReso : sp.fxVerbDamp,
            comb ? sp.fxCombDrive : formant ? sp.fxFormDrive : sp.fxVerbDiffuse,
            comb ? sp.fxCombMix : formant ? sp.fxFormMix : sp.fxVerbMix};
        const int cx[5] = {31, 86, 141, 59, 114};
        const int cy[5] = {30, 30, 30, 44, 44};
        const int col[5] = {0, 1, 2, 0, 1};
        const int row[5] = {1, 1, 1, 3, 3};
        for (int i = 0; i < 5; ++i) {
            bool locked = false;
            int value = GetEffectiveVal(stepVals[i], trackVals[i], cx[i] + 10, cy[i] - 5, locked);
            bool selected = state.synthGridRow == row[i] && state.synthGridCol == col[i];
            DrawOctagonKnob(cx[i], cy[i], (float)std::clamp(value, 0, 99) / 99.0f, selected, UI_VALUE);
            DrawSelectableLabel3x5(labels[i], cx[i] - (int)std::strlen(labels[i]) * 2,
                                   cy[i] + 9, selected, UI_VALUE);
        }
    } else {
    // Row 1 Encoders (TAPE FX Page 4, Columns 0 to 6)
    bool lMem = false, lHds = false, lSpr = false, lSpd = false, lTet = false, lDrf = false, lDrt = false;
    int effMem  = GetEffectiveVal(sp.tapeMemory, trk.tapeMemory, 14, 18, lMem);
    int effHds  = GetEffectiveVal(sp.tapeHeads, trk.tapeHeads, 38, 18, lHds);
    int effSpr  = GetEffectiveVal(sp.tapeSpread, trk.tapeSpread, 62, 18, lSpr);
    int effSpd  = GetEffectiveVal(sp.tapeSpeed, trk.tapeSpeed, 86, 18, lSpd);
    int effTet  = GetEffectiveVal(sp.tapeTether, trk.tapeTether, 110, 18, lTet);
    int effDrf  = GetEffectiveVal(sp.tapeDrift, trk.tapeDrift, 134, 18, lDrf);
    int effDrt  = GetEffectiveVal(sp.tapeDriftRate, trk.tapeDriftRate, 158, 18, lDrt);

    DrawEncoder("MEM", effMem, 0, 99, 14, 18, 0, 1, lMem);
    DrawEncoder("HDS", effHds, 1, 4, 38, 18, 1, 1, lHds);
    DrawEncoder("SPR", effSpr, 0, 99, 62, 18, 2, 1, lSpr);
    DrawEncoder("SPD", effSpd, 0, 99, 86, 18, 3, 1, lSpd);
    DrawEncoder("TET", effTet, 0, 99, 110, 18, 4, 1, lTet);
    DrawEncoder("DRF", effDrf, 0, 99, 134, 18, 5, 1, lDrf);
    DrawEncoder("DRT", effDrt, 0, 99, 158, 18, 6, 1, lDrt);

    // Row 2 (Indexed Row 3) Encoders (Columns 0 to 6)
    bool lFb = false, lFsp = false, lFsc = false, lFrz = false, lSmr = false, lSms = false, lMix = false;
    int effFb   = GetEffectiveVal(sp.tapeFeedback, trk.tapeFeedback, 14, 45, lFb);
    int effFsp  = GetEffectiveVal(sp.tapeFbSpread, trk.tapeFbSpread, 38, 45, lFsp);
    int effFsc  = GetEffectiveVal(sp.tapeFbSource, trk.tapeFbSource, 62, 45, lFsc);
    int effFrz  = GetEffectiveVal(sp.tapeFreeze, trk.tapeFreeze, 86, 45, lFrz);
    int effSmr  = GetEffectiveVal(sp.tapeSmearRate, trk.tapeSmearRate, 110, 45, lSmr);
    int effSms  = GetEffectiveVal(sp.tapeSmearSize, trk.tapeSmearSize, 134, 45, lSms);
    int effMix  = GetEffectiveVal(sp.tapeMix, trk.tapeMix, 158, 45, lMix);

    DrawEncoder("FDB", effFb, 0, 99, 14, 45, 0, 3, lFb);
    DrawEncoder("FSP", effFsp, 0, 99, 38, 45, 1, 3, lFsp);
    DrawEncoder("FSC", effFsc, 0, 99, 62, 45, 2, 3, lFsc);
    DrawEncoder("FRZ", effFrz, 0, 99, 86, 45, 3, 3, lFrz);
    DrawEncoder("SMR", effSmr, 0, 99, 110, 45, 4, 3, lSmr);
    DrawEncoder("SMS", effSms, 0, 99, 134, 45, 5, 3, lSms);
    DrawEncoder("MIX", effMix, 0, 99, 158, 45, 6, 3, lMix);
    }

    // 3. Draw Right-Hand Side FX Sends Panel (x = 174 to 255)
    DrawVDivider(174);

    // Columns are mapped to 7 (Left FX column) and 8 (Right FX column) on Page 4
    bool revSelected = (state.synthGridRow == 1 && state.synthGridCol == 7);
    bool delSelected = (state.synthGridRow == 1 && state.synthGridCol == 8);
    bool satSelected = (state.synthGridRow == 3 && state.synthGridCol == 7);
    bool panSelected = (state.synthGridRow == 3 && state.synthGridCol == 8);

    bool lRev = false, lDel = false, lSat = false, lPan = false;
    int effRev = GetEffectiveVal(sp.reverbSend, trk.reverbSend, 176, 10, lRev);
    int effDel = GetEffectiveVal(sp.delaySend, trk.delaySend, 216, 10, lDel);
    int effSat = GetEffectiveVal(sp.saturationSend, trk.saturationSend, 176, 33, lSat);
    int effPan = GetEffectiveVal(sp.autoPanSend, trk.autoPanSend, 216, 33, lPan);

    // Render static and animated structures. Only the focused send moves.
    if (revSelected) DrawPixelRectLines(176, 10, 38, 17, UI_ACTIVE);
    DrawWavesIcon(176 + 9, 10 + 3, effRev, UI_VALUE, revSelected);

    if (delSelected) DrawPixelRectLines(216, 10, 38, 17, UI_ACTIVE);
    DrawRainIcon(216 + 9, 10 + 3, effDel, UI_VALUE, delSelected);

    if (satSelected) DrawPixelRectLines(176, 33, 38, 17, UI_ACTIVE);
    DrawSunIcon(176 + 9, 33 + 3, effSat, UI_VALUE, satSelected);

    if (panSelected) DrawPixelRectLines(216, 33, 38, 17, UI_ACTIVE);
    DrawTornadoIcon(216 + 9, 33 + 3, effPan, UI_VALUE, panSelected);

    Draw5x5String("FX SENDS", 191, 55, UI_LABEL);
}
// The sample browser has its own compact header so the search remains visible
// while three results stay on screen. All coordinates are OLED pixels.
static void DrawSampleBrowser(const UIState& state, int mx, int my, int mw) {
    Draw5x5String("SAMPLES", mx + 7, my + 4, UI_VALUE);
    const int queryX = mx + 81;
    const int queryY = my + 4;
    constexpr int visibleChars = 16;
    const int length = static_cast<int>(g_sampleSearchQuery.size());
    const int cursor = std::clamp(g_sampleSearchCursor, 0, length);

    if (!g_sampleSearchEditing && g_sampleSearchQuery.empty()) {
        Draw3x5String("RIGHT:SEARCH", mx + 66, queryY, UI_LABEL);
    } else {
        Draw3x5String("FIND:", mx + 60, queryY, UI_LABEL);
        const int focus = g_sampleSearchEditing ? cursor : length;
        const int first = std::max(0, focus - (visibleChars - 1));
        for (int i = 0; i < visibleChars && first + i < length; ++i) {
            const int x = queryX + i * 4;
            const bool selected = g_sampleSearchEditing && first + i == cursor;
            if (selected) DrawRectangle(x - 1, queryY - 1, 4, 7, UI_ACTIVE);
            Draw3x5Char(g_sampleSearchQuery[first + i], x, queryY, selected ? UI_BG : UI_VALUE);
        }
        // At the insertion point there is no character to invert; show a caret.
        if (g_sampleSearchEditing && cursor == length) {
            const int x = queryX + (cursor - first) * 4;
            DrawPixelLine(x, queryY + 5, x + 2, queryY + 5, UI_ACTIVE);
        }
        if (!g_sampleSearchEditing) Draw3x5String(">", mx + mw - 10, queryY, UI_LABEL);
    }
    DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);

    const auto& files = g_fileList;
    if (files.empty()) {
        Draw3x5String(g_sampleSearchQuery.empty() ? "NO FILES FOUND" : "NO MATCHES",
                       mx + 38, my + 22, UI_LABEL);
        return;
    }

    const int selectedIndex = std::clamp(state.fileBrowserCursor, 0, static_cast<int>(files.size()) - 1);
    const int maxStart = std::max(0, static_cast<int>(files.size()) - 3);
    const int first = std::min(std::max(0, selectedIndex - 2), maxStart);
    const int count = std::min(3, static_cast<int>(files.size()));
    for (int i = 0; i < count; ++i) {
        const int index = first + i;
        const int y = my + 15 + i * 10;
        const bool selected = index == selectedIndex;
        if (selected) DrawRectangle(mx + 4, y - 1, mw - 8, 8,
                                    g_sampleSearchEditing ? UI_CHROME : UI_VALUE);
        if (selected) Draw3x5String(">", mx + 8, y, UI_BG);

        // Leave room for the scrollbar and keep both folder and filename
        // recognizable when a deeply nested sample path is long.
        std::string display = files[index];
        if (display.size() > 30)
            display = display.substr(0, 10) + "..." + display.substr(display.size() - 17);
        Draw3x5String(display.c_str(), mx + 16, y, selected ? UI_BG : UI_VALUE);
    }
    if (files.size() > 3) {
        const int x = mx + mw - 7;
        const int y = my + 14;
        constexpr int height = 26;
        const int handle = std::max(4, static_cast<int>(height * 3.0f / files.size()));
        const int offset = static_cast<int>((height - handle) * selectedIndex / (files.size() - 1));
        DrawPixelLine(x, y, x, y + height, UI_CHROME);
        DrawRectangle(x - 1, y + offset, 3, handle, UI_VALUE);
    }
}

        // Modal 4-state System Menu (0=Main, 1=Browser, 2=Save Slot Select, 3=Typing)
        void DrawSystemMenu(const UIState& state) {
            int mx = 48, my = 8, mw = 160, mh = 48;

            // Draw high-contrast black backplane
            DrawRectangle(mx, my, mw, mh, UI_BG);
            DrawPixelRectLines(mx, my, mw, mh, UI_VALUE);

            if (state.systemMenuState == 0) {
                // ==========================================
                // SUBMENU 0: MAIN SYSTEM DIRECTORY LIST
                // ==========================================
                Draw5x5String("SYSTEM MENU", mx + 48, my + 4, UI_LABEL);
                DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);

                const char* menuItems[] = {
                    "SAVE PROJECT",
                    "LOAD PROJECT",
                    "SAVE ACTIVE PATTERN",
                    "LOAD ACTIVE PATTERN",
                    "SAVE ACTIVE SOUND",
                    "LOAD ACTIVE SOUND",
                    "IMPORT SAMPLE TO POOL",
                    "MIDI / DIAGNOSTICS"
                };

                int startIdx = 0;
                if (state.systemMenuCursor >= 3) {
                    startIdx = state.systemMenuCursor - 2;
                }
                if (startIdx > 5) startIdx = 5;

                for (int i = 0; i < 3; ++i) {
                    int itemIdx = startIdx + i;
                    int yPos = my + 15 + i * 10;
                    
                    bool selected = (state.systemMenuCursor == itemIdx);
                    if (selected) {
                        DrawRectangle(mx + 4, yPos - 1, mw - 8, 8, UI_ACTIVE);
                        Draw3x5String("> ", mx + 8, yPos, UI_BG);
                        Draw3x5String(menuItems[itemIdx], mx + 16, yPos, UI_BG);
                    } else {
                        Draw3x5String(menuItems[itemIdx], mx + 16, yPos, UI_VALUE);
                    }
                }
            }
            else if (state.systemMenuState == 1) {
                if (state.systemMenuCursor == 6) {
                    DrawSampleBrowser(state, mx, my, mw);
                } else {
                // ==========================================
                // SUBMENU 1: FILE BROWSER (Loading named files)
                // ==========================================
                std::string dirTitle = "SELECT FILE";
                if (state.systemMenuCursor == 1)      dirTitle = "LOAD PROJECT";
                else if (state.systemMenuCursor == 3) dirTitle = "LOAD PATTERN";
                else if (state.systemMenuCursor == 5) dirTitle = "LOAD PRESET";
                else if (state.systemMenuCursor == 6) dirTitle = "IMPORT SAMPLE";

                Draw5x5String(dirTitle.c_str(), mx + 10, my + 4, UI_VALUE);
                DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);

                // Use the list captured when the menu opened — do not rescan disk.
                const std::vector<std::string>& fileList = g_fileList;

                if (fileList.empty()) {
                    Draw3x5String("NO FILES FOUND", mx + 38, my + 22, UI_LABEL);
                } else {
                    int startIdx = 0;
                    if (state.fileBrowserCursor >= 3) {
                        startIdx = state.fileBrowserCursor - 2;
                    }
                    int maxStart = (int)fileList.size() - 3;
                    if (maxStart < 0) maxStart = 0;
                    if (startIdx > maxStart) startIdx = maxStart;

                    int drawCount = std::min((int)fileList.size(), 3);
                    for (int i = 0; i < drawCount; ++i) {
                        int itemIdx = startIdx + i;
                        int yPos = my + 15 + i * 10;
                        
                        bool selected = (state.fileBrowserCursor == itemIdx);
                        if (selected) {
                            DrawRectangle(mx + 4, yPos - 1, mw - 8, 8, UI_VALUE);
                            std::string rawName = fileList[itemIdx];
                            std::string cleanName = rawName;
                            if (rawName.rfind("slot_", 0) == 0) {
                                size_t firstUnderscore = rawName.find('_');
                                size_t secondUnderscore = rawName.find('_', firstUnderscore + 1);
                                if (secondUnderscore != std::string::npos) {
                                    std::string slotNumStr = rawName.substr(firstUnderscore + 1, secondUnderscore - firstUnderscore - 1);
                                    int slotNum = std::stoi(slotNumStr);
                                    std::string customName = rawName.substr(secondUnderscore + 1);
                                    
                                    char slotBuf[32];
                                    snprintf(slotBuf, sizeof(slotBuf), "%02d SLOT (%s)", slotNum, customName.c_str());
                                    cleanName = slotBuf;
                                    // Render Visual Scrollbar on Right Margin
                                                        if (fileList.size() > 3) {
                                                            int sbX = mx + mw - 7;
                                                            int sbY = my + 14;
                                                            int sbH = 26; // Height of scrollbar track area

                                                            // Draw background track
                                                            DrawPixelLine(sbX, sbY, sbX, sbY + sbH, UI_CHROME);

                                                            // Calculate indicator handle height and position dynamically
                                                            float percentWindow = 3.0f / (float)fileList.size();
                                                            int handleH = (int)(sbH * percentWindow);
                                                            if (handleH < 4) handleH = 4; // Minimum handle size

                                                            float percentScroll = (float)state.fileBrowserCursor / (float)(fileList.size() - 1);
                                                            int handleY = sbY + (int)(percentScroll * (sbH - handleH));

                                                            // Draw sliding handle block
                                                            DrawRectangle(sbX - 1, handleY, 3, handleH, UI_VALUE);
                                                        }
                                }
                            }

                            Draw3x5String("> ", mx + 8, yPos, UI_BG);
                            Draw3x5String(cleanName.c_str(), mx + 16, yPos, UI_BG);
                        } else {
                            std::string rawName = fileList[itemIdx];
                            std::string cleanName = rawName;
                            if (rawName.rfind("slot_", 0) == 0) {
                                size_t firstUnderscore = rawName.find('_');
                                size_t secondUnderscore = rawName.find('_', firstUnderscore + 1);
                                if (secondUnderscore != std::string::npos) {
                                    std::string slotNumStr = rawName.substr(firstUnderscore + 1, secondUnderscore - firstUnderscore - 1);
                                    int slotNum = std::stoi(slotNumStr);
                                    std::string customName = rawName.substr(secondUnderscore + 1);
                                    
                                    char slotBuf[32];
                                    snprintf(slotBuf, sizeof(slotBuf), "%02d SLOT (%s)", slotNum, customName.c_str());
                                    cleanName = slotBuf;
                                }
                            }
                            Draw3x5String(cleanName.c_str(), mx + 16, yPos, UI_VALUE);
                        }
                    }
                }
                }
            }
            else if (state.systemMenuState == 2) {
                // ==========================================
                // SUBMENU 2: SAVE/POOL SLOT SELECTOR
                // ==========================================
                std::string dirTitle = "SELECT SLOT";
                if (state.systemMenuCursor == 0)      dirTitle = "SAVE PROJECT";
                else if (state.systemMenuCursor == 2) dirTitle = "SAVE PATTERN";
                else if (state.systemMenuCursor == 4) dirTitle = "SAVE PRESET";
                else if (state.systemMenuCursor == 6) dirTitle = "SELECT POOL SLOT";

                Draw5x5String(dirTitle.c_str(), mx + 10, my + 4, UI_VALUE);
                DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);

                // Fetch slot limit parameters based on context
                int maxSlots = (state.systemMenuCursor == 0) ? 16 : ((state.systemMenuCursor == 2) ? 128 : 1024);
                if (state.systemMenuCursor == 6) maxSlots = 16; // 16 sample pool slots

                std::string targetDir = (state.systemMenuCursor == 0) ? "projects" : ((state.systemMenuCursor == 2) ? "patterns" : "presets");
                std::string targetExt = (state.systemMenuCursor == 0) ? ".prj" : ((state.systemMenuCursor == 2) ? ".pat" : ".snd");

                int startIdx = 0;
                if (state.fileBrowserCursor >= 3) {
                    startIdx = state.fileBrowserCursor - 2;
                }
                int maxStart = maxSlots - 3;
                if (startIdx > maxStart) startIdx = maxStart;

                for (int i = 0; i < 3; ++i) {
                    int slotIdx = startIdx + i;
                    int yPos = my + 15 + i * 10;
                    
                    bool selected = (state.fileBrowserCursor == slotIdx);
                    
                    char slotBuf[64];
                    if (state.systemMenuCursor == 6) {
                        // Display our live Sample Pool slot name in RAM [2]
                        snprintf(slotBuf, sizeof(slotBuf), "%02d POOL (%s)", slotIdx + 1, g_samplePool[slotIdx].name.c_str());
                    } else {
                        std::string customName = GetSlotName(targetDir, slotIdx + 1, targetExt);
                        snprintf(slotBuf, sizeof(slotBuf), "%02d SLOT (%s)", slotIdx + 1, customName.c_str());
                    }

                    if (selected) {
                        DrawRectangle(mx + 4, yPos - 1, mw - 8, 8, UI_ACTIVE);
                        Draw3x5String("> ", mx + 8, yPos, UI_BG);
                        Draw3x5String(slotBuf, mx + 16, yPos, UI_BG);
                    } else {
                        Draw3x5String(slotBuf, mx + 16, yPos, UI_VALUE);
                    }
                }
            }
            else if (state.systemMenuState == 3) {
                // ==========================================
                // SUBMENU 3: TEXT TYPING (Entering File Name)
                // ==========================================
                std::string dirTitle = "ENTER NAME";
                if (state.systemMenuCursor == 0)      dirTitle = "SAVE PROJECT";
                else if (state.systemMenuCursor == 2) dirTitle = "SAVE PATTERN";
                else if (state.systemMenuCursor == 4) dirTitle = "SAVE PRESET";

                Draw5x5String(dirTitle.c_str(), mx + 10, my + 4, UI_VALUE);
                DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);

                char slotLabel[64];
                snprintf(slotLabel, sizeof(slotLabel), "SLOT %02d NAME:", state.fileBrowserCursor + 1);
                Draw3x5String(slotLabel, mx + 10, my + 18, UI_VALUE);

                // Render input text field box
                int fieldX = mx + 10, fieldY = my + 26, fieldW = mw - 20, fieldH = 10;
                DrawPixelRectLines(fieldX, fieldY, fieldW, fieldH, UI_VALUE);
                
                // Draw typed string (Uppercase alphabet is fully supported in 3x5 font now)
                                Draw3x5String(state.typingBuffer, fieldX + 4, fieldY + 3, UI_VALUE);

                                // Draw high-visibility underline cursor under the active editing character slot
                                if (state.blinkOn) {
                                    int cursorOffset = fieldX + 4 + (state.typingCursor * 4);
                                    // Draw a 3-pixel wide line directly under the active slot inside the field box
                                    DrawPixelLine(cursorOffset, fieldY + 8, cursorOffset + 2, fieldY + 8, UI_VALUE);
                                }
            }

            // Render interactive bottom toast confirmation message
            if (state.menuFeedback != nullptr && strlen(state.menuFeedback) > 0) {
                int textWidth = (int)(strlen(state.menuFeedback) * 4) - 1;
                DrawRectangle(mx + 4, my + mh - 9, mw - 8, 8, UI_BG); // Masking band
                Draw3x5String(state.menuFeedback, mx + (mw / 2) - (textWidth / 2), my + mh - 8, UI_VALUE);
            }
        }
int BuildVoiceDestinations(const Track& target, int* out, int capacity) {
    int count = 0;
    auto add = [&](int id) { if (count < capacity) out[count++] = id; };
    add(DEST_CUTOFF); add(DEST_RESONANCE); add(DEST_VOLUME);
    if (target.engineType != ENGINE_USB) {
        add(DEST_PITCH); add(DEST_DECAY);
        if (target.engineType == ENGINE_SAMPLER) {
            add(DEST_FINE2); add(DEST_SAMP_START); add(DEST_SAMP_POS);
            if (target.algorithm == ALGO_GRANULAR) {
                add(DEST_GRAN_SIZE); add(DEST_GRAN_DENS); add(DEST_GRAN_SCAT);
            }
        } else if (TrackIsFMPlus(target)) {
            for (int id=DEST_FMPLUS_1; id<=DEST_FMPLUS_8; ++id) add(id);
        } else {
            add(DEST_MORPH1); add(DEST_MORPH2); add(DEST_VOLUME2);
            if (!TrackIsComb(target)) { add(DEST_FINE1); add(DEST_FINE2); }
            add(DEST_ENGINE_SHAPE);
            if (!TrackIsComb(target)) add(DEST_ENGINE_MOTION);
        }
    }
    if (target.trackFxType == TRACK_FX_TAPE)
        for (int id = DEST_TAPE_MEM; id <= DEST_TAPE_MIX; ++id) add(id);
    else if (target.trackFxType == TRACK_FX_COMB)
        for (int id = DEST_COMB_TUNE; id <= DEST_COMB_MIX; ++id) add(id);
    else if (target.trackFxType == TRACK_FX_FORMANT)
        for (int id = DEST_FORM_VOWEL; id <= DEST_FORM_MIX; ++id) add(id);
    else if (target.trackFxType == TRACK_FX_REVERB)
        for (int id = DEST_VERB_SIZE; id <= DEST_VERB_MIX; ++id) add(id);
    return count;
}

bool VoiceDestinationAvailable(const Track& target, int destination) {
    int ids[32];
    const int count = BuildVoiceDestinations(target, ids, 32);
    return std::find(ids, ids + count, destination) != ids + count;
}

const char* VoiceDestinationLabel(const Track& target, int destination) {
    if (destination >= DEST_FMPLUS_1 && destination <= DEST_FMPLUS_8 && TrackIsFMPlus(target))
        return FMPlusControlName(FMPlusIndex(target.algorithm), destination - DEST_FMPLUS_1);
    switch (destination) {
    case DEST_CUTOFF: return "CUTOFF";
    case DEST_RESONANCE: return "RES";
    case DEST_VOLUME: return target.engineType == ENGINE_USB ? "USB VOL" :
        TrackIsComb(target) ? "EXCITE" :
        (target.engineType == ENGINE_SYNTH && target.algorithm == ALGO_CARRIER_MOD) ? "C.LEV" :
        TrackIsPerc(target) ? "B.LEV" : "LEVEL";
    case DEST_PITCH: return "PITCH";
    case DEST_DECAY: return "DECAY";
    case DEST_MORPH1:
        if (target.engineType == ENGINE_SAMPLER) return "POS"; // legacy alias
        if (TrackIsPrism(target)) return "SCAN";
        if (TrackIsLatex(target)) return "GRIP";
        if (TrackIsRung(target)) return "EDGE";
        if (TrackIsComb(target)) return "TONE";
        if (target.algorithm == ALGO_CARRIER_MOD) return "C.WAVE";
        return TrackIsPerc(target) ? "BODY" : "WAVE A";
    case DEST_MORPH2:
        if (TrackIsPrism(target)) return "BANK";
        if (TrackIsLatex(target)) return "SURF";
        if (TrackIsRung(target)) return "MEM";
        if (TrackIsComb(target)) return "LPF";
        if (target.algorithm == ALGO_CARRIER_MOD) return "M.WAVE";
        return TrackIsPerc(target) ? "STRIKE" : "WAVE B";
    case DEST_VOLUME2:
        if (TrackIsPrism(target)) return "SUB";
        if (TrackIsLatex(target)) return "PUSH";
        if (TrackIsRung(target)) return "LOG";
        if (TrackIsComb(target)) return "DPT";
        if (TrackIsPerc(target)) return "MIX";
        return target.algorithm == ALGO_CARRIER_MOD ? "INDEX" : "VOL B";
    case DEST_FINE1: return TrackIsRung(target) ? "FINE" : "FINE A";
    case DEST_FINE2:
        if (target.engineType == ENGINE_SAMPLER) return "FINE";
        if (TrackIsPrism(target)) return "GRIT";
        if (TrackIsLatex(target)) return "POS";
        if (TrackIsRung(target)) return "CLK FIN";
        return TrackIsPerc(target) ? "STR FIN" : "FINE B";
    case DEST_SAMP_START: return "START";
    case DEST_SAMP_POS: return "POS";
    case DEST_GRAN_SIZE: return "G.SIZE";
    case DEST_GRAN_DENS: return "G.DENS";
    case DEST_GRAN_SCAT: return "G.SCAT";
    case DEST_TAPE_MEM: return "T.MEM";
    case DEST_TAPE_HDS: return "T.HDS";
    case DEST_TAPE_SPR: return "T.SPR";
    case DEST_TAPE_SPD: return "T.SPD";
    case DEST_TAPE_TET: return "T.TET";
    case DEST_TAPE_DRF: return "T.DRF";
    case DEST_TAPE_DRT: return "T.DRT";
    case DEST_TAPE_FDB: return "T.FDB";
    case DEST_TAPE_FSP: return "T.FSP";
    case DEST_TAPE_FSC: return "T.FSC";
    case DEST_TAPE_FRZ: return "T.FRZ";
    case DEST_TAPE_SMR: return "T.SMR";
    case DEST_TAPE_SMS: return "T.SMS";
    case DEST_TAPE_MIX: return "T.MIX";
    case DEST_COMB_TUNE: return "C.TUN";
    case DEST_COMB_FDBK: return "C.FDB";
    case DEST_COMB_DAMP: return "C.DMP";
    case DEST_COMB_DRIVE: return "C.DRV";
    case DEST_COMB_MIX: return "C.MIX";
    case DEST_FORM_VOWEL: return "F.VOW";
    case DEST_FORM_SHIFT: return "F.SHFT";
    case DEST_FORM_RESO: return "F.RES";
    case DEST_FORM_DRIVE: return "F.DRV";
    case DEST_FORM_MIX: return "F.MIX";
    case DEST_VERB_SIZE: return "V.SIZE";
    case DEST_VERB_DECAY: return "V.DEC";
    case DEST_VERB_DAMP: return "V.DAMP";
    case DEST_VERB_DIFFUSE: return "V.DIFF";
    case DEST_VERB_MIX: return "V.MIX";
    case DEST_ENGINE_SHAPE:
        if (TrackIsRung(target)) return "RUNG";
        if (TrackIsPrism(target)) return "WARP";
        if (TrackIsLatex(target)) return "TENS";
        return target.engineType == ENGINE_SYNTH && target.algorithm == ALGO_PARALLEL ? "ANLG" : "FB";
    case DEST_ENGINE_MOTION:
        if (TrackIsRung(target)) return "CLK";
        if (TrackIsPrism(target)) return "TRVL";
        if (TrackIsLatex(target)) return "SPD";
        return target.engineType == ENGINE_SYNTH && target.algorithm == ALGO_PARALLEL ? "OSC B" :
               target.engineType == ENGINE_SYNTH ? "RATIO" : "MOTION";
    default: return "UNKNOWN";
    }
}

// Modal Modulation Matrix Popup Menu Renderer (Fits comfortably within 256x64 canvas)
void DrawModulationPopup(const UIState& state) {
    int mx = 20, my = 5, mw = 216, mh = 54;

    // Draw high-contrast black backplane and white borders
    DrawRectangle(mx, my, mw, mh, UI_BG);
    DrawPixelRectLines(mx, my, mw, mh, UI_VALUE);

    // Title Header
    char titleBuf[64];
    snprintf(titleBuf, sizeof(titleBuf), "LFO %d ROUTING", lfoPopupLfoIdx + 1);
    Draw5x5String(titleBuf, mx + 10, my + 4, UI_VALUE);
    const char* fieldNames[4] = {"TYPE", "TRACK", "PARAM", "DEPTH"};
    char focusBuf[32];
    snprintf(focusBuf, sizeof(focusBuf), "SLOT %d/3 %s %d/4",
             lfoPopupSlot + 1, fieldNames[std::clamp(lfoPopupField, 0, 3)], lfoPopupField + 1);
    Draw3x5String(focusBuf, mx + 103, my + 4, UI_LABEL);
    DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);

    const Track& trk = tracks[state.selectedTrack];

    for (int i = 0; i < 3; ++i) {
        // Read active slot routing properties
        const ModSlot& m = (lfoPopupLfoIdx == 0) ? trk.lfo1Slots[i] : trk.lfo2Slots[i];
        int yPos = my + 15 + i * 11;

        bool isRowFocused = (lfoPopupSlot == i);
        if (isRowFocused) DrawPixelRectLines(mx + 4, yPos - 2, mw - 8, 9, UI_CHROME);

        // Display Index Number
        char numBuf[16];
        snprintf(numBuf, sizeof(numBuf), "%d.", i + 1);
        Draw3x5String(numBuf, mx + 8, yPos, UI_VALUE);

        // --- FIELD 0: TARGET DESTINATION TYPE ---
        std::string typeStr = "OFF  ";
        if (m.destType == 1)      typeStr = "VOICE";
        else if (m.destType == 2) typeStr = "G.FX ";

        bool f0Selected = (isRowFocused && lfoPopupField == 0);
        DrawSelectableLabel3x5(typeStr.c_str(), mx + 21, yPos, f0Selected, UI_VALUE);

        // --- FIELD 1: TARGET TRACK INDEX ---
        std::string trkStr = " -   ";
        if (m.destType == 1) {
            trkStr = "TRK" + std::to_string(m.destTrack + 1);
        }

        bool f1Selected = (isRowFocused && lfoPopupField == 1);
        if (m.destType == 1) {
            DrawSelectableLabel3x5(trkStr.c_str(), mx + 49, yPos, f1Selected, UI_VALUE);
        } else {
            Draw3x5String(" - ", mx + 49, yPos, UI_CHROME);
        }

        // --- FIELD 2: DESTINATION PARAMETER ---
        const Track& target = tracks[std::clamp(m.destTrack, 0, 7)];
        const bool savedOther = m.destType == 1 &&
            !VoiceDestinationAvailable(target, m.destParam);
        const char* paramLabel = m.destType == 1 ? VoiceDestinationLabel(target, m.destParam)
            : m.destParam == DEST_REV_MIX ? "REV.MIX"
            : m.destParam == DEST_DEL_MIX ? "DEL.MIX"
            : m.destParam == DEST_SAT_MIX ? "SAT.MIX"
            : m.destParam == DEST_PAN_MIX ? "PAN.MIX" : "UNKNOWN";
        std::string paramStr = paramLabel;
        bool f2Selected = (isRowFocused && lfoPopupField == 2);
        if (m.destType != 0) {
            DrawSelectableLabel3x5(paramStr.c_str(), mx + 77, yPos, f2Selected, UI_VALUE);
            if (savedOther) Draw3x5String("SAVED", mx + 155, yPos, UI_LABEL);
        } else {
            Draw3x5String(" - ", mx + 77, yPos, UI_CHROME);
        }

        // --- FIELD 3: BIPOLAR MODULATION DEPTH ---
        char depthBuf[16];
        if (m.destType != 0) {
            snprintf(depthBuf, sizeof(depthBuf), "%s%d", (m.depth > 0 ? "+" : ""), m.depth);
        } else {
            snprintf(depthBuf, sizeof(depthBuf), " 0");
        }

        bool f3Selected = (isRowFocused && lfoPopupField == 3);
        if (m.destType != 0) {
            DrawSelectableLabel3x5(depthBuf, mx + 117, yPos, f3Selected, UI_VALUE);
        } else {
            Draw3x5String(" - ", mx + 117, yPos, UI_CHROME);
        }
    }
    DrawPixelLine(mx + 4, my + 45, mx + mw - 5, my + 45, UI_CHROME);
    const ModSlot& focus = lfoPopupLfoIdx == 0 ? trk.lfo1Slots[lfoPopupSlot] : trk.lfo2Slots[lfoPopupSlot];
    if (focus.destType == 1) {
        const Track& target = tracks[std::clamp(focus.destTrack, 0, 7)];
        const char* engine = target.engineType == ENGINE_USB ? "USB" :
            LogicalEngineName(LogicalEngineFrom(target.engineType, target.algorithm));
        const char* insert = target.trackFxType == TRACK_FX_TAPE ? "TAPE" :
            target.trackFxType == TRACK_FX_COMB ? "COMB" :
            target.trackFxType == TRACK_FX_FORMANT ? "FORM" :
            target.trackFxType == TRACK_FX_REVERB ? "VERB" : "NONE";
        char context[48];
        snprintf(context, sizeof(context), "T%d %s + %s", focus.destTrack + 1, engine, insert);
        Draw3x5String(context, mx + 8, my + 48, UI_LABEL);
        int ids[32];
        const int count = BuildVoiceDestinations(target, ids, 32);
        const int* found = std::find(ids, ids + count, focus.destParam);
        char position[24];
        if (found == ids + count) snprintf(position, sizeof(position), "SAVED ROUTE");
        else snprintf(position, sizeof(position), "DEST %02d/%02d", int(found - ids) + 1, count);
        Draw3x5String(position, mx + 147, my + 48, UI_VALUE);
    } else {
        Draw3x5String(focus.destType == 2 ? "GLOBAL FX ROUTE" : "ROUTE OFF", mx + 8, my + 48, UI_LABEL);
    }
}
void DrawEnginePopup(const UIState& state) {
    const int mx = 72, my = 1, mw = 112, mh = 62;
    DrawRectangle(mx, my, mw, mh, UI_BG);
    DrawPixelRectLines(mx, my, mw, mh, UI_VALUE);
    DrawSelectableLabel3x5("SOUND", mx + 12, my + 3, enginePopupTab == 0, UI_VALUE);
    Draw3x5String("< >", mx + 46, my + 3, UI_LABEL);
    DrawSelectableLabel3x5("FX", mx + 68, my + 3, enginePopupTab == 1, UI_VALUE);
    DrawPixelLine(mx + 4, my + 10, mx + mw - 5, my + 10, UI_VALUE);

    const Track& trk = tracks[state.selectedTrack];
    int current = (trk.engineType == ENGINE_USB)
        ? -1
        : LogicalEngineFrom(trk.engineType, trk.algorithm);

    if (enginePopupTab == 1) {
        const char* names[5] = {"NONE", "TAPE", "COMB", "FORMANT", "REVERB"};
        for (int i = 0; i < 5; ++i) {
            const int y = my + 15 + i * 9;
            const bool selected = fxPopupCursor == i;
            if (selected) DrawRectangle(mx + 4, y - 1, mw - 8, 8, UI_ACTIVE);
            const Color ink = selected ? UI_BG : UI_VALUE;
            Draw5x5String(names[i], mx + 22, y, ink);
            if (trk.trackFxType == i) Draw3x5String("*", mx + 9, y, ink);
        }
        return;
    }
    constexpr int visibleRows=7;
    const int first=std::max(0,enginePopupCursor-visibleRows+1);
    char count[12];snprintf(count,sizeof(count),"%d/%d",enginePopupCursor+1,LOGICAL_ENGINE_COUNT);
    Draw3x5String(count,mx+89,my+4,UI_LABEL);
    for (int row=0;row<visibleRows && first+row<LOGICAL_ENGINE_COUNT;++row) {
        const int i=first+row;
        int y = my + 13 + row * 7;
        bool selected = (enginePopupCursor == i);
        if (selected)
            DrawRectangle(mx + 4, y - 1, mw - 8, 7, UI_ACTIVE);
        const char* name = LogicalEngineName(i);
        Color col = selected ? UI_BG : UI_VALUE;
        Draw3x5String(name, mx + 14, y, col);
        if (i == current)
            Draw3x5String("*", mx + 6, y, selected ? UI_BG : UI_VALUE);
    }
}
void DrawDiagnosticsScreen(const UIState& state) {
    // Left column divider
    DrawVDivider(82);
    // Right column divider
    DrawVDivider(166);
    // Audio health column divider
    DrawVDivider(216);

    // --- COLUMN 1: SYSTEM HEALTH METRICS ---
    Draw5x5String("DIAGNOSTICS", 4, 1, UI_LABEL);
    
    char cpuBuf[32];
    snprintf(cpuBuf, sizeof(cpuBuf), "CPU: %4.1f%%", g_audioCpuLoad);
    Draw3x5String(cpuBuf, 4, 12, UI_VALUE);

    char splitBuf[32];
    snprintf(splitBuf, sizeof(splitBuf), "V:%02d I:%02d F:%02d",
             (int)g_audioCpuVoices, (int)g_audioCpuTape, (int)g_audioCpuFx);
    Draw3x5String(splitBuf, 4, 21, UI_VALUE);
    
    char fpsBuf[32];
    snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", GetFPS());
    Draw3x5String(fpsBuf, 4, 30, UI_VALUE);

    char grnBuf[32];
    {
        unsigned tickDrops = g_midiTickDrops.load(std::memory_order_relaxed);
        unsigned liveDrops = g_midiLiveDrops.load(std::memory_order_relaxed);
        if (tickDrops > 0 || liveDrops > 0) {
            snprintf(grnBuf, sizeof(grnBuf), "MD:%u/%u", tickDrops, liveDrops);
        } else {
            snprintf(grnBuf, sizeof(grnBuf), "GRN: %d/128", g_globalActiveGrains);
        }
    }
    Draw3x5String(grnBuf, 4, 39, UI_VALUE);

    char bpmBuf[32];
    snprintf(bpmBuf, sizeof(bpmBuf), "BPM:%3d", (int)state.tempo);
    Draw3x5String(bpmBuf, 4, 48, UI_VALUE);

    // Clock source next to BPM (toggle via KEY_UP / KEY_C on this screen)
    const bool extClk = g_useExternalMidiClock.load(std::memory_order_relaxed);
    Draw3x5String(extClk ? "CLK:EXT" : "CLK:INT", 48, 48, UI_VALUE);

    // Connected MIDI device display
        char midiBuf[64];
        if (g_midiManager && g_midiManager->isConnected()) {
            // Formatted with scroll arrows showing Left/Right actions are active
            snprintf(midiBuf, sizeof(midiBuf), "MIDI:<%s>", g_midiManager->getPortName().c_str());
        } else {
            snprintf(midiBuf, sizeof(midiBuf), "MIDI: OFFLINE");
        }
        Draw3x5String(midiBuf, 4, 57, UI_VALUE);
    // --- COLUMN 2: SYNTH VOICE GRID (8x4) ---
    Draw5x5String("SYN VOICES", 88, 1, UI_LABEL);
    for (int t = 0; t < 8; ++t) {
        int y = 11 + t * 6;
        char trkLbl[8];
        snprintf(trkLbl, sizeof(trkLbl), "T%d", t + 1);
        Draw3x5String(trkLbl, 88, y + 1, UI_VALUE);

        for (int v = 0; v < 4; ++v) {
            int x = 104 + v * 7;
            bool active = IsSynthVoiceActive(t, v);
            if (active) {
                DrawRectangle(x, y, 4, 5, UI_VALUE); // Filled block
            } else {
                DrawRectangleLines(x, y, 4, 5, UI_CHROME); // Hollow block
            }
        }
    }

    // --- COLUMN 3: SAMPLER VOICE GRID (8x4) ---
    Draw5x5String("SMP VOICES", 172, 1, UI_LABEL);
    for (int t = 0; t < 8; ++t) {
        int y = 11 + t * 6;
        char trkLbl[8];
        snprintf(trkLbl, sizeof(trkLbl), "T%d", t + 1);
        Draw3x5String(trkLbl, 172, y + 1, UI_VALUE);

        for (int v = 0; v < 4; ++v) {
            int x = 188 + v * 7;
            bool active = IsSamplerVoiceActive(t, v);
            if (active) {
                DrawRectangle(x, y, 4, 5, UI_VALUE); // Filled block
            } else {
                DrawRectangleLines(x, y, 4, 5, UI_CHROME); // Hollow block
            }
        }
    }

    // --- COLUMN 4: AUDIO HEALTH ---
    // Level trouble and CPU trouble sound alike through a speaker, so both are
    // shown together: if OUT is pinned and LIM is working, it is a gain problem,
    // and if PK runs past 100 with XR climbing, it is a CPU problem.
    Draw5x5String("AUDIO", 220, 1, UI_LABEL);

    char pkBuf[24];
    snprintf(pkBuf, sizeof(pkBuf), "PK %3d%%", (int)g_audioCpuPeak);
    Draw3x5String(pkBuf, 220, 12, g_audioCpuPeak >= 90.0f ? UI_ACTIVE : UI_VALUE);

    char xrBuf[24];
    snprintf(xrBuf, sizeof(xrBuf), "XR %u", g_audioDeadlineMisses);
    Draw3x5String(xrBuf, 220, 21, g_audioDeadlineMisses > 0 ? UI_ACTIVE : UI_CHROME);

    char outBuf[24];
    snprintf(outBuf, sizeof(outBuf), "OUT%4d", (int)(g_masterPeak * 100.0f));
    Draw3x5String(outBuf, 220, 30, g_masterPeak >= 0.99f ? UI_ACTIVE : UI_VALUE);

    char limBuf[24];
    snprintf(limBuf, sizeof(limBuf), "LIM%4d", (int)(g_limiterReduction * 100.0f));
    Draw3x5String(limBuf, 220, 39, g_limiterReduction > 0.01f ? UI_ACTIVE : UI_CHROME);

    char voxBuf[24];
    snprintf(voxBuf, sizeof(voxBuf), "VOX %2d", g_activeVoiceCount);
    Draw3x5String(voxBuf, 220, 48, UI_VALUE);

    // Horizontal bar for output level with the limiter threshold marked, so
    // the relationship between level and gain reduction is readable at a glance.
    int barX = 220, barY = 57, barW = 32, barH = 5;
    DrawPixelRectLines(barX, barY, barW, barH, UI_CHROME);
    int fill = (int)(std::min(g_masterPeak, 1.0f) * (barW - 2));
    if (fill > 0) DrawRectangle(barX + 1, barY + 1, fill, barH - 2, UI_VALUE);
    DrawPixelLine(barX + (int)(0.85f * (barW - 2)), barY, barX + (int)(0.85f * (barW - 2)), barY + barH - 1, UI_ACTIVE);
}
// --- STEP PROPERTIES EDITING POPUP BODY ---
static void DrawStepPopup(const UIState& state) {
    int mx = 38, my = 4, mw = 180, mh = 56;
    (void)mw;

    // Fetch the active step context safely relative to track and cursor position
    int activeTrackIdx = (state.currentScreen == SCREEN_SEQ_5_8) ? state.cursorTrack + 4 : state.cursorTrack;
    const Step& step = tracks[activeTrackIdx].steps[state.cursorStep];

    // Left and Right column boundary starting points
    int leftX = mx + 4, leftY = my + 15;
    int rightX = mx + 94, rightY = my + 15;

    // Draw central vertical dividing line separating parameters from chord / microtiming
    DrawPixelLine(mx + 92, my + 15, mx + 92, my + mh - 5, UI_VALUE);

    bool bodyFocused = (settingsHubOpen && settingsHubKind == 0 && settingsHubTab == 0 && settingsHubFocus == 1);

    // =========================================================================
    // I. ROW 0: RETRIG (8x2 Grid)
    // =========================================================================
    bool retrigSelected = (bodyFocused && stepPopupFocusX == 0 && stepPopupFocusY == 0);
    DrawSelectableLabel3x5("RETRIG", leftX + 3, leftY + 3, retrigSelected, UI_LABEL);

    // Draw 8x2 grid representing 16 subdivisions
    int rx = leftX + 36;
    int ry0 = leftY + 1;
    for (int p = 0; p < 16; ++p) {
        int col = p % 8;
        int row = p / 8;
        DrawPixelRectLines(rx + col * 6, ry0 + row * 6, 4, 4, UI_CHROME);
        if (p < step.retrigger) {
            DrawRectangle(rx + col * 6, ry0 + row * 6, 4, 4, UI_VALUE);
        }
    }

    // =========================================================================
    // II. ROW 1: CONDIT (8x2 Grid)
    // =========================================================================
    bool conditSelected = (bodyFocused && stepPopupFocusX == 0 && stepPopupFocusY == 1);
    DrawSelectableLabel3x5("CONDIT", leftX + 3, leftY + 16, conditSelected, UI_LABEL);

    // Draw 8x2 grid representing 16 custom loop bars
        int cx = leftX + 36;
        int cy0 = leftY + 14;

        // 1. Determine the selected cycle length from bits 8..15 of condMask
        int cycleLength = 1;
        for (int c = 0; c < 8; ++c) {
            if (step.condMask & (1 << (8 + c))) {
                cycleLength = c + 1;
                break;
            }
        }

        for (int b = 0; b < 16; ++b) {
            int col = b % 8;
            int row = b / 8;
            
            bool isActive = false;
            if (row == 0) {
                // Top Row: Individual loop triggers
                isActive = (step.condMask & (1 << b)) != 0;
            } else {
                // Bottom Row: Fill from the left up to the active cycle length
                isActive = (col < cycleLength);
            }

            bool isCursorOnBit = (conditSelected && stepPopupCondCol == b);

            DrawPixelRectLines(cx + col * 6, cy0 + row * 6, 4, 4, UI_CHROME);
            if (isActive) {
                DrawRectangle(cx + col * 6 + 1, cy0 + row * 6 + 1, 2, 2, UI_VALUE);
            }
            
            // Draw visual cursor indicator on active selected block
            if (isCursorOnBit && state.blinkOn) {
                DrawPixelRectLines(cx + col * 6 - 1, cy0 + row * 6 - 1, 6, 6, UI_ACTIVE);
            }
        }

    // =========================================================================
    // III. ROW 2: NT. LNGT (8x2 Grid)
    // =========================================================================
    bool lengthSelected = (bodyFocused && stepPopupFocusX == 0 && stepPopupFocusY == 2);
    DrawSelectableLabel3x5("LENGTH", leftX + 3, leftY + 29, lengthSelected, UI_LABEL);

    // Draw 8x2 grid representing 16 step length blocks
    int lx = leftX + 36;
    int ly0 = leftY + 27;
    if (step.noteLength == 0) {
        Draw3x5String("AUTO (0.85)", lx, ly0 + 4, UI_LABEL);
    } else {
        for (int p = 0; p < 16; ++p) {
            int col = p % 8;
            int row = p / 8;
            DrawPixelRectLines(lx + col * 6, ly0 + row * 6, 4, 4, UI_CHROME);
            if (p < step.noteLength) {
                DrawRectangle(lx + col * 6, ly0 + row * 6, 4, 4, UI_VALUE);
            }
        }
    }

    // =========================================================================
    // IV. RIGHT COLUMN: CHORD TYPE + MICROTIMING
    // =========================================================================
    bool chordSelected = (bodyFocused && stepPopupFocusX == 1 && stepPopupFocusY == 0);
    DrawSelectableLabel3x5("CHORD", rightX + 4, rightY + 3, chordSelected, UI_LABEL);

    // Legacy preset formulas keep their name until the first custom edit.
    // Custom chords (chordType 0) show four compact note slots with no gaps.
    int ct = std::clamp(step.chordType, 0, 6);
    if (ct >= 1 && ct <= 6) {
        const char* chordNames[] = { "NONE", "MAJOR", "MINOR", "SUS4", "DOM7", "MAJ7", "MIN7" };
        Draw3x5String(chordNames[ct], rightX + 36, rightY + 3, chordSelected ? UI_VALUE : UI_CHROME);
    } else {
        int slotX = rightX + 36;
        const int slotY = rightY + 3;
        for (int i = 0; i < 4; ++i) {
            int midi = (i == 0) ? step.note : step.chordNotes[i - 1];
            char buf[8];
            if (midi < 0) {
                snprintf(buf, sizeof(buf), "--");
            } else {
                std::string n = MidiToNote(midi);
                snprintf(buf, sizeof(buf), "%s", n.empty() ? "--" : n.c_str());
            }
            int w = MeasureText3x5(buf);
            bool sel = chordSelected && (stepPopupChordSlot == i);
            if (sel) {
                DrawRectangle(slotX - 1, slotY - 1, w + 2, 7, UI_ACTIVE);
                Draw3x5String(buf, slotX, slotY, UI_BG);
            } else {
                Draw3x5String(buf, slotX, slotY, chordSelected ? UI_VALUE : UI_CHROME);
            }
            slotX += w;
        }
    }

    bool mtSelected = (bodyFocused && stepPopupFocusX == 1 && stepPopupFocusY == 1);
    int mtY = rightY + 16;
    DrawSelectableLabel3x5("MT", rightX + 4, mtY, mtSelected, UI_LABEL);

    int mt = step.microtiming;
    char mtBuf[16];
    snprintf(mtBuf, sizeof(mtBuf), "%s%d", (mt > 0 ? "+" : ""), mt);
    Draw3x5String(mtBuf, rightX + 62, mtY, mtSelected ? UI_VALUE : UI_CHROME);

    int lineY = mtY + 12;
    int centerX = rightX + 43;
    int lineX0 = centerX - 30;
    int lineX1 = centerX + 30;
    DrawPixelLine(lineX0, lineY, lineX1, lineY, mtSelected ? UI_VALUE : UI_CHROME);
    DrawPixelLine(centerX, lineY - 2, centerX, lineY + 2, mtSelected ? UI_VALUE : UI_CHROME);
    int cursorX = centerX + mt * 5;
    DrawRectangle(cursorX - 2, lineY - 2, 5, 5, mtSelected ? UI_VALUE : UI_CHROME);
}
static void DrawPerformancePopup(const UIState& state) {
    (void)state;
    int mx = 38, my = 4, mw = 180, mh = 56;
    (void)mw;

    int leftX = mx + 4;
    int leftY = my + 14;

    // --- I. LEFT HALF: GLOBAL MASTER FILTER ---
    DrawFilterCurve(perfFilterCutoff, perfFilterResonance, perfFilterType, leftX, leftY, 78, 22, UI_VALUE);

    auto DrawFilterLabel = [&](const char* label, int lx, int ly, bool selected) {
        DrawSelectableLabel3x5(label, lx, ly, selected, UI_VALUE);
    };

    bool bodyFocused = (settingsHubOpen && settingsHubKind == 1 && settingsHubTab == 0 && settingsHubFocus == 1);
    bool focusCut = (bodyFocused && liveFxFocusCol == 0);
    bool focusRes = (bodyFocused && liveFxFocusCol == 1);
    bool focusTyp = (bodyFocused && liveFxFocusCol == 2);

    DrawFilterLabel("FRQ", leftX + 4, leftY + 25, focusCut);
    DrawFilterLabel("RES", leftX + 28, leftY + 25, focusRes);
    DrawFilterLabel("TYP", leftX + 52, leftY + 25, focusTyp);

    // Draw central vertical dividing line separating the filter from the stutter grid
    DrawPixelLine(mx + 86, my + 11, mx + 86, my + mh - 5, UI_VALUE);

    // --- II. RIGHT HALF: BEAT REPEAT / STUTTER ---
    int rightX = mx + 90;
    int rightY = my + 14;

    Draw3x5String("GLOBAL STUTTER", rightX + 6, rightY, UI_LABEL);

    // Rhythmic loop subdivisions (using your newly fixed '/' character!)
    const char* stutterDivisions[] = { "1/1", "1/2", "1/4", "1/8", "1/12", "1/16", "1/24", "1/32" };

    // Render 8 boxes representing the 8 physical stutter pads
    int gridBaseX = rightX + 4;
    int gridBaseY = rightY + 9;

    for (int i = 0; i < 8; ++i) {
        int col = i % 4;
        int row = i / 4;
        int bx = gridBaseX + col * 20;
        int by = gridBaseY + row * 12;

        bool padPressed = (activeStutterKey == i);

        // Draw individual pad borders
        DrawPixelRectLines(bx, by, 18, 10, UI_CHROME);

        if (padPressed) {
            // Fill pad fully in solid white when physically pressed
            DrawRectangle(bx + 1, by + 1, 16, 8, UI_ACTIVE);
            Draw3x5String(stutterDivisions[i], bx + 3, by + 3, UI_BG);
        } else {
            Draw3x5String(stutterDivisions[i], bx + 3, by + 3, UI_VALUE);
        }
    }
}

static void DrawSettingsHubChrome(int kind, int tab, bool tabsFocused) {
    int mx = 38, my = 4, mw = 180, mh = 56;
    (void)mh;
    (void)tabsFocused;

    DrawRectangle(mx, my, mw, mh, UI_BG);
    DrawPixelRectLines(mx, my, mw, mh, UI_VALUE);

    const char* labels[2];
    if (kind == 0) {
        labels[0] = "STEP";
        labels[1] = "TRK";
    } else {
        labels[0] = "LIVE";
        labels[1] = "ALGO";
    }

    int slotW = 36;
    int groupW = slotW * 2;
    int firstX = mx + (mw - groupW) / 2;
    int tabY = my + 2;

    for (int i = 0; i < 2; ++i) {
        int lx = firstX + i * slotW;
        int labelW = (int)strlen(labels[i]) * 4;
        bool selected = (tab == i);

        DrawSelectableLabel3x5(labels[i], lx, tabY + 1, selected, UI_VALUE);
    }

    DrawPixelLine(mx + 4, my + 11, mx + mw - 5, my + 11, UI_VALUE);
}

static void DrawAlgoTab() {
    int mx = 38, my = 4;
    bool bodyFocused = (settingsHubOpen && settingsHubKind == 1 && settingsHubTab == 1 && settingsHubFocus == 1);
    auto focused = [&](int row, int col) {
        return bodyFocused && algoRow == row && (row == 0 || algoCol == col);
    };
    // Both gridded rows sit on the same column pitch, so up and down always
    // lands on the cell directly above or below the one you were on.
    auto colX = [&](int col) { return mx + 8 + col * 30; };

    char buf[16];

    // --- Row 0: the macro, with the funnel as its intensity pictogram ---
    int row0Y = my + 15;
    bool macroSel = focused(0, 0);
    DrawSelectableLabel3x5("CHAOS", colX(0), row0Y, macroSel, UI_VALUE);

    int lineY = row0Y + 2;
    int lineX0 = colX(1) + 6;
    int lineX1 = colX(4);
    Color macroColor = macroSel ? UI_ACTIVE : UI_VALUE;
    DrawPixelLine(lineX0, lineY, lineX1, lineY, macroSel ? UI_VALUE : UI_CHROME);
    int cursorX = lineX0 + (std::clamp(g_chaos, 0, 99) * (lineX1 - lineX0)) / 99;
    DrawRectangle(cursorX - 1, lineY - 2, 3, 5, macroColor);

    snprintf(buf, sizeof(buf), "%2d", g_chaos);
    Draw3x5String(buf, colX(4) + 8, row0Y, macroColor);

    DrawTornadoIcon(mx + 158, my + 12, std::clamp(g_chaos, 0, 99), UI_VALUE, g_chaos > 0);

    // --- Row 1: the behaviour weights, label over value ---
    static const char* kWeightLabels[ALGO_COLS] = { "LIFT", "FILL", "SKIP", "RTRG", "TIME" };
    const int weightVals[ALGO_COLS] = { g_chaosLift, g_chaosFill, g_chaosSkip, g_chaosRatchet, g_chaosTime };

    for (int c = 0; c < ALGO_COLS; ++c) {
        bool sel = focused(1, c);
        DrawSelectableLabel3x5(kWeightLabels[c], colX(c), my + 26, sel, UI_LABEL);
        snprintf(buf, sizeof(buf), "%2d", weightVals[c]);
        Draw3x5String(buf, colX(c) + 4, my + 34, sel ? UI_ACTIVE : UI_VALUE);
    }

    // --- Row 2: phrase length, variation, transpose, and the two actions ---
    static const char* kUtilLabels[ALGO_COLS] = { "RPT", "SED", "TRP", "KEEP", "ORIG" };
    int row2Y = my + 46;

    for (int c = 0; c < ALGO_COLS; ++c) {
        bool sel = focused(2, c);
        DrawSelectableLabel3x5(kUtilLabels[c], colX(c), row2Y, sel, UI_LABEL);

        buf[0] = '\0';
        Color valColor = sel ? UI_ACTIVE : UI_VALUE;
        if (c == 0) {
            if (g_chaosRepeat <= 0) snprintf(buf, sizeof(buf), "--"); // never repeats
            else                    snprintf(buf, sizeof(buf), "%d", g_chaosRepeat);
        } else if (c == 1) {
            snprintf(buf, sizeof(buf), "%03u", g_chaosSeed % 1000u);
        } else if (c == 2) {
            snprintf(buf, sizeof(buf), "%+d", g_globalTranspose);
            if (!sel) valColor = (g_globalTranspose != 0) ? UI_ACTIVE : UI_CHROME;
        }
        if (buf[0] != '\0') Draw3x5String(buf, colX(c) + 14, row2Y, valColor);
    }
}

void DrawSettingsHub(const UIState& state) {
    DrawSettingsHubChrome(settingsHubKind, settingsHubTab, settingsHubFocus == 0);

    if (settingsHubKind == 0) {
        if (settingsHubTab == 0) DrawStepPopup(state);
        else                     DrawMicrotimingPopup(state);
    } else {
        if (settingsHubTab == 0) DrawPerformancePopup(state);
        else                     DrawAlgoTab();
    }
}
