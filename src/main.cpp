#include "raylib.h"
#include <string>
#include <vector>
#include <algorithm>
#include <iterator>
#include <cmath>
#include <cctype>
#include <cstring>
#include <utility>
#include "boot_animation.h"
#include "Common.hpp"
#include "Globals.hpp"
#include "Chaos.hpp"
#include "UI_Draw.hpp"
#include "UI_Screens.hpp"
#include "Audio_Engine.hpp"
#include "Midi_Manager.hpp"
#include "OledDriver.hpp"
#include <unistd.h>
#include <cstdio>


// Static safe character set for on-screen retro text scrolling
static const char kCharSet[] = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-";
constexpr int kCharSetSize = sizeof(kCharSet) - 1; // 39 characters

// =========================================================================
// FILE-SCOPE STATIC GLOBAL VARIABLES
// =========================================================================
static int cursorTrack = 0;
static int synthGridRow = 1;
static int synthGridCol = 0;
static int trackParamsGridCol = 0;
static int currentOctave = 4;
static int activeScreenRow = 0;
static Step copiedStep;
static bool hasCopiedStep = false;

// Identifies whichever control the cursor is currently sitting on. The edit
// readout compares this against the control that was edited, so stepping to
// another encoder drops the overlay on the next frame rather than letting it
// time out over the wrong parameter.
static int CurrentFocusId() {
    bool seq = (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8);
    if (seq) return (int)currentScreen * 100000 + cursorTrack * 1000 + cursorStep;
    return (int)currentScreen * 100000 + selectedTrack * 1000
         + synthGridRow * 100 + synthGridCol * 10 + trackParamsGridCol;
}

// Unified action key helper mapping Space and Enter/Return to a single key event
static inline bool IsActionKeyPressed() {
    return IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
}

static int8_t DefaultStepNote(int trackIdx) {
    return (int8_t)KeyRootMidiAtOctave(ResolveTrackKeyRoot(trackIdx), currentOctave);
}

// Keep the selected step and the sequencer page together across all screens.
// Key repeat remains in the caller; this performs just one navigation step.
static void MoveStepCursor(int direction) {
    cursorStep = (cursorStep + direction + 32) % 32;
    activePage = cursorStep / 16;
}

// One dispatch for Shift+Backspace, so the single-step and page operations
// cannot both run for the same press. The caller owns the keyboard modifiers.
static void ClearShiftBackspace(bool stepOnly) {
    Track& trk = tracks[selectedTrack];
    if (stepOnly) {
        trk.steps[cursorStep].params.reset();
        menuFeedback = "STEP LOCKS CLEARED";
        return;
    }
    const bool sequencer = currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8;
    const int start = activePage * 16;
    for (int s = start; s < start + 16; ++s) {
        Step& step = trk.steps[s];
        if (sequencer) {
            step.note = -1;
            step.velocity = 0;
            step.retrigger = 0;
            step.microtiming = 0;
            step.chordType = 0;
            for (auto& note : step.chordNotes) note = -1;
        }
        step.params.reset();
        if (sequencer) ChaosSyncSource(selectedTrack, s);
    }
    if (sequencer)
        menuFeedback = activePage == 0 ? "PAGE 1 TRIGS RESET" : "PAGE 2 TRIGS RESET";
    else
        menuFeedback = activePage == 0 ? "PAGE 1 PARAM LOCKS RESET" : "PAGE 2 PARAM LOCKS RESET";
}

static char g_keyFeedback[24];

static void NudgeKeySelection(int* lock, int* root, int dir) {
    int idx = (*lock == 0) ? 0 : (std::clamp(*root, 0, 11) + 1);
    idx += dir;
    if (idx < 0) idx = 12;
    if (idx > 12) idx = 0;
    if (idx == 0) {
        *lock = 0;
    } else {
        *lock = 1;
        *root = idx - 1;
    }
}

static void ApplyKeySnap(int trackIdx) {
    Track& trk = tracks[trackIdx];
    int lock = ResolveTrackKeyLock(trackIdx);
    if (lock == 0) {
        menuFeedback = "CHR NO SNAP";
        return;
    }
    int root = ResolveTrackKeyRoot(trackIdx);
    if (trk.keyScope == 0) {
        for (int t = 0; t < 8; ++t) {
            if (tracks[t].keyScope == 0) SnapTrackSequenceToKey(t);
        }
    } else {
        SnapTrackSequenceToKey(trackIdx);
    }
    root = std::clamp(root, 0, 11);
    snprintf(g_keyFeedback, sizeof(g_keyFeedback), "SNAP %s MAJ", scaleNotes[root].c_str());
    menuFeedback = g_keyFeedback;
}

static void DrawActiveScreen(const UIState& state) {
    if (showDiagnostics) {
        DrawDiagnosticsScreen(state);
        return;
    }
    if (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8) DrawSequencerScreen(state);
    else if (currentScreen == SCREEN_SYNTH) DrawSynthScreen(state);
    else if (currentScreen == SCREEN_TRACK_PARAMS) DrawFilterLfoPage(state);
    else if (currentScreen == SCREEN_PLACEHOLDER) DrawPlaceholderPage(state);
    else if (currentScreen == SCREEN_GLOBAL_FX) DrawGlobalFXPage(state);
}

#if defined(__linux__)
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <thread>
#include <atomic>
#include <fstream>
#include <iostream>
#include <chrono>
#include <cstdlib>

std::atomic<int> g_encoderTurnQueue(0);
std::atomic<bool> g_encoderButtonState(false);
std::atomic<bool> g_encoderThreadRunning(true);

void runEncoderThread() {
    std::system("sudo pinctrl set 17,22,27 ip pu");
    usleep(10000);

    int fd = open("/dev/gpiomem", O_RDWR | O_SYNC);
    if (fd < 0) {
        std::cerr << "[ENCODER] Failed to open /dev/gpiomem. Thread aborting." << std::endl;
        return;
    }

    volatile uint32_t* gpio = (volatile uint32_t*)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);

    if (gpio == MAP_FAILED) {
        std::cerr << "[ENCODER] Memory mapping /dev/gpiomem failed." << std::endl;
        return;
    }

    const int GPLEV0 = 13;
    uint32_t levels = gpio[GPLEV0];
    bool lastCLK = (levels & (1 << 17)) != 0;
    
    auto lastTurnTime = std::chrono::steady_clock::now();

    while (g_encoderThreadRunning) {
        uint32_t levels = gpio[GPLEV0];
        bool clkVal = (levels & (1 << 17)) != 0;
        bool dtVal  = (levels & (1 << 27)) != 0;
        bool swVal  = (levels & (1 << 22)) == 0;

        g_encoderButtonState.store(swVal);

        if (lastCLK && !clkVal) {
            auto now = std::chrono::steady_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(now - lastTurnTime).count();

            // 1. Lower the debounce limit to 6ms to capture rapid physical turns
            if (elapsed > 6) {
                
                // 2. Calculate dynamic velocity scaling (Acceleration)
                int multiplier = 1;
                if (elapsed < 14) {
                    multiplier = 5; // Fast spin -> jump by 5
                } else if (elapsed < 28) {
                    multiplier = 2; // Moderate spin -> jump by 2
                }

                lastTurnTime = now;
                if (dtVal) {
                    g_encoderTurnQueue.fetch_add(multiplier);
                } else {
                    g_encoderTurnQueue.fetch_sub(multiplier);
                }
            }
        }
        lastCLK = clkVal;
        usleep(1000);
    }

    munmap((void*)gpio, 4096);
}
#endif

// =========================================================================
// MODULAR INPUT & DSP EVENT HANDLERS
// =========================================================================
// Manage navigation and tactile parameter editing inside the LIVE FX hub tab
static void HandlePerformancePopupInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    (void)encoderButton;

    if (!isShiftDown && IsKeyPressed(KEY_UP)) {
        settingsHubFocus = 0;
        return;
    }

    // --- I. DYNAMIC KEY REPEAT TIMERS ---
    static float popupNavTimer = 0.0f;
    bool anyNavKeyHeld = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
    bool triggerNav = false;

    if (anyNavKeyHeld && !isShiftDown) {
        if (popupNavTimer == 0.0f) {
            triggerNav = true;
            popupNavTimer += GetFrameTime();
        } else {
            popupNavTimer += GetFrameTime();
            const float INITIAL_DELAY = 0.25f;
            const float REPEAT_INTERVAL = 0.06f;
            if (popupNavTimer >= INITIAL_DELAY) {
                triggerNav = true;
                popupNavTimer -= REPEAT_INTERVAL;
            }
        }
    } else {
        popupNavTimer = 0.0f;
    }

    static float popupEditTimer = 0.0f;
    bool anyEditKeyHeld = IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
    bool triggerEdit = false;

    if (anyEditKeyHeld && isShiftDown) {
        if (popupEditTimer == 0.0f) {
            triggerEdit = true;
            popupEditTimer += GetFrameTime();
        } else {
            popupEditTimer += GetFrameTime();
            const float INITIAL_DELAY = 0.30f;
            const float REPEAT_INTERVAL = 0.08f;
            if (popupEditTimer >= INITIAL_DELAY) {
                triggerEdit = true;
                popupEditTimer -= REPEAT_INTERVAL;
            }
        }
    } else {
        popupEditTimer = 0.0f;
    }

    if (triggerNav) {
        if (IsKeyDown(KEY_LEFT)) {
            liveFxFocusCol--;
            if (liveFxFocusCol < 0) liveFxFocusCol = 2;
        }
        if (IsKeyDown(KEY_RIGHT)) {
            liveFxFocusCol++;
            if (liveFxFocusCol > 2) liveFxFocusCol = 0;
        }
    }

    int change = 0;
    if (encoderTurn != 0) {
        change = encoderTurn;
    } else if (triggerEdit) {
        if (IsKeyDown(KEY_UP))    change = 10;
        if (IsKeyDown(KEY_DOWN))  change = -10;
        if (IsKeyDown(KEY_RIGHT)) change = 1;
        if (IsKeyDown(KEY_LEFT))  change = -1;
    }

    if (change != 0) {
        if (liveFxFocusCol == 0) {
            perfFilterCutoff = std::clamp(perfFilterCutoff + change, 0, 99);
        } else if (liveFxFocusCol == 1) {
            perfFilterResonance = std::clamp(perfFilterResonance + change, 0, 99);
        } else if (liveFxFocusCol == 2) {
            perfFilterType += (change > 0) ? 1 : -1;
            if (perfFilterType < 0) perfFilterType = 2;
            if (perfFilterType > 2) perfFilterType = 0;
        }
    }
}

static void ScanStutterPads() {
    if (IsKeyDown(KEY_A))      activeStutterKey = 0;
    else if (IsKeyDown(KEY_S)) activeStutterKey = 1;
    else if (IsKeyDown(KEY_D)) activeStutterKey = 2;
    else if (IsKeyDown(KEY_F)) activeStutterKey = 3;
    else if (IsKeyDown(KEY_G)) activeStutterKey = 4;
    else if (IsKeyDown(KEY_H)) activeStutterKey = 5;
    else if (IsKeyDown(KEY_J)) activeStutterKey = 6;
    else if (IsKeyDown(KEY_K)) activeStutterKey = 7;
    else                       activeStutterKey = -1;
}

// Handles live piano input playability
static void HandlePianoKeysInput(int octaveValue) {
    if (!liveKeyboardActive) return;
    
    bool isCtrlDown = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ||
                      IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);
    bool isShiftDown = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);

    // Return early if control or shift are held down to prevent note overlaps on navigation
    if (isCtrlDown || isShiftDown) return;

    for (int i = 0; i < NUM_NOTES; ++i) {
        std::string noteName = keyboardPiano[i].noteName;
        int octaveToUse = octaveValue;
        if (noteName == "C+") {
            noteName = "C";
            octaveToUse = octaveValue + 1;
            if (octaveToUse > 8) octaveToUse = 8;
        }
        std::string noteStr = noteName + std::to_string(octaveToUse);
        int midiNote = MaybeSnapMidi(NoteToMidi(noteStr), selectedTrack);

        if (IsKeyPressed(keyboardPiano[i].key)) {
            TriggerVoiceLive(selectedTrack, midiNote, 3);
        }
        if (IsKeyReleased(keyboardPiano[i].key)) {
            ReleaseVoiceLive(selectedTrack, midiNote);
        }
    }
}

// Handles inputs and directory scanning while inside the Modal System Menu
// Leading alphanumeric (case-insensitive) for sorted letter-group jumps.
// Subfolder paths like "drums/kick" count as 'd'.
static char FileListGroupKey(const std::string& name) {
    for (unsigned char uc : name) {
        if (std::isalnum(uc)) return (char)std::tolower(uc);
    }
    if (name.empty()) return '\0';
    return (char)std::tolower((unsigned char)name[0]);
}

// dir > 0: first item of the next letter group (wrap to start).
// dir < 0: first item of the previous letter group (wrap to last group).
static int JumpFileListLetterGroup(int cursor, int dir) {
    const int n = (int)g_fileList.size();
    if (n <= 1) return 0;
    if (cursor < 0) cursor = 0;
    if (cursor >= n) cursor = n - 1;

    const char curKey = FileListGroupKey(g_fileList[cursor]);

    if (dir > 0) {
        for (int i = cursor + 1; i < n; ++i) {
            if (FileListGroupKey(g_fileList[i]) != curKey) return i;
        }
        return 0;
    }

    int i = cursor - 1;
    while (i >= 0 && FileListGroupKey(g_fileList[i]) == curKey) --i;
    if (i < 0) {
        i = n - 1;
        const char lastKey = FileListGroupKey(g_fileList[i]);
        while (i > 0 && FileListGroupKey(g_fileList[i - 1]) == lastKey) --i;
        return i;
    }
    const char prevKey = FileListGroupKey(g_fileList[i]);
    while (i > 0 && FileListGroupKey(g_fileList[i - 1]) == prevKey) --i;
    return i;
}

// Sample search is a view of the directory snapshot, never a filesystem scan
// per character. Paths stay intact so the selected result imports correctly.
static std::vector<std::string> g_sampleSearchAll;
static std::string g_sampleSearchBeforeEdit;
static std::string g_pendingSamplePath;
static constexpr int kSampleSearchMax = 20;
static constexpr char kSampleSearchChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-./ ";

static void SampleSearchApply() {
    g_fileList.clear();
    g_fileList.reserve(g_sampleSearchAll.size());
    for (const auto& name : g_sampleSearchAll) {
        auto match = std::search(name.begin(), name.end(),
                                 g_sampleSearchQuery.begin(), g_sampleSearchQuery.end(),
            [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) ==
                       std::tolower(static_cast<unsigned char>(b));
            });
        if (g_sampleSearchQuery.empty() || match != name.end()) g_fileList.push_back(name);
    }
    fileBrowserCursor = g_fileList.empty() ? 0 :
        std::clamp(fileBrowserCursor, 0, static_cast<int>(g_fileList.size()) - 1);
}

static void SampleSearchSetFiles(std::vector<std::string> files) {
    g_sampleSearchAll = std::move(files);
    fileBrowserCursor = 0;
    g_sampleSearchEditing = false;
    g_sampleSearchCursor = static_cast<int>(g_sampleSearchQuery.size());
    g_pendingSamplePath.clear();
    SampleSearchApply();
}

static void SampleSearchOpen() {
    g_sampleSearchBeforeEdit = g_sampleSearchQuery;
    g_sampleSearchCursor = static_cast<int>(g_sampleSearchQuery.size());
    g_sampleSearchEditing = true;
}

static void SampleSearchFinish(bool cancel) {
    if (cancel) g_sampleSearchQuery = g_sampleSearchBeforeEdit;
    g_sampleSearchCursor = static_cast<int>(g_sampleSearchQuery.size());
    g_sampleSearchEditing = false;
    fileBrowserCursor = 0;
    SampleSearchApply();
}

static void SampleSearchMove(int direction) {
    g_sampleSearchCursor = std::clamp(g_sampleSearchCursor + direction, 0,
                                     static_cast<int>(g_sampleSearchQuery.size()));
}

static void SampleSearchInsert(char c) {
    const unsigned char uc = static_cast<unsigned char>(c);
    const char upper = static_cast<char>(std::toupper(uc));
    if (!std::strchr(kSampleSearchChars, upper) || upper == '\0' ||
        g_sampleSearchQuery.size() >= kSampleSearchMax) return;
    g_sampleSearchCursor = std::clamp(g_sampleSearchCursor, 0,
                                     static_cast<int>(g_sampleSearchQuery.size()));
    g_sampleSearchQuery.insert(g_sampleSearchQuery.begin() + g_sampleSearchCursor, upper);
    ++g_sampleSearchCursor;
    fileBrowserCursor = 0;
    SampleSearchApply();
}

static void SampleSearchCycle(int direction) {
    if (!direction) return;
    g_sampleSearchCursor = std::clamp(g_sampleSearchCursor, 0,
                                     static_cast<int>(g_sampleSearchQuery.size()));
    constexpr int count = sizeof(kSampleSearchChars) - 1;
    if (g_sampleSearchCursor == static_cast<int>(g_sampleSearchQuery.size())) {
        if (g_sampleSearchQuery.size() >= kSampleSearchMax) return;
        g_sampleSearchQuery.push_back(direction > 0 ? 'A' : 'Z');
    } else {
        char current = static_cast<char>(std::toupper(static_cast<unsigned char>(g_sampleSearchQuery[g_sampleSearchCursor])));
        const char* found = std::strchr(kSampleSearchChars, current);
        int index = found ? static_cast<int>(found - kSampleSearchChars) : 0;
        index = (index + (direction > 0 ? 1 : -1) + count) % count;
        g_sampleSearchQuery[g_sampleSearchCursor] = kSampleSearchChars[index];
    }
    fileBrowserCursor = 0;
    SampleSearchApply();
}

static void SampleSearchBackspace() {
    if (g_sampleSearchCursor <= 0 || g_sampleSearchQuery.empty()) return;
    g_sampleSearchCursor = std::min(g_sampleSearchCursor, static_cast<int>(g_sampleSearchQuery.size()));
    g_sampleSearchQuery.erase(static_cast<size_t>(--g_sampleSearchCursor), 1);
    fileBrowserCursor = 0;
    SampleSearchApply();
}

static bool SampleBrowserSelect() {
    if (g_fileList.empty() || fileBrowserCursor < 0 ||
        fileBrowserCursor >= static_cast<int>(g_fileList.size())) return false;
    saveSlotCursor = fileBrowserCursor;
    g_pendingSamplePath = g_fileList[fileBrowserCursor];
    systemMenuState = 2;
    fileBrowserCursor = 0;
    return true;
}

static bool SampleBrowserImport(int slot) {
    return !g_pendingSamplePath.empty() && LoadSampleToPool(slot, g_pendingSamplePath);
}

static void HandleSystemMenuInputs(int menuDir, int encoderTurn) {
    if (systemMenuState == 0) {
        // ==========================================
        // SUBMENU 0: MAIN SYSTEM DIRECTORY LIST
        // ==========================================
        if (menuDir == -1) {
            systemMenuCursor--;
            if (systemMenuCursor < 0) systemMenuCursor = 7;
            menuFeedback = "";
        }
        if (menuDir == 1) {
            systemMenuCursor++;
            if (systemMenuCursor > 7) systemMenuCursor = 0;
            menuFeedback = "";
        }
        if (IsActionKeyPressed()) {
            if (systemMenuCursor == 7) {
                systemMenuOpen = false;
                systemMenuState = 0;
                showDiagnostics = true;
                menuFeedback = "DIAGNOSTICS OPEN";
            } else {
            bool isSaveOption = (systemMenuCursor == 0 || systemMenuCursor == 2 || systemMenuCursor == 4);
            if (isSaveOption) {
                systemMenuState = 2;
                fileBrowserCursor = 0;
            } else {
                std::string targetDir = "projects";
                std::string targetExt = ".prj";

                if (systemMenuCursor == 1)      { targetDir = "projects"; targetExt = ".prj"; }
                else if (systemMenuCursor == 3) { targetDir = "patterns"; targetExt = ".pat"; }
                else if (systemMenuCursor == 5) { targetDir = "presets";  targetExt = ".snd"; }
                else if (systemMenuCursor == 6) { targetDir = "samples";  targetExt = ".wav"; }

                auto files = GetFileList(targetDir, targetExt);
                if (systemMenuCursor == 6) SampleSearchSetFiles(std::move(files));
                else { g_fileList = std::move(files); fileBrowserCursor = 0; }
                systemMenuState = 1;
            }
            }
        }
    }
    else if (systemMenuState == 1) {
        // ==========================================
        // SUBMENU 1: FILE BROWSER (Loading named files)
        // ==========================================
        if (systemMenuCursor == 6) {
            if (g_sampleSearchEditing) {
                if (IsKeyPressed(KEY_ESCAPE)) { SampleSearchFinish(true); return; }
                if (IsActionKeyPressed()) { SampleSearchFinish(false); return; }
                if ((IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) && IsKeyPressed(KEY_BACKSPACE)) {
                    SampleSearchFinish(true);
                    return;
                }
                if (IsKeyPressed(KEY_LEFT)) SampleSearchMove(-1);
                if (IsKeyPressed(KEY_RIGHT)) SampleSearchMove(1);
                if (IsKeyPressed(KEY_BACKSPACE)) {
                    if (g_sampleSearchCursor == 0 && g_sampleSearchQuery.empty()) {
                        SampleSearchFinish(false);
                        return;
                    }
                    SampleSearchBackspace();
                }
                const int change = encoderTurn != 0 ? (encoderTurn > 0 ? 1 : -1) : -menuDir;
                if (change) SampleSearchCycle(change);
                for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed()) {
                    // Space remains the existing action key on the hardware.
                    if (ch >= 33 && ch <= 126) SampleSearchInsert(static_cast<char>(ch));
                }
                return;
            }
            if (IsKeyPressed(KEY_RIGHT)) {
                SampleSearchOpen();
                while (GetCharPressed() > 0) {} // discard the entry key's queued text
                return;
            }
            if ((IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) && IsKeyPressed(KEY_BACKSPACE)) {
                g_sampleSearchQuery.clear();
                g_sampleSearchCursor = 0;
                fileBrowserCursor = 0;
                SampleSearchApply();
                return;
            }
        }
        if (!g_fileList.empty()) {
            const bool isShiftDown = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
            int step = 0;
            if (menuDir != 0) {
                // Shift+Up/Down leaps letter groups; unshifted is one row.
                if (isShiftDown) {
                    fileBrowserCursor = JumpFileListLetterGroup(fileBrowserCursor, menuDir);
                } else {
                    step = menuDir;
                }
            } else if (encoderTurn != 0) {
                // Encoder stays one-step so it never fights letter jumps.
                step = (encoderTurn > 0) ? 1 : -1;
            }
            if (step != 0) {
                fileBrowserCursor += step;
                if (fileBrowserCursor < 0) fileBrowserCursor = (int)g_fileList.size() - 1;
                if (fileBrowserCursor >= (int)g_fileList.size()) fileBrowserCursor = 0;
            }
            if (IsActionKeyPressed()) {
                if (systemMenuCursor == 6) {
                    SampleBrowserSelect();
                } else {
                    std::string selectedFile = g_fileList[fileBrowserCursor];
                    const char* prevFeedback = menuFeedback;
                    bool success = false;

                    if (systemMenuCursor == 1)      success = LoadProject(selectedFile);
                    else if (systemMenuCursor == 3) success = LoadPattern(activePattern, selectedFile);
                    else if (systemMenuCursor == 5) success = LoadSoundPreset(selectedTrack, selectedFile);

                    // Prefer toast set by the loader (missing samples / BAD FILE).
                    if (success) {
                        if (menuFeedback == prevFeedback || menuFeedback == nullptr || menuFeedback[0] == '\0')
                            menuFeedback = "LOADED SUCCESSFULLY!";
                    } else {
                        if (menuFeedback == prevFeedback || menuFeedback == nullptr || menuFeedback[0] == '\0')
                            menuFeedback = "LOAD FAILED!";
                    }

                    systemMenuState = 0;
                }
            }
        }
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE)) {
            systemMenuState = 0;
        }
    }
    else if (systemMenuState == 2) {
        // ==========================================
        // SUBMENU 2: SAVE/POOL SLOT SELECTOR
        // ==========================================
        int maxSlots = (systemMenuCursor == 0 || systemMenuCursor == 6) ? 16 : ((systemMenuCursor == 2) ? 128 : 1024);
        
        if (menuDir == -1) {
            fileBrowserCursor--;
            if (fileBrowserCursor < 0) fileBrowserCursor = maxSlots - 1;
        }
        if (menuDir == 1) {
            fileBrowserCursor++;
            if (fileBrowserCursor >= maxSlots) fileBrowserCursor = 0;
        }
        if (IsActionKeyPressed()) {
            if (systemMenuCursor == 6) {
                if (!g_pendingSamplePath.empty()) {
                    bool success = SampleBrowserImport(fileBrowserCursor);
                    if (success) menuFeedback = "SAMPLE CRUNCHED TO POOL!";
                    else         menuFeedback = "CONVERSION FAILED!";
                } else {
                    menuFeedback = "INVALID FILE SELECTION!";
                }
                systemMenuState = 0;
            } else {
                            systemMenuState = 3;
                            g_typingBuffer = std::string(15, ' '); // 15 completely blank spaces
                            g_typingCursor = 0;                   // Reset cursor to index 0
                        }
        }
        if (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE)) {
            systemMenuState = 0;
        }
    }
    else if (systemMenuState == 3) {
        // ==========================================
        // SUBMENU 3: SCROLLING TEXT SELECTOR
        // ==========================================
        
        // 1. Left/Right Navigation moves the cursor slot (0 to 14)
        // Hold-and-repeat, mirroring the Up/Down character-scroll repeat already used on this screen.
        static float typingCursorRepeatTimer = 0.0f;
        bool typingCursorHeld = IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
        bool triggerCursorMove = false;

        if (typingCursorHeld) {
            if (typingCursorRepeatTimer == 0.0f) {
                triggerCursorMove = true;
                typingCursorRepeatTimer += GetFrameTime();
            } else {
                typingCursorRepeatTimer += GetFrameTime();
                const float INITIAL_DELAY = 0.250f;
                const float REPEAT_INTERVAL = 0.060f;
                if (typingCursorRepeatTimer >= INITIAL_DELAY) {
                    triggerCursorMove = true;
                    typingCursorRepeatTimer -= REPEAT_INTERVAL;
                }
            }
        } else {
            typingCursorRepeatTimer = 0.0f;
        }

        if (triggerCursorMove) {
            if (IsKeyDown(KEY_LEFT)) {
                g_typingCursor--;
                if (g_typingCursor < 0) g_typingCursor = (int)g_typingBuffer.length() - 1; // Wrap to end
            }
            if (IsKeyDown(KEY_RIGHT)) {
                g_typingCursor++;
                if (g_typingCursor >= (int)g_typingBuffer.length()) g_typingCursor = 0; // Wrap to start
            }
        }

        // 2. Up/Down or Encoder Turn scrolls characters at the active slot
        int charChange = 0;
        if (menuDir == -1)    charChange = -1; // Arrow UP scrolls forward
        if (menuDir == 1)     charChange = 1;  // Arrow DOWN scrolls backward
        if (encoderTurn != 0) charChange = (encoderTurn > 0) ? 1 : -1; // Encoder turn support

        if (charChange != 0 && g_typingCursor >= 0 && g_typingCursor < (int)g_typingBuffer.length()) {
            char curChar = g_typingBuffer[g_typingCursor];
            int charIdx = 0;
            // Find current character index in our safe charset
            for (int i = 0; i < kCharSetSize; ++i) {
                if (kCharSet[i] == curChar) {
                    charIdx = i;
                    break;
                }
            }
            // Increment/wrap character index
            charIdx += charChange;
            if (charIdx < 0) charIdx = kCharSetSize - 1;
            if (charIdx >= kCharSetSize) charIdx = 0;

            g_typingBuffer[g_typingCursor] = kCharSet[charIdx];
        }

        if (IsKeyPressed(KEY_ESCAPE)) {
            systemMenuState = 2; // Go back to slot selection
        }

        // 3. Confirm Selection on Action Key (Space or Enter)
        if (IsActionKeyPressed()) {
            if (!g_typingBuffer.empty()) {
                // Trim trailing spaces cleanly before writing file to disk
                std::string finalName = g_typingBuffer;
                size_t end = finalName.find_last_not_of(' ');
                finalName = (end == std::string::npos) ? "" : finalName.substr(0, end + 1);

                if (finalName.empty()) {
                    finalName = "UNTITLED"; // Fallback default
                }

                bool success = false;
                int activeSlotNum = fileBrowserCursor + 1;
                
                if (systemMenuCursor == 0)      success = SaveProject(activeSlotNum, finalName);
                else if (systemMenuCursor == 2) success = SavePattern(activePattern, activeSlotNum, finalName);
                else if (systemMenuCursor == 4) success = SaveSoundPreset(selectedTrack, activeSlotNum, finalName);

                if (success) menuFeedback = "SAVED SUCCESSFULLY!";
                else         menuFeedback = "SAVE FAILED!";
            }
            systemMenuState = 0; // Close system menu on completion
        }
    }
}

static int NextVoiceDestination(const Track& target, int savedId, int direction) {
    int ids[32];
    const int count = BuildVoiceDestinations(target, ids, 32);
    if (count == 0) return savedId;
    const int* found = std::find(ids, ids + count, savedId);
    if (found != ids + count) {
        int index = int(found - ids);
        return ids[(index + (direction > 0 ? 1 : count - 1)) % count];
    }
    // A saved route from another engine/insert remains untouched until edited.
    // Recover in the requested direction from its original numeric ID.
    if (direction > 0) {
        int best = -1;
        for (int i = 0; i < count; ++i)
            if (ids[i] > savedId && (best < 0 || ids[i] < best)) best = ids[i];
        return best < 0 ? *std::min_element(ids, ids + count) : best;
    }
    int best = -1;
    for (int i = 0; i < count; ++i)
        if (ids[i] < savedId && ids[i] > best) best = ids[i];
    return best < 0 ? *std::max_element(ids, ids + count) : best;
}

static void NavigateLfoPopupFocus(int slotDelta, int fieldDelta) {
    lfoPopupSlot = (lfoPopupSlot + slotDelta + 3) % 3;
    lfoPopupField = (lfoPopupField + fieldDelta + 4) % 4;
}

static bool g_lfoPopupEncWasDown = true;

static void OpenLfoPopup(int lfoIndex, bool encoderButton) {
    lfoPopupOpen = true;
    lfoPopupLfoIdx = lfoIndex;
    lfoPopupSlot = 0;
    lfoPopupField = 0;
    // A click already held at entry must be released before it can close us.
    g_lfoPopupEncWasDown = encoderButton;
}

static bool LfoPopupCloseRequested(bool escapePressed, bool actionPressed, bool encoderButton) {
    const bool encoderClick = encoderButton && !g_lfoPopupEncWasDown;
    g_lfoPopupEncWasDown = encoderButton;
    return escapePressed || actionPressed || encoderClick;
}

// Handles the LFO Modulation matrix popup grid
static void ApplyLfoPopupEdit(int delta) {
    Track& trk = tracks[selectedTrack];
    ModSlot& m = lfoPopupLfoIdx == 0 ? trk.lfo1Slots[lfoPopupSlot] : trk.lfo2Slots[lfoPopupSlot];
    if (lfoPopupField == 0) {
        int step = (delta > 0) ? 1 : ((delta < 0) ? -1 : 0);
        if (step != 0) {
            m.destType += step;
            if (m.destType < 0) m.destType = 2;
            if (m.destType > 2) m.destType = 0;

            if (m.destType == 1) {
                m.destParam = DEST_CUTOFF;
                if (m.depth == 0) m.depth = 40;
            }
            else if (m.destType == 2) {
                m.destParam = DEST_REV_MIX;
                if (m.depth == 0) m.depth = 40;
            }
            else {
                m.destParam = DEST_NONE;
            }
        }
    }
    else if (lfoPopupField == 1 && m.destType == 1) {
        int step = (delta > 0) ? 1 : ((delta < 0) ? -1 : 0);
        if (step != 0) {
            m.destTrack += step;
            if (m.destTrack < 0) m.destTrack = 7;
            if (m.destTrack > 7) m.destTrack = 0;
        }
    }
    else if (lfoPopupField == 2 && m.destType != 0) {
        int step = (delta > 0) ? 1 : ((delta < 0) ? -1 : 0);
        if (step != 0) {
            if (m.destType == 1) {
                const int targetIdx = std::clamp(m.destTrack, 0, 7);
                m.destParam = NextVoiceDestination(tracks[targetIdx], m.destParam, step);
            } else if (m.destType == 2) {
                m.destParam += step;
                if (m.destParam < DEST_REV_MIX) m.destParam = DEST_PAN_MIX;
                if (m.destParam > DEST_PAN_MIX)  m.destParam = DEST_REV_MIX;
            }
        }
    }
    else if (lfoPopupField == 3 && m.destType != 0) {
        m.depth = std::clamp(m.depth + delta, -99, 99);
    }
}

static void HandleLfoPopupInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    if (LfoPopupCloseRequested(IsKeyPressed(KEY_ESCAPE), IsActionKeyPressed(), encoderButton)) {
        lfoPopupOpen = false;
        return;
    }

    if (!isShiftDown) {
        if (IsKeyPressed(KEY_UP)) NavigateLfoPopupFocus(-1, 0);
        if (IsKeyPressed(KEY_DOWN)) NavigateLfoPopupFocus(1, 0);
        if (IsKeyPressed(KEY_LEFT)) NavigateLfoPopupFocus(0, -1);
        if (IsKeyPressed(KEY_RIGHT)) NavigateLfoPopupFocus(0, 1);
    }

    bool triggerIncBy10 = false;
    bool triggerDecBy10 = false;
    bool triggerIncBy1  = IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD);
    bool triggerDecBy1  = IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT);

    static float lfoEditRepeatTimer = 0.0f;
    bool anyLfoEditHeld = isShiftDown && (IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT));

    if (anyLfoEditHeld) {
        bool actionThisFrame = false;
        if (lfoEditRepeatTimer == 0.0f) {
            actionThisFrame = true;
            lfoEditRepeatTimer += GetFrameTime();
        } else {
            lfoEditRepeatTimer += GetFrameTime();
            const float INITIAL_DELAY = 0.250f;
            const float REPEAT_INTERVAL = 0.050f;
            if (lfoEditRepeatTimer >= INITIAL_DELAY) {
                actionThisFrame = true;
                lfoEditRepeatTimer -= REPEAT_INTERVAL;
            }
        }

        if (actionThisFrame) {
            if (IsKeyDown(KEY_UP))    triggerIncBy10 = true;
            if (IsKeyDown(KEY_DOWN))  triggerDecBy10 = true;
            if (IsKeyDown(KEY_RIGHT)) triggerIncBy1  = true;
            if (IsKeyDown(KEY_LEFT))  triggerDecBy1  = true;
        }
    } else {
        lfoEditRepeatTimer = 0.0f;
    }

    // Arrows keep their existing slot/field and shifted edit repeat feel;
    // a bare encoder turn edits whichever field is focused.
    if (triggerIncBy10 || triggerDecBy10 || triggerIncBy1 || triggerDecBy1 || encoderTurn != 0) {
        const int delta = triggerIncBy10 ? 10 : triggerDecBy10 ? -10 :
                          triggerIncBy1 ? 1 : triggerDecBy1 ? -1 : encoderTurn;
        ApplyLfoPopupEdit(delta);
    }
}

static char g_engineFeedback[24];
static bool g_enginePopupEncWasDown = true;

static int SynthMaxColForTrack(const Track& trk, int row) {
    if (trk.engineType == ENGINE_USB) return 1;
    if (TrackIsFMPlus(trk)) return row == 1 ? 7 : 3;
    if (trk.engineType == ENGINE_SAMPLER) {
        if (row == 1) return 12;
        // The sample page ends at POS; granular-only controls belong to GRAIN.
        // Respect algorithm locks while inspecting a step as well as track mode.
        const bool inspectStep = IsKeyDown(KEY_X) || g_hardwareEncoderClicked;
        const StepParams& sp = trk.steps[cursorStep].params;
        const int algo = inspectStep && sp.algorithm != -1 ? sp.algorithm : trk.algorithm;
        return algo == ALGO_GRANULAR ? 8 : 5;
    }
    return 11;
}

static int SynthMinColForTrack(const Track& trk, int row) {
    return trk.engineType == ENGINE_SAMPLER && row == 1 ? 1 : 0;
}

static void ClampSynthGridForTrack(int trackIdx) {
    const Track& trk = tracks[trackIdx];
    if (trk.engineType == ENGINE_USB) {
        synthGridRow = 1;
        if (synthGridCol > 1) synthGridCol = 0;
        if (synthGridCol < 0) synthGridCol = 0;
        return;
    }
    if (TrackIsComb(trk)) {
        if (synthGridRow < 1) synthGridRow = 1;
        if (synthGridRow > 2) synthGridRow = 2;
        int maxCol = SynthMaxColForTrack(trk, synthGridRow);
        if (synthGridCol > maxCol) synthGridCol = maxCol;
        if (synthGridCol < 0) synthGridCol = 0;
        return;
    }
    if (synthGridRow < 1) synthGridRow = 1;
    if (synthGridRow > 2) synthGridRow = 2;
    int maxCol = SynthMaxColForTrack(trk, synthGridRow);
    if (synthGridCol > maxCol) synthGridCol = maxCol;
    if (synthGridCol < SynthMinColForTrack(trk, synthGridRow))
        synthGridCol = SynthMinColForTrack(trk, synthGridRow);
    if (trk.engineType == ENGINE_SAMPLER && synthGridRow == 2 &&
        maxCol == 8 && synthGridCol == 2) synthGridCol = 3; // no slices in Grain
}

static void ClampSynthGridOnSynthPage() {
    if (currentScreen == SCREEN_SYNTH) ClampSynthGridForTrack(selectedTrack);
}

// Match selectable columns to the visible engine controls. Repeat timing is
// handled by the existing caller; this helper only moves one focus step.
static void NavigateSynthGrid(int rowDelta, int colDelta) {
    const Track& trk = tracks[selectedTrack];
    if (rowDelta) synthGridRow = trk.engineType == ENGINE_USB ? 1 : (synthGridRow == 1 ? 2 : 1);
    if (trk.engineType == ENGINE_USB) synthGridRow = 1;
    ClampSynthGridForTrack(selectedTrack);
    const int minCol = SynthMinColForTrack(trk, synthGridRow);
    const int maxCol = SynthMaxColForTrack(trk, synthGridRow);
    if (colDelta) {
        do {
            synthGridCol += colDelta;
            if (synthGridCol < minCol) synthGridCol = maxCol;
            if (synthGridCol > maxCol) synthGridCol = minCol;
        } while (trk.engineType == ENGINE_SAMPLER && synthGridRow == 2 && maxCol == 8 && synthGridCol == 2);
    }
}

static bool TrackFxFocusExists(int type, int row, int col) {
    if (col == 7 || col == 8) return true; // four master sends
    if (type == TRACK_FX_TAPE) return col >= 0 && col <= 6;
    if (type == TRACK_FX_COMB || type == TRACK_FX_FORMANT || type == TRACK_FX_REVERB)
        return col >= 0 && col <= (row == 1 ? 2 : 1);
    return false;
}

static void ClampTrackFxGrid() {
    if (synthGridRow != 1 && synthGridRow != 3) synthGridRow = 1;
    if (synthGridCol < 0 || synthGridCol > 8 ||
        !TrackFxFocusExists(tracks[selectedTrack].trackFxType, synthGridRow, synthGridCol))
        synthGridCol = 7;
}

// The same helper is used by the arrow-key handler and the offline UI test.
static void NavigateTrackFxGrid(int rowDelta, int colDelta) {
    if (rowDelta) synthGridRow = synthGridRow == 1 ? 3 : 1;
    const int type = tracks[selectedTrack].trackFxType;
    if (!TrackFxFocusExists(type, synthGridRow, synthGridCol))
        synthGridCol = type == TRACK_FX_NONE ? 7 : (synthGridRow == 1 ?
            (type == TRACK_FX_TAPE ? 6 : 2) : (type == TRACK_FX_TAPE ? 6 : 1));
    if (colDelta) {
        do { synthGridCol = (synthGridCol + colDelta + 9) % 9; }
        while (!TrackFxFocusExists(type, synthGridRow, synthGridCol));
    }
}

static void ConfirmEnginePopup() {
    if (enginePopupTab == 1) {
        SelectTrackFx(selectedTrack, std::clamp(fxPopupCursor, (int)TRACK_FX_NONE, (int)TRACK_FX_REVERB));
        const char* feedback[5] = {"FX: NONE", "FX: TAPE", "FX: COMB", "FX: FORMANT", "FX: REVERB"};
        menuFeedback = feedback[std::clamp(fxPopupCursor, 0, 4)];
        enginePopupOpen = false;
        return;
    }
    int leng = enginePopupCursor;
    if (leng < 0 || leng >= LOGICAL_ENGINE_COUNT) leng = LENG_DUAL_OSC;
    if (leng >= LENG_FM_STATIC && !FMPlusTablesReady()) {
        menuFeedback = "FM+ TABLES MISSING";
        enginePopupOpen = false;
        return;
    }
    ApplyTrackLogicalEngine(selectedTrack, leng);
    ClampSynthGridForTrack(selectedTrack);
    snprintf(g_engineFeedback, sizeof(g_engineFeedback), "ENG: %s", LogicalEngineName(leng));
    menuFeedback = g_engineFeedback;
    enginePopupOpen = false;
}

static void HandleEnginePopupInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    (void)isShiftDown;
    if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE)) {
        enginePopupOpen = false;
        return;
    }
    if (IsKeyPressed(KEY_RIGHT)) { enginePopupTab = 1; return; }
    if (IsKeyPressed(KEY_LEFT)) { enginePopupTab = 0; return; }
    if (IsActionKeyPressed() || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
        ConfirmEnginePopup();
        return;
    }

    bool encClick = encoderButton && !g_enginePopupEncWasDown;
    g_enginePopupEncWasDown = encoderButton;
    if (encClick) {
        ConfirmEnginePopup();
        return;
    }

    int delta = 0;
    if (IsKeyPressed(KEY_UP))    delta = -1;
    if (IsKeyPressed(KEY_DOWN))  delta = 1;
    if (encoderTurn != 0)        delta = (encoderTurn > 0) ? 1 : -1;
    if (delta != 0) {
        if (enginePopupTab == 1) {
            fxPopupCursor = (fxPopupCursor + delta + 5) % 5;
            return;
        }
        enginePopupCursor += delta;
        while (enginePopupCursor < 0) enginePopupCursor += LOGICAL_ENGINE_COUNT;
        while (enginePopupCursor >= LOGICAL_ENGINE_COUNT) enginePopupCursor -= LOGICAL_ENGINE_COUNT;
    }
}

/// First custom chord edit of a legacy formula: keep the root, drop the formula,
/// and clear any leftover extras so old offsets cannot linger as ghost notes.
static void BeginCustomChordEdit(Step& step) {
    if (step.chordType == 0) return;
    step.chordType = 0;
    step.chordNotes[0] = -1;
    step.chordNotes[1] = -1;
    step.chordNotes[2] = -1;
}

static void WriteChordSlot(Step& step, int trackIdx, int slot, int midiNote) {
    BeginCustomChordEdit(step);
    if (slot <= 0) {
        bool wasInactive = (step.note < 0 || step.velocity <= 0);
        step.note = (int8_t)midiNote;
        if (wasInactive) step.velocity = 3;
        ChaosSyncSource(trackIdx, cursorStep);
    } else {
        step.chordNotes[slot - 1] = (int8_t)midiNote;
    }
}

static void ClearChordSlot(Step& step, int trackIdx, int slot) {
    BeginCustomChordEdit(step);
    if (slot <= 0) {
        step.note = -1;
        step.velocity = 0;
        ChaosSyncSource(trackIdx, cursorStep);
    } else {
        step.chordNotes[slot - 1] = -1;
    }
}

/// Handles input events inside the STEP hub tab
static void HandleStepPopupInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    int activeTrackIdx = (currentScreen == SCREEN_SEQ_5_8) ? cursorTrack + 4 : cursorTrack;
    Step& step = tracks[activeTrackIdx].steps[cursorStep];

    if (!isShiftDown) {
        if (stepPopupFocusX == 0) {
            if (IsKeyPressed(KEY_UP)) {
                if (stepPopupFocusY == 1) {
                    if (stepPopupCondCol >= 8) {
                        stepPopupCondCol -= 8;
                    } else {
                        stepPopupFocusY = 0;
                    }
                } else if (stepPopupFocusY == 2) {
                    stepPopupFocusY = 1;
                    stepPopupCondCol = 8;
                } else {
                    settingsHubFocus = 0;
                    return;
                }
            }
            if (IsKeyPressed(KEY_DOWN)) {
                if (stepPopupFocusY == 0) {
                    stepPopupFocusY = 1;
                    stepPopupCondCol = 0;
                } else if (stepPopupFocusY == 1) {
                    if (stepPopupCondCol < 8) {
                        stepPopupCondCol += 8;
                    } else {
                        stepPopupFocusY = 2;
                    }
                } else {
                    stepPopupFocusY = 0;
                }
            }
            if (stepPopupFocusY == 1) {
                if (IsKeyPressed(KEY_LEFT)) {
                    int curRow = stepPopupCondCol / 8;
                    int curCol = stepPopupCondCol % 8;
                    curCol--;
                    if (curCol < 0) curCol = 7;
                    stepPopupCondCol = curRow * 8 + curCol;
                }
                if (IsKeyPressed(KEY_RIGHT)) {
                    int curRow = stepPopupCondCol / 8;
                    int curCol = stepPopupCondCol % 8;
                    curCol++;
                    if (curCol > 7) {
                        stepPopupFocusX = 1;
                        if (stepPopupFocusY > 1) stepPopupFocusY = 1;
                    } else {
                        stepPopupCondCol = curRow * 8 + curCol;
                    }
                }
            } else {
                if (IsKeyPressed(KEY_RIGHT)) {
                    stepPopupFocusX = 1;
                    if (stepPopupFocusY > 1) stepPopupFocusY = 1;
                }
            }
        }
        else if (stepPopupFocusX == 1) {
            if (IsKeyPressed(KEY_LEFT)) {
                stepPopupFocusX = 0;
            }
            if (IsKeyPressed(KEY_UP)) {
                if (stepPopupFocusY == 0) {
                    settingsHubFocus = 0;
                    return;
                }
                stepPopupFocusY = 0;
            }
            if (IsKeyPressed(KEY_DOWN)) {
                if (stepPopupFocusY == 0) stepPopupFocusY = 1;
            }
        }
    }

    int popupEditChange = 0;
    if (encoderTurn != 0) {
        popupEditChange = (encoderTurn > 0) ? 1 : -1;
    } else if (isShiftDown) {
        if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_UP))   popupEditChange = 1;
        if (IsKeyPressed(KEY_LEFT) || IsKeyDown(KEY_DOWN))    popupEditChange = -1;
    }

    if (stepPopupFocusX == 0) {
        if (stepPopupFocusY == 0) {
            if (popupEditChange != 0) {
                step.retrigger = std::clamp(step.retrigger + popupEditChange, 0, 16);
                ChaosSyncSource(activeTrackIdx, cursorStep);
            }
        }
        else if (stepPopupFocusY == 1) {
            bool shiftArrowPressed = isShiftDown && (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_RIGHT));
            if (shiftArrowPressed || IsActionKeyPressed() || (encoderTurn != 0 && encoderButton)) {
                if (stepPopupCondCol < 8) {
                    step.condMask ^= (1 << stepPopupCondCol);
                } else {
                    step.condMask &= ~0xFF00;
                    step.condMask |= (1 << stepPopupCondCol);
                }
            }
        }
        else if (stepPopupFocusY == 2) {
            if (popupEditChange != 0) {
                step.noteLength = std::clamp(step.noteLength + popupEditChange, 0, 16);
            }
        }
    }
    else if (stepPopupFocusX == 1) {
        if (stepPopupFocusY == 0) {
            // Four note slots: encoder or Shift+Left/Right pick the slot;
            // piano keys write it; comma/period set entry octave; Backspace clears.
            int slotDelta = 0;
            if (encoderTurn != 0) {
                slotDelta = (encoderTurn > 0) ? 1 : -1;
            } else if (isShiftDown) {
                if (IsKeyPressed(KEY_RIGHT)) slotDelta = 1;
                if (IsKeyPressed(KEY_LEFT))  slotDelta = -1;
            }
            if (slotDelta != 0) {
                stepPopupChordSlot = (stepPopupChordSlot + slotDelta + 4) % 4;
            }

            if (!isShiftDown) {
                if (IsKeyPressed(KEY_COMMA)) {
                    currentOctave--;
                    if (currentOctave < 0) currentOctave = 0;
                }
                if (IsKeyPressed(KEY_PERIOD)) {
                    currentOctave++;
                    if (currentOctave > 8) currentOctave = 8;
                }
                if (IsKeyPressed(KEY_BACKSPACE)) {
                    ClearChordSlot(step, activeTrackIdx, stepPopupChordSlot);
                }

                for (int i = 0; i < NUM_NOTES; ++i) {
                    if (!IsKeyPressed(keyboardPiano[i].key)) continue;
                    std::string noteName = keyboardPiano[i].noteName;
                    int octaveToUse = currentOctave;
                    if (noteName == "C+") {
                        noteName = "C";
                        octaveToUse = currentOctave + 1;
                        if (octaveToUse > 8) octaveToUse = 8;
                    }
                    int midiNote = MaybeSnapMidi(
                        NoteToMidi(noteName + std::to_string(octaveToUse)),
                        activeTrackIdx);
                    WriteChordSlot(step, activeTrackIdx, stepPopupChordSlot, midiNote);
                    AuditionVoiceLive(activeTrackIdx, midiNote, 3);
                    if (stepPopupChordSlot < 3) stepPopupChordSlot++;
                    break;
                }
            }
        } else if (stepPopupFocusY == 1) {
            if (popupEditChange != 0) {
                step.microtiming = std::clamp(step.microtiming + popupEditChange, -6, 6);
                ChaosSyncSource(activeTrackIdx, cursorStep);
            }
        }
    }
}

static void HandleTrackTabInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    if (!isShiftDown) {
        if (IsKeyPressed(KEY_UP)) {
            if (stepUtilFocus == 0) {
                settingsHubFocus = 0;
            } else {
                stepUtilFocus--;
            }
        }
        if (IsKeyPressed(KEY_DOWN)) {
            stepUtilFocus++;
            if (stepUtilFocus > 3) stepUtilFocus = 0;
        }
    }

    Track& trk = tracks[selectedTrack];
    int* rootPtr = (trk.keyScope == 0) ? &globalKeyRoot : &trk.keyRoot;
    int* lockPtr = (trk.keyScope == 0) ? &globalKeyLock : &trk.keyLock;

    if (stepUtilFocus == 3 && isShiftDown && IsActionKeyPressed()) {
        ApplyKeySnap(selectedTrack);
        return;
    }

    if (!isShiftDown && stepUtilFocus == 3) {
        int rootDir = 0;
        if (IsKeyPressed(KEY_LEFT))  rootDir = -1;
        if (IsKeyPressed(KEY_RIGHT)) rootDir = 1;
        if (rootDir != 0) {
            NudgeKeySelection(lockPtr, rootPtr, rootDir);
        }
    }

    bool keyAction = IsActionKeyPressed() || (encoderTurn != 0 && encoderButton);
    if (stepUtilFocus == 3 && !isShiftDown && keyAction) {
        trk.keyScope = (trk.keyScope == 0) ? 1 : 0;
        if (trk.keyScope == 1) {
            trk.keyRoot = globalKeyRoot;
            trk.keyLock = globalKeyLock;
        }
        return;
    }

    int editDirection = 0;
    if (encoderTurn != 0 && !(encoderButton && stepUtilFocus == 3)) {
        editDirection = (encoderTurn > 0) ? 1 : -1;
    } else if (isShiftDown) {
        static float trkEditTimer = 0.0f;
        bool anyEditHeld = IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) ||
                           IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
        bool triggerEdit = false;
        if (anyEditHeld) {
            if (trkEditTimer == 0.0f) {
                triggerEdit = true;
                trkEditTimer += GetFrameTime();
            } else {
                trkEditTimer += GetFrameTime();
                const float INITIAL_DELAY = 0.25f;
                const float REPEAT_INTERVAL = 0.05f;
                if (trkEditTimer >= INITIAL_DELAY) {
                    triggerEdit = true;
                    trkEditTimer -= REPEAT_INTERVAL;
                }
            }
        } else {
            trkEditTimer = 0.0f;
        }

        if (triggerEdit) {
            if (IsKeyDown(KEY_LEFT))  editDirection = -1;
            if (IsKeyDown(KEY_RIGHT)) editDirection = 1;
            if (stepUtilFocus == 2) {
                if (IsKeyDown(KEY_DOWN)) editDirection = -10;
                if (IsKeyDown(KEY_UP))   editDirection = 10;
            } else {
                if (IsKeyDown(KEY_DOWN)) editDirection = -1;
                if (IsKeyDown(KEY_UP))   editDirection = 1;
            }
        }
    }

    if (editDirection == 0) return;

    if (stepUtilFocus == 0) {
        trk.stepLength = std::clamp(trk.stepLength + editDirection, 1, 32);
    } else if (stepUtilFocus == 1) {
        if (editDirection > 0) {
            if (masterLength == 0)       masterLength = 16;
            else if (masterLength == 16) masterLength = 32;
            else if (masterLength == 32) masterLength = 64;
            else if (masterLength == 64) masterLength = 0;
        } else {
            if (masterLength == 0)       masterLength = 64;
            else if (masterLength == 64) masterLength = 32;
            else if (masterLength == 32) masterLength = 16;
            else if (masterLength == 16) masterLength = 0;
        }
    } else if (stepUtilFocus == 2) {
        trk.swing = std::clamp(trk.swing + editDirection, 0, 99);
    } else if (stepUtilFocus == 3) {
        NudgeKeySelection(lockPtr, rootPtr, editDirection);
    }
}

/// Handles input events inside the ALGO hub tab, where the note row doubles as
/// a global transposition keyboard.
static void HandleAlgoTabInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    // The note keys only transpose while this tab has the floor, so ordinary
    // note entry and live play elsewhere are untouched.
    if (!isShiftDown) {
        for (int i = 0; i < NUM_NOTES; ++i) {
            if (!IsKeyPressed(keyboardPiano[i].key)) continue;
            int rel = i - globalKeyRoot;
            while (rel >  6) rel -= 12; // always take the short way round
            while (rel < -6) rel += 12;
            g_globalTranspose = rel;
            break;
        }
    }

    // Unshifted arrows walk the grid, shifted ones edit, so moving about and
    // changing a value never get confused for each other.
    if (!isShiftDown) {
        if (IsKeyPressed(KEY_UP)) {
            if (algoRow <= 0) {
                settingsHubFocus = 0; // off the top of the grid, back to the tabs
                return;
            }
            algoRow--;
        }
        if (IsKeyPressed(KEY_DOWN) && algoRow < ALGO_ROWS - 1) algoRow++;

        // The macro spans the whole top row, so sideways moves only apply to
        // the two gridded rows, and the column is remembered while up there.
        if (algoRow > 0) {
            if (IsKeyPressed(KEY_LEFT)  && algoCol > 0)              algoCol--;
            if (IsKeyPressed(KEY_RIGHT) && algoCol < ALGO_COLS - 1)  algoCol++;
        }
    }

    // Both KEEP and ORIG close the macro first. That stops the generator before
    // the buffers are swapped, so nothing can race the change, and it leaves the
    // result standing still on the grid where you can see what you just did.
    if (IsActionKeyPressed() && algoRow == 2) {
        if (algoCol == 1) { ChaosReseed(); menuFeedback = "RESEEDED"; return; }
        if (algoCol == 2) { g_globalTranspose = 0; menuFeedback = "TRANSPOSE CLEARED"; return; }
        if (algoCol == 3) {
            g_chaos = 0;
            ChaosCaptureAll();   // the bar you are looking at becomes the pattern
            menuFeedback = "MUTATION KEPT";
            return;
        }
        if (algoCol == 4) {
            g_chaos = 0;
            ChaosRevertAll();    // hand back the pattern as programmed
            menuFeedback = "ORIGINAL RESTORED";
            return;
        }
    }

    int editDirection = 0;
    if (encoderTurn != 0) {
        editDirection = (encoderTurn > 0) ? 1 : -1;
    } else if (isShiftDown) {
        static float algoEditTimer = 0.0f;
        bool anyEditHeld = IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) ||
                           IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
        bool triggerEdit = false;
        if (anyEditHeld) {
            if (algoEditTimer == 0.0f) {
                triggerEdit = true;
                algoEditTimer += GetFrameTime();
            } else {
                algoEditTimer += GetFrameTime();
                const float INITIAL_DELAY = 0.25f;
                const float REPEAT_INTERVAL = 0.05f;
                if (algoEditTimer >= INITIAL_DELAY) {
                    triggerEdit = true;
                    algoEditTimer -= REPEAT_INTERVAL;
                }
            }
        } else {
            algoEditTimer = 0.0f;
        }

        if (triggerEdit) {
            if (IsKeyDown(KEY_LEFT))  editDirection = -1;
            if (IsKeyDown(KEY_RIGHT)) editDirection = 1;
            if (IsKeyDown(KEY_DOWN))  editDirection = -10;
            if (IsKeyDown(KEY_UP))    editDirection = 10;
        }
    }

    if (editDirection == 0) return;

    int step1 = (editDirection > 0) ? 1 : -1; // cells that count rather than scale
    int prevChaos = g_chaos;

    if (algoRow == 0) {
        g_chaos = std::clamp(g_chaos + editDirection, 0, 99);
    } else if (algoRow == 1) {
        int* weights[ALGO_COLS] = {
            &g_chaosLift, &g_chaosFill, &g_chaosSkip, &g_chaosRatchet, &g_chaosTime
        };
        int& w = *weights[std::clamp(algoCol, 0, ALGO_COLS - 1)];
        w = std::clamp(w + editDirection, 0, 99);
    } else {
        switch (algoCol) {
            case 0: g_chaosRepeat = std::clamp(g_chaosRepeat + step1, 0, 8); break;
            // Turning the seed walks through variations one at a time.
            case 1: g_chaosSeed = (unsigned int)((int)g_chaosSeed + step1); break;
            case 2: g_globalTranspose = std::clamp(g_globalTranspose + step1, -24, 24); return;
            default: return; // CAP and REV are action cells, not values
        }
    }
    ChaosNotifyParamChanged(prevChaos);
}

static void HandleSettingsHubInputs(int encoderTurn, bool encoderButton, bool isShiftDown) {
    if (IsKeyPressed(KEY_ESCAPE)) {
        settingsHubOpen = false;
        activeStutterKey = -1;
        menuFeedback = "SETTINGS CLOSED";
        return;
    }

    if (settingsHubKind == 1 && settingsHubTab == 0) ScanStutterPads();
    else activeStutterKey = -1;

    if (settingsHubFocus == 0) {
        if (!isShiftDown) {
            if (IsKeyPressed(KEY_LEFT)) {
                settingsHubTab--;
                if (settingsHubTab < 0) settingsHubTab = 1;
            }
            if (IsKeyPressed(KEY_RIGHT)) {
                settingsHubTab++;
                if (settingsHubTab > 1) settingsHubTab = 0;
            }
            if (IsKeyPressed(KEY_DOWN)) {
                settingsHubFocus = 1;
                if (settingsHubKind == 0 && settingsHubTab == 0) {
                    stepPopupFocusX = 0;
                    stepPopupFocusY = 0;
                } else if (settingsHubKind == 0 && settingsHubTab == 1) {
                    stepUtilFocus = 0;
                } else if (settingsHubKind == 1 && settingsHubTab == 1) {
                    algoRow = 0;
                    algoCol = 0;
                }
            }
        }
        if (settingsHubKind == 0) settingsHubSeqTab = settingsHubTab;
        return;
    }

    if (settingsHubKind == 0) {
        if (settingsHubTab == 0) HandleStepPopupInputs(encoderTurn, encoderButton, isShiftDown);
        else                     HandleTrackTabInputs(encoderTurn, encoderButton, isShiftDown);
        settingsHubSeqTab = settingsHubTab;
    } else {
        if (settingsHubTab == 0) HandlePerformancePopupInputs(encoderTurn, encoderButton, isShiftDown);
        else                     HandleAlgoTabInputs(encoderTurn, encoderButton, isShiftDown);
    }
}

// Manages real-time value increments and bounds editing for active synth and master FX screens
static void HandleParameterEditingInput(int encoderTurn, bool encoderButton, bool isShiftDown, bool isCtrlDown, float frameTime) {
    if (enginePopupOpen) return;
    static float keyRepeatTimer = 0.0f;
    bool triggerAction = false;
    
    // Require either Left or Right Shift to be held for arrow-key parameter editing
    bool keyboardModifierHeld = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    bool anyEditKeyDown = keyboardModifierHeld &&
                          (IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) || IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT));

    if (anyEditKeyDown) {
        if (keyRepeatTimer == 0.0f) {
            triggerAction = true;
            keyRepeatTimer += frameTime;
        } else {
            keyRepeatTimer += frameTime;
            const float INITIAL_DELAY = 0.30f;
            const float REPEAT_INTERVAL = 0.08f;
            if (keyRepeatTimer >= INITIAL_DELAY) {
                triggerAction = true;
                keyRepeatTimer -= REPEAT_INTERVAL;
            }
        }
    } else {
        keyRepeatTimer = 0.0f;
    }

    int change = 0;
        if (triggerAction || (encoderTurn != 0)) {
            bool isVolumeCol = false;
            bool isFeedbackCol = false;
            bool isToggleCol = false;

            if (currentScreen == SCREEN_SYNTH) {
                const Track& volTrk = tracks[selectedTrack];
                isVolumeCol = (volTrk.engineType == ENGINE_SYNTH && synthGridCol == 3 && !TrackIsComb(volTrk) && !TrackIsFMPlus(volTrk)) ||
                              (synthGridCol == 11) ||
                              (TrackIsComb(volTrk) && synthGridRow == 2 && synthGridCol == 3) ||
                              (volTrk.engineType == ENGINE_SAMPLER && synthGridRow == 1 && synthGridCol == 12) ||
                              (volTrk.engineType == ENGINE_USB && synthGridCol == 1);
            }
            else if (currentScreen == SCREEN_TRACK_PARAMS) {
                // VOY is a toggle (1..4), but PRT (0..99) is a standard continuous range
                isToggleCol = (synthGridCol == 2 || (synthGridRow == 1 && synthGridCol == 4) || synthGridCol == 5 || synthGridCol == 8 || synthGridCol == 9);
                if (synthGridRow == 3 && synthGridCol == 4 && !isShiftDown) {
                    isToggleCol = true;
                }
            }
            else if (currentScreen == SCREEN_PLACEHOLDER) {
                isToggleCol = (tracks[selectedTrack].trackFxType == TRACK_FX_TAPE && synthGridCol == 1 && synthGridRow == 1);
            }
            else if (currentScreen == SCREEN_GLOBAL_FX) {
                isToggleCol = (synthGridCol == 4 && synthGridRow == 2);
            }

            if (encoderTurn != 0) {
                if (currentScreen == SCREEN_SYNTH && (isVolumeCol || isFeedbackCol)) {
                    change = encoderTurn * 5;
                } else {
                    change = encoderTurn;
                }
            } else if (currentScreen == SCREEN_SYNTH && (isVolumeCol || isFeedbackCol)) {
                if (IsKeyDown(KEY_RIGHT)) change = 5;
                if (IsKeyDown(KEY_LEFT))  change = -5;
            } else if (isToggleCol) {
                if (IsKeyDown(KEY_RIGHT) || IsKeyDown(KEY_UP)) change = 1;
                if (IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_DOWN))  change = -1;
            } else {
                if (IsKeyDown(KEY_RIGHT)) change = 1;
                if (IsKeyDown(KEY_LEFT))  change = -1;
                if (IsKeyDown(KEY_UP))    change = 10;
                if (IsKeyDown(KEY_DOWN))  change = -10;
            }
        }

        if (change == 0) return;

    Track& trk = tracks[selectedTrack];
    StepParams& sp = trk.steps[cursorStep].params;
    bool isStepLock = IsKeyDown(KEY_X) || encoderButton;

    // Ctrl + encoder: same delta on all 8 tracks. Ctrl + arrows stay page
    // nav. X / encoder click still lock the selected step only. USB capture
    // and the master FX page are not per-track.
    bool editAll = isCtrlDown && encoderTurn != 0 && !isStepLock
        && currentScreen != SCREEN_GLOBAL_FX
        && currentScreen != SCREEN_SEQ_1_4
        && currentScreen != SCREEN_SEQ_5_8;
    if (editAll && currentScreen == SCREEN_SYNTH && trk.engineType == ENGINE_USB && synthGridCol == 0)
        editAll = false;

    if (currentScreen != SCREEN_SEQ_1_4 && currentScreen != SCREEN_SEQ_5_8) {
        UiNoteParamEdit(CurrentFocusId(), editAll);
    }

    auto EditParam = [&](int& stepVal, int trackVal, int changeAmt, int minV, int maxV) {
        int base = (stepVal == -1) ? trackVal : stepVal;
        stepVal = std::clamp(base + changeAmt, minV, maxV);
    };

    auto SetTrk = [&](int Track::* member, int changeAmt, int minV, int maxV) {
        if (editAll) {
            for (int t = 0; t < 8; ++t)
                tracks[t].*member = std::clamp(tracks[t].*member + changeAmt, minV, maxV);
        } else {
            trk.*member = std::clamp(trk.*member + changeAmt, minV, maxV);
        }
    };

    auto ToggleTrk = [&](int Track::* member, int a, int b) {
        if (editAll) {
            for (int t = 0; t < 8; ++t)
                tracks[t].*member = (tracks[t].*member == a) ? b : a;
        } else {
            trk.*member = (trk.*member == a) ? b : a;
        }
    };

    auto WrapTrk = [&](int Track::* member, int changeAmt, int minV, int maxV) {
        auto wrap = [&](int& v) {
            int n = v + changeAmt;
            int span = maxV - minV + 1;
            while (n < minV) n += span;
            while (n > maxV) n -= span;
            v = n;
        };
        if (editAll) {
            for (int t = 0; t < 8; ++t) wrap(tracks[t].*member);
        } else {
            wrap(trk.*member);
        }
    };

    if (currentScreen == SCREEN_SYNTH) {
        if (trk.engineType == ENGINE_SAMPLER) {
            const int sampleAlgo = (isStepLock && sp.algorithm != -1) ? sp.algorithm : trk.algorithm;
            const bool editingGrain = sampleAlgo == ALGO_GRANULAR;
            if (synthGridRow == 1) {
                if (synthGridCol == 1) { if (isStepLock) EditParam(sp.sampleStart, trk.sampleStart, change, 0, 99); else SetTrk(&Track::sampleStart, change, 0, 99); }
                else if (synthGridCol == 2) { if (isStepLock) EditParam(sp.sampleLength, trk.sampleLength, change, 0, 99); else SetTrk(&Track::sampleLength, change, 0, 99); }
                else if (synthGridCol == 3 && editingGrain) { if (isStepLock) EditParam(sp.grainPitchScatter, trk.grainPitchScatter, change, 0, 99); else SetTrk(&Track::grainPitchScatter, change, 0, 99); }
                else if (synthGridCol == 4 && editingGrain) { if (isStepLock) EditParam(sp.grainSpray, trk.grainSpray, change, 0, 99); else SetTrk(&Track::grainSpray, change, 0, 99); }
                else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.loopStart, trk.loopStart, change, 0, 99); else SetTrk(&Track::loopStart, change, 0, 99); }
                else if (synthGridCol == 4) { if (isStepLock) EditParam(sp.loopEnd, trk.loopEnd, change, 0, 99); else SetTrk(&Track::loopEnd, change, 0, 99); }
                else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.attack, trk.attack, change, 0, 99); else SetTrk(&Track::attack, change, 0, 99); }
                else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.decay, trk.decay, change, 0, 99); else SetTrk(&Track::decay, change, 0, 99); }
                else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.sustain, trk.sustain, change, 0, 99); else SetTrk(&Track::sustain, change, 0, 99); }
                else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.release, trk.release, change, 0, 99); else SetTrk(&Track::release, change, 0, 99); }
                else if (synthGridCol == 9) { if (isStepLock) EditParam(sp.pitchSweepDepth, trk.pitchSweepDepth, change, 0, 99); else SetTrk(&Track::pitchSweepDepth, change, 0, 99); }
                else if (synthGridCol == 10){ if (isStepLock) EditParam(sp.pitchSweepTime, trk.pitchSweepTime, change, 0, 99); else SetTrk(&Track::pitchSweepTime, change, 0, 99); }
                else if (synthGridCol == 11){ if (isStepLock) EditParam(sp.bitRed, trk.bitRed, change, 0, 99); else SetTrk(&Track::bitRed, change, 0, 99); }
                else if (synthGridCol == 12){ if (isStepLock) EditParam(sp.volume, trk.volume, change, 0, 99); else SetTrk(&Track::volume, change, 0, 99); }
            }
            else if (synthGridRow == 2) {
                if (synthGridCol == 0 && editingGrain) {
                    if (isStepLock) EditParam(sp.grainDirection, trk.grainDirection, change, 0, 2);
                    else SetTrk(&Track::grainDirection, change, 0, 2);
                }
                else if (synthGridCol == 0) {
                    if (isStepLock) sp.sampleLoop = (sp.sampleLoop == -1) ? ((trk.sampleLoop == 0) ? 1 : 0) : ((sp.sampleLoop == 0) ? 1 : 0);
                    else            ToggleTrk(&Track::sampleLoop, 0, 1);
                }
                else if (synthGridCol == 1) {
                    if (isStepLock) EditParam(sp.sampleSlot, trk.sampleSlot, change, 0, 15);
                    else            SetTrk(&Track::sampleSlot, change, 0, 15);
                }
                else if (synthGridCol == 2) {
                    int effAlgo = (isStepLock && sp.algorithm != -1) ? sp.algorithm : trk.algorithm;
                    if (effAlgo == ALGO_SAMPLE) {
                        int baseSdiv = (isStepLock && sp.sliceDivisions != -1) ? sp.sliceDivisions : trk.sliceDivisions;
                        int newSdiv = baseSdiv;
                        if (change > 0)      newSdiv = std::clamp(baseSdiv * 2, 1, 64);
                        else if (change < 0) newSdiv = std::clamp(baseSdiv / 2, 1, 64);
                        if (isStepLock) sp.sliceDivisions = newSdiv;
                        else if (editAll) {
                            for (int t = 0; t < 8; ++t) {
                                int b = tracks[t].sliceDivisions;
                                if (change > 0)      tracks[t].sliceDivisions = std::clamp(b * 2, 1, 64);
                                else if (change < 0) tracks[t].sliceDivisions = std::clamp(b / 2, 1, 64);
                            }
                        } else {
                            trk.sliceDivisions = newSdiv;
                        }
                    }
                }
                else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.sampleTune, trk.sampleTune, change, -24, 24); else SetTrk(&Track::sampleTune, change, -24, 24); }
                else if (synthGridCol == 4) { if (isStepLock) EditParam(sp.fine2, trk.fine2, change, -99, 99); else SetTrk(&Track::fine2, change, -99, 99); }
                else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.grainPosition, trk.grainPosition, change, 0, 99); else SetTrk(&Track::grainPosition, change, 0, 99); }
                else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.grainSize, trk.grainSize, change, 0, 99); else SetTrk(&Track::grainSize, change, 0, 99); }
                else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.grainDensity, trk.grainDensity, change, 0, 99); else SetTrk(&Track::grainDensity, change, 0, 99); }
                else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.grainScatter, trk.grainScatter, change, 0, 99); else SetTrk(&Track::grainScatter, change, 0, 99); }
            }
        } else if (trk.engineType == ENGINE_USB) {
            if (synthGridCol == 0) {
                RefreshUsbCaptureDevices();
                int dir = (change > 0) ? 1 : ((change < 0) ? -1 : 0);
                if (dir != 0)
                    SetUsbCaptureIndex(GetUsbCaptureIndex() + dir);
            } else if (synthGridCol == 1) {
                if (isStepLock) EditParam(sp.masterVolume, trk.masterVolume, change, 0, 99);
                else SetTrk(&Track::masterVolume, change, 0, 99);
            }
        } else if (TrackIsFMPlus(trk)) {
            if (synthGridCol < 4) {
                const int engine = FMPlusIndex(trk.algorithm);
                const int param = (synthGridRow - 1) * 4 + synthGridCol;
                if (isStepLock) EditParam(sp.fmPlus[engine][param], trk.fmPlus[engine][param], change, 0, 127);
                else if (editAll) for (auto& target : tracks)
                    target.fmPlus[engine][param] = std::clamp(target.fmPlus[engine][param] + change, 0, 127);
                else trk.fmPlus[engine][param] = std::clamp(trk.fmPlus[engine][param] + change, 0, 127);
            } else if (synthGridRow == 1) {
                int StepParams::* const lock[] = {&StepParams::attack,&StepParams::decay,&StepParams::sustain,&StepParams::release};
                int Track::* const control[] = {&Track::attack,&Track::decay,&Track::sustain,&Track::release};
                const int i = synthGridCol - 4;
                if (i >= 0 && i < 4) {
                    if (isStepLock) EditParam(sp.*lock[i], trk.*control[i], change, 0, 99);
                    else SetTrk(control[i], change, 0, 99);
                }
            }
        } else if (TrackIsComb(trk)) {
            if (synthGridRow == 1) {
                if (synthGridCol == 0)      { if (isStepLock) EditParam(sp.morph, trk.morph, change, 0, 99); else SetTrk(&Track::morph, change, 0, 99); }
                else if (synthGridCol == 1) { if (isStepLock) EditParam(sp.coarse, trk.coarse, change, -96, 24); else SetTrk(&Track::coarse, change, -96, 24); }
                else if (synthGridCol == 2) { if (isStepLock) EditParam(sp.fmFeedback, trk.fmFeedback, change, 0, 99); else SetTrk(&Track::fmFeedback, change, 0, 99); }
                else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.morph2, trk.morph2, change, 0, 99); else SetTrk(&Track::morph2, change, 0, 99); }
                else if (synthGridCol == 4) { if (isStepLock) EditParam(sp.attack, trk.attack, change, 0, 99); else SetTrk(&Track::attack, change, 0, 99); }
                else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.decay, trk.decay, change, 0, 99); else SetTrk(&Track::decay, change, 0, 99); }
                else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.sustain, trk.sustain, change, 0, 99); else SetTrk(&Track::sustain, change, 0, 99); }
                else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.release, trk.release, change, 0, 99); else SetTrk(&Track::release, change, 0, 99); }
                else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.pitchSweepDepth, trk.pitchSweepDepth, change, 0, 99); else SetTrk(&Track::pitchSweepDepth, change, 0, 99); }
                else if (synthGridCol == 9) { if (isStepLock) EditParam(sp.pitchSweepTime, trk.pitchSweepTime, change, 0, 99); else SetTrk(&Track::pitchSweepTime, change, 0, 99); }
                else if (synthGridCol == 10){ if (isStepLock) EditParam(sp.bitRed, trk.bitRed, change, 0, 99); else SetTrk(&Track::bitRed, change, 0, 99); }
                else if (synthGridCol == 11){ if (isStepLock) EditParam(sp.masterVolume, trk.masterVolume, change, 0, 99); else SetTrk(&Track::masterVolume, change, 0, 99); }
            } else if (synthGridRow == 2) {
                if (synthGridCol == 0)      { if (isStepLock) EditParam(sp.volume2, trk.volume2, change, 0, 99); else SetTrk(&Track::volume2, change, 0, 99); }
                else if (synthGridCol == 1) { if (isStepLock) EditParam(sp.fine, trk.fine, change, 0, 99); else SetTrk(&Track::fine, change, 0, 99); }
                else if (synthGridCol == 2) { if (isStepLock) EditParam(sp.fine2, trk.fine2, change, 0, 99); else SetTrk(&Track::fine2, change, 0, 99); }
                else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.volume, trk.volume, change, 0, 99); else SetTrk(&Track::volume, change, 0, 99); }
                else if (synthGridCol == 4) { if (isStepLock) EditParam(sp.attack2, trk.attack2, change, 0, 99); else SetTrk(&Track::attack2, change, 0, 99); }
                else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.decay2, trk.decay2, change, 0, 99); else SetTrk(&Track::decay2, change, 0, 99); }
                else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.sustain2, trk.sustain2, change, 0, 99); else SetTrk(&Track::sustain2, change, 0, 99); }
                else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.release2, trk.release2, change, 0, 99); else SetTrk(&Track::release2, change, 0, 99); }
                else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.noiseAttack, trk.noiseAttack, change, 0, 99); else SetTrk(&Track::noiseAttack, change, 0, 99); }
                else if (synthGridCol == 9) { if (isStepLock) EditParam(sp.noiseHold, trk.noiseHold, change, 0, 99); else SetTrk(&Track::noiseHold, change, 0, 99); }
                else if (synthGridCol == 10){ if (isStepLock) EditParam(sp.noiseDecay, trk.noiseDecay, change, 0, 99); else SetTrk(&Track::noiseDecay, change, 0, 99); }
                else if (synthGridCol == 11){ if (isStepLock) EditParam(sp.noiseVolume, trk.noiseVolume, change, 0, 99); else SetTrk(&Track::noiseVolume, change, 0, 99); }
            }
        } else {
            if (synthGridRow == 1) {
                if (synthGridCol == 0)      { if (isStepLock) EditParam(sp.morph, trk.morph, change, 0, 99); else SetTrk(&Track::morph, change, 0, 99); }
                else if (synthGridCol == 1) { if (isStepLock) EditParam(sp.coarse, trk.coarse, change, -24, 24); else SetTrk(&Track::coarse, change, -24, 24); }
                else if (synthGridCol == 2) { if (isStepLock) EditParam(sp.fine, trk.fine, change, -99, 99); else SetTrk(&Track::fine, change, -99, 99); }
                else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.volume, trk.volume, change, 0, 99); else SetTrk(&Track::volume, change, 0, 99); }
                else if (synthGridCol == 4) { if (isStepLock) EditParam(sp.attack, trk.attack, change, 0, 99); else SetTrk(&Track::attack, change, 0, 99); }
                else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.decay, trk.decay, change, 0, 99); else SetTrk(&Track::decay, change, 0, 99); }
                else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.sustain, trk.sustain, change, 0, 99); else SetTrk(&Track::sustain, change, 0, 99); }
                else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.release, trk.release, change, 0, 99); else SetTrk(&Track::release, change, 0, 99); }
                else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.pitchSweepDepth, trk.pitchSweepDepth, change, 0, 99); else SetTrk(&Track::pitchSweepDepth, change, 0, 99); }
                else if (synthGridCol == 9) { if (isStepLock) EditParam(sp.pitchSweepTime, trk.pitchSweepTime, change, 0, 99); else SetTrk(&Track::pitchSweepTime, change, 0, 99); }
                else if (synthGridCol == 10){ if (isStepLock) EditParam(sp.fmFeedback, trk.fmFeedback, change, 0, 99); else SetTrk(&Track::fmFeedback, change, 0, 99); }
                else if (synthGridCol == 11){ if (isStepLock) EditParam(sp.masterVolume, trk.masterVolume, change, 0, 99); else SetTrk(&Track::masterVolume, change, 0, 99); }
            }
            else if (synthGridRow == 2) {
                if (synthGridCol == 0)      { if (isStepLock) EditParam(sp.morph2, trk.morph2, change, 0, 99); else SetTrk(&Track::morph2, change, 0, 99); }
                else if (synthGridCol == 1) {
                    const int editAlgo = isStepLock ? ResolveTrackAlgorithm(trk, sp) : trk.algorithm;
                    if (editAlgo == ALGO_CARRIER_MOD || editAlgo == ALGO_PERC) {
                        int baseC2 = (isStepLock && sp.coarse2 != -1) ? sp.coarse2 : trk.coarse2;
                        int newC2 = std::clamp(baseC2 + ((change > 0) ? 1 : ((change < 0) ? -1 : 0)), 0, 16);
                        if (isStepLock) sp.coarse2 = newC2;
                        else            SetTrk(&Track::coarse2, (change > 0) ? 1 : ((change < 0) ? -1 : 0), 0, 16);
                    } else if (editAlgo == ALGO_LATEX) {
                        if (isStepLock) EditParam(sp.coarse2, trk.coarse2, change, 0, 99);
                        else SetTrk(&Track::coarse2, change, 0, 99);
                    } else if (editAlgo == ALGO_PRISM) {
                        if (isStepLock) EditParam(sp.coarse2, trk.coarse2, change, -99, 99);
                        else SetTrk(&Track::coarse2, change, -99, 99);
                    } else if (editAlgo == ALGO_RUNG) {
                        if (isStepLock) EditParam(sp.coarse2, trk.coarse2, change, -96, 24);
                        else SetTrk(&Track::coarse2, change, -96, 24);
                    } else {
                        if (isStepLock) EditParam(sp.coarse2, trk.coarse2, change, -24, 24);
                        else            SetTrk(&Track::coarse2, change, -24, 24);
                    }
                }
                else if (synthGridCol == 2) {
                    const int low=(TrackIsPrism(trk)||TrackIsLatex(trk))?0:-99;
                    if (isStepLock) EditParam(sp.fine2, trk.fine2, change, low, 99);
                    else SetTrk(&Track::fine2, change, low, 99);
                }
                else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.volume2, trk.volume2, change, 0, 99); else SetTrk(&Track::volume2, change, 0, 99); }
                else if (synthGridCol == 4) { if (isStepLock) EditParam(sp.attack2, trk.attack2, change, 0, 99); else SetTrk(&Track::attack2, change, 0, 99); }
                else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.decay2, trk.decay2, change, 0, 99); else SetTrk(&Track::decay2, change, 0, 99); }
                else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.sustain2, trk.sustain2, change, 0, 99); else SetTrk(&Track::sustain2, change, 0, 99); }
                else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.release2, trk.release2, change, 0, 99); else SetTrk(&Track::release2, change, 0, 99); }
                else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.noiseAttack, trk.noiseAttack, change, 0, 99); else SetTrk(&Track::noiseAttack, change, 0, 99); }
                else if (synthGridCol == 9) { if (isStepLock) EditParam(sp.noiseHold, trk.noiseHold, change, 0, 99); else SetTrk(&Track::noiseHold, change, 0, 99); }
                else if (synthGridCol == 10){ if (isStepLock) EditParam(sp.noiseDecay, trk.noiseDecay, change, 0, 99); else SetTrk(&Track::noiseDecay, change, 0, 99); }
                else if (synthGridCol == 11){ if (isStepLock) EditParam(sp.noiseVolume, trk.noiseVolume, change, 0, 99); else SetTrk(&Track::noiseVolume, change, 0, 99); }
            }
        }
    }
    else if (currentScreen == SCREEN_TRACK_PARAMS) {
        if (synthGridRow == 1) {
            if (synthGridCol == 0)      { if (isStepLock) EditParam(sp.filterCutoff, trk.filterCutoff, change, 0, 99); else SetTrk(&Track::filterCutoff, change, 0, 99); }
            else if (synthGridCol == 1) { if (isStepLock) EditParam(sp.filterResonance, trk.filterResonance, change, 0, 99); else SetTrk(&Track::filterResonance, change, 0, 99); }
            else if (synthGridCol == 2) {
                int baseT = (isStepLock && sp.filterType != -1) ? sp.filterType : trk.filterType;
                int newT = baseT + change;
                if (newT < 0) newT = 4; if (newT > 4) newT = 0;
                if (isStepLock) sp.filterType = newT;
                else            WrapTrk(&Track::filterType, change, 0, 4);
            }
            else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.filterEnvDepth, trk.filterEnvDepth, change, 0, 99); else SetTrk(&Track::filterEnvDepth, change, 0, 99); }
            else if (synthGridCol == 4) {
                int baseW = (isStepLock && sp.lfo1Wave != -1) ? sp.lfo1Wave : trk.lfo1Wave;
                int newW = baseW + change;
                if (newW < 0) newW = 5; if (newW > 5) newW = 0;
                if (isStepLock) sp.lfo1Wave = newW;
                else            WrapTrk(&Track::lfo1Wave, change, 0, 5);
            }
            else if (synthGridCol == 5) { if (isStepLock) EditParam(sp.lfo1Speed, trk.lfo1Speed, change, 0, 99); else SetTrk(&Track::lfo1Speed, change, 0, 99); }
            else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.lfo1Depth, trk.lfo1Depth, change, 0, 99); else SetTrk(&Track::lfo1Depth, change, 0, 99); }
            else if (synthGridCol == 7) {
                int baseTrg = (isStepLock && sp.lfo1Trigger != -1) ? sp.lfo1Trigger : trk.lfo1Trigger;
                int newTrg = (baseTrg == 0) ? 1 : 0;
                if (isStepLock) sp.lfo1Trigger = newTrg;
                else            ToggleTrk(&Track::lfo1Trigger, 0, 1);
            }
            else if (synthGridCol == 8) {
                int baseSync = (isStepLock && sp.lfo1Sync != -1) ? sp.lfo1Sync : trk.lfo1Sync;
                int newSync = (baseSync == 0) ? 1 : 0;
                if (isStepLock) sp.lfo1Sync = newSync;
                else            ToggleTrk(&Track::lfo1Sync, 0, 1);
            }
        }
        else if (synthGridRow == 3) {
            if (synthGridCol == 0)      { if (isStepLock) EditParam(sp.filterAttack, trk.filterAttack, change, 0, 99); else SetTrk(&Track::filterAttack, change, 0, 99); }
            else if (synthGridCol == 1) { if (isStepLock) EditParam(sp.filterDecay, trk.filterDecay, change, 0, 99); else SetTrk(&Track::filterDecay, change, 0, 99); }
            else if (synthGridCol == 2) { if (isStepLock) EditParam(sp.filterSustain, trk.filterSustain, change, 0, 99); else SetTrk(&Track::filterSustain, change, 0, 99); }
            else if (synthGridCol == 3) { if (isStepLock) EditParam(sp.filterRelease, trk.filterRelease, change, 0, 99); else SetTrk(&Track::filterRelease, change, 0, 99); }
            else if (synthGridCol == 4) { // VOY & PRT Slot
                                // Both parameters require Shift combinations because Shift-less arrows navigate.
                                if (encoderTurn != 0) {
                                    // 1. ROTARY ENCODER: Turn normally to edit VOY, turn with Shift to edit PRT
                                    if (isShiftDown) {
                                        if (isStepLock) {
                                            int base = (sp.glideTime == -1) ? trk.glideTime : sp.glideTime;
                                            sp.glideTime = std::clamp(base + encoderTurn, 0, 99);
                                        } else {
                                            SetTrk(&Track::glideTime, encoderTurn, 0, 99);
                                        }
                                    } else {
                                        if (isStepLock) {
                                            int base = (sp.polyMode == -1) ? trk.polyMode : sp.polyMode;
                                            sp.polyMode = std::clamp(base + encoderTurn, 1, 4);
                                        } else {
                                            SetTrk(&Track::polyMode, encoderTurn, 1, 4);
                                        }
                                    }
                                }
                                else if (isShiftDown) {
                                    // 2. ARROW KEYS: Only process edits when Shift is held down
                                    bool pressUp = IsKeyDown(KEY_UP);
                                    bool pressDown = IsKeyDown(KEY_DOWN);
                                    bool pressRight = IsKeyDown(KEY_RIGHT);
                                    bool pressLeft = IsKeyDown(KEY_LEFT);

                                    if (pressUp || pressDown) {
                                        // Shift + Up/Down edits Voice limit (VOY: 1..4)
                                        int voyDir = pressUp ? 1 : -1;
                                        if (isStepLock) {
                                            int base = (sp.polyMode == -1) ? trk.polyMode : sp.polyMode;
                                            sp.polyMode = std::clamp(base + voyDir, 1, 4);
                                        } else {
                                            SetTrk(&Track::polyMode, voyDir, 1, 4);
                                        }
                                    }
                                    else if (pressRight || pressLeft) {
                                        // Shift + Left/Right edits Portamento Glide (PRT: 0..99)
                                        int prtDir = pressRight ? 1 : -1;
                                        if (isStepLock) {
                                            int base = (sp.glideTime == -1) ? trk.glideTime : sp.glideTime;
                                            sp.glideTime = std::clamp(base + prtDir, 0, 99);
                                        } else {
                                            SetTrk(&Track::glideTime, prtDir, 0, 99);
                                        }
                                    }
                                }
                            }
            else if (synthGridCol == 5) {
                int baseW2 = (isStepLock && sp.lfo2Wave != -1) ? sp.lfo2Wave : trk.lfo2Wave;
                int newW2 = baseW2 + change;
                if (newW2 < 0) newW2 = 5; if (newW2 > 5) newW2 = 0;
                if (isStepLock) sp.lfo2Wave = newW2;
                else            WrapTrk(&Track::lfo2Wave, change, 0, 5);
            }
            else if (synthGridCol == 6) { if (isStepLock) EditParam(sp.lfo2Speed, trk.lfo2Speed, change, 0, 99); else SetTrk(&Track::lfo2Speed, change, 0, 99); }
            else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.lfo2Depth, trk.lfo2Depth, change, 0, 99); else SetTrk(&Track::lfo2Depth, change, 0, 99); }
            else if (synthGridCol == 8) {
                int baseTrg2 = (isStepLock && sp.lfo2Trigger != -1) ? sp.lfo2Trigger : trk.lfo2Trigger;
                int newTrg2 = (baseTrg2 == 0) ? 1 : 0;
                if (isStepLock) sp.lfo2Trigger = newTrg2;
                else            ToggleTrk(&Track::lfo2Trigger, 0, 1);
            }
            else if (synthGridCol == 9) {
                int baseSync2 = (isStepLock && sp.lfo2Sync != -1) ? sp.lfo2Sync : trk.lfo2Sync;
                int newSync2 = (baseSync2 == 0) ? 1 : 0;
                if (isStepLock) sp.lfo2Sync = newSync2;
                else            ToggleTrk(&Track::lfo2Sync, 0, 1);
            }
        }
    }
    else if (currentScreen == SCREEN_PLACEHOLDER) {
        const bool tape = trk.trackFxType == TRACK_FX_TAPE;
        const bool comb = trk.trackFxType == TRACK_FX_COMB;
        const bool formant = trk.trackFxType == TRACK_FX_FORMANT;
        const bool reverb = trk.trackFxType == TRACK_FX_REVERB;
        if (synthGridRow == 1) {
            if (tape && synthGridCol == 0)      { if (isStepLock) EditParam(sp.tapeMemory, trk.tapeMemory, change, 0, 99); else SetTrk(&Track::tapeMemory, change, 0, 99); }
            else if (tape && synthGridCol == 1) { if (isStepLock) EditParam(sp.tapeHeads, trk.tapeHeads, change, 1, 4); else SetTrk(&Track::tapeHeads, change, 1, 4); }
            else if (tape && synthGridCol == 2) { if (isStepLock) EditParam(sp.tapeSpread, trk.tapeSpread, change, 0, 99); else SetTrk(&Track::tapeSpread, change, 0, 99); }
            else if (tape && synthGridCol == 3) { if (isStepLock) EditParam(sp.tapeSpeed, trk.tapeSpeed, change, 0, 99); else SetTrk(&Track::tapeSpeed, change, 0, 99); }
            else if (tape && synthGridCol == 4) { if (isStepLock) EditParam(sp.tapeTether, trk.tapeTether, change, 0, 99); else SetTrk(&Track::tapeTether, change, 0, 99); }
            else if (tape && synthGridCol == 5) { if (isStepLock) EditParam(sp.tapeDrift, trk.tapeDrift, change, 0, 99); else SetTrk(&Track::tapeDrift, change, 0, 99); }
            else if (tape && synthGridCol == 6) { if (isStepLock) EditParam(sp.tapeDriftRate, trk.tapeDriftRate, change, 0, 99); else SetTrk(&Track::tapeDriftRate, change, 0, 99); }
            else if (comb && synthGridCol == 0) { if (isStepLock) EditParam(sp.fxCombTune, trk.fxCombTune, change, 0, 99); else SetTrk(&Track::fxCombTune, change, 0, 99); }
            else if (comb && synthGridCol == 1) { if (isStepLock) EditParam(sp.fxCombFeedback, trk.fxCombFeedback, change, 0, 99); else SetTrk(&Track::fxCombFeedback, change, 0, 99); }
            else if (comb && synthGridCol == 2) { if (isStepLock) EditParam(sp.fxCombDamp, trk.fxCombDamp, change, 0, 99); else SetTrk(&Track::fxCombDamp, change, 0, 99); }
            else if (formant && synthGridCol == 0) { if (isStepLock) EditParam(sp.fxFormVowel, trk.fxFormVowel, change, 0, 99); else SetTrk(&Track::fxFormVowel, change, 0, 99); }
            else if (formant && synthGridCol == 1) { if (isStepLock) EditParam(sp.fxFormShift, trk.fxFormShift, change, 0, 99); else SetTrk(&Track::fxFormShift, change, 0, 99); }
            else if (formant && synthGridCol == 2) { if (isStepLock) EditParam(sp.fxFormReso, trk.fxFormReso, change, 0, 99); else SetTrk(&Track::fxFormReso, change, 0, 99); }
            else if (reverb && synthGridCol == 0) { if (isStepLock) EditParam(sp.fxVerbSize, trk.fxVerbSize, change, 0, 99); else SetTrk(&Track::fxVerbSize, change, 0, 99); }
            else if (reverb && synthGridCol == 1) { if (isStepLock) EditParam(sp.fxVerbDecay, trk.fxVerbDecay, change, 0, 99); else SetTrk(&Track::fxVerbDecay, change, 0, 99); }
            else if (reverb && synthGridCol == 2) { if (isStepLock) EditParam(sp.fxVerbDamp, trk.fxVerbDamp, change, 0, 99); else SetTrk(&Track::fxVerbDamp, change, 0, 99); }
            else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.reverbSend, trk.reverbSend, change, 0, 99); else SetTrk(&Track::reverbSend, change, 0, 99); }
            else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.delaySend, trk.delaySend, change, 0, 99); else SetTrk(&Track::delaySend, change, 0, 99); }
        }
        else if (synthGridRow == 3) {
            if (tape && synthGridCol == 0)      { if (isStepLock) EditParam(sp.tapeFeedback, trk.tapeFeedback, change, 0, 99); else SetTrk(&Track::tapeFeedback, change, 0, 99); }
            else if (tape && synthGridCol == 1) { if (isStepLock) EditParam(sp.tapeFbSpread, trk.tapeFbSpread, change, 0, 99); else SetTrk(&Track::tapeFbSpread, change, 0, 99); }
            else if (tape && synthGridCol == 2) { if (isStepLock) EditParam(sp.tapeFbSource, trk.tapeFbSource, change, 0, 99); else SetTrk(&Track::tapeFbSource, change, 0, 99); }
            else if (tape && synthGridCol == 3) { if (isStepLock) EditParam(sp.tapeFreeze, trk.tapeFreeze, change, 0, 99); else SetTrk(&Track::tapeFreeze, change, 0, 99); }
            else if (tape && synthGridCol == 4) { if (isStepLock) EditParam(sp.tapeSmearRate, trk.tapeSmearRate, change, 0, 99); else SetTrk(&Track::tapeSmearRate, change, 0, 99); }
            else if (tape && synthGridCol == 5) { if (isStepLock) EditParam(sp.tapeSmearSize, trk.tapeSmearSize, change, 0, 99); else SetTrk(&Track::tapeSmearSize, change, 0, 99); }
            else if (tape && synthGridCol == 6) { if (isStepLock) EditParam(sp.tapeMix, trk.tapeMix, change, 0, 99); else SetTrk(&Track::tapeMix, change, 0, 99); }
            else if (comb && synthGridCol == 0) { if (isStepLock) EditParam(sp.fxCombDrive, trk.fxCombDrive, change, 0, 99); else SetTrk(&Track::fxCombDrive, change, 0, 99); }
            else if (comb && synthGridCol == 1) { if (isStepLock) EditParam(sp.fxCombMix, trk.fxCombMix, change, 0, 99); else SetTrk(&Track::fxCombMix, change, 0, 99); }
            else if (formant && synthGridCol == 0) { if (isStepLock) EditParam(sp.fxFormDrive, trk.fxFormDrive, change, 0, 99); else SetTrk(&Track::fxFormDrive, change, 0, 99); }
            else if (formant && synthGridCol == 1) { if (isStepLock) EditParam(sp.fxFormMix, trk.fxFormMix, change, 0, 99); else SetTrk(&Track::fxFormMix, change, 0, 99); }
            else if (reverb && synthGridCol == 0) { if (isStepLock) EditParam(sp.fxVerbDiffuse, trk.fxVerbDiffuse, change, 0, 99); else SetTrk(&Track::fxVerbDiffuse, change, 0, 99); }
            else if (reverb && synthGridCol == 1) { if (isStepLock) EditParam(sp.fxVerbMix, trk.fxVerbMix, change, 0, 99); else SetTrk(&Track::fxVerbMix, change, 0, 99); }
            else if (synthGridCol == 7) { if (isStepLock) EditParam(sp.saturationSend, trk.saturationSend, change, 0, 99); else SetTrk(&Track::saturationSend, change, 0, 99); }
            else if (synthGridCol == 8) { if (isStepLock) EditParam(sp.autoPanSend, trk.autoPanSend, change, 0, 99); else SetTrk(&Track::autoPanSend, change, 0, 99); }
        }
    }
    else if (currentScreen == SCREEN_GLOBAL_FX) {
        if (synthGridRow == 1) {
            if (synthGridCol == 0)      { globalFX.reverbDecay = std::clamp(globalFX.reverbDecay + change, 0, 99); }
            else if (synthGridCol == 1) { globalFX.reverbSize = std::clamp(globalFX.reverbSize + change, 0, 99); }
            else if (synthGridCol == 2) { globalFX.satLevel = std::clamp(globalFX.satLevel + change, 0, 99); }
            else if (synthGridCol == 3) { globalFX.satSymmetry = std::clamp(globalFX.satSymmetry + change, 0, 99); }
            else if (synthGridCol == 4) { globalFX.delayTime = std::clamp(globalFX.delayTime + change, 0, 99); }
            else if (synthGridCol == 5) { globalFX.delayFeedback = std::clamp(globalFX.delayFeedback + change, 0, 99); }
            else if (synthGridCol == 6) { globalFX.autoPanTime = std::clamp(globalFX.autoPanTime + change, 0, 99); }
            else if (synthGridCol == 7) { globalFX.autoPanFeedback = std::clamp(globalFX.autoPanFeedback + change, 0, 99); }
        }
        else if (synthGridRow == 2) {
            if (synthGridCol == 0)      { globalFX.reverbPredelay = std::clamp(globalFX.reverbPredelay + change, 0, 99); }
            else if (synthGridCol == 1) { globalFX.reverbMix = std::clamp(globalFX.reverbMix + change, 0, 99); }
            else if (synthGridCol == 2) { globalFX.satOverdrive = std::clamp(globalFX.satOverdrive + change, 0, 99); }
            else if (synthGridCol == 3) { globalFX.satMix = std::clamp(globalFX.satMix + change, 0, 99); }
            else if (synthGridCol == 4) { globalFX.delayPingPong = (globalFX.delayPingPong == 0) ? 1 : 0; }
            else if (synthGridCol == 5) { globalFX.delayMix = std::clamp(globalFX.delayMix + change, 0, 99); }
            else if (synthGridCol == 6) { globalFX.autoPanWidth = std::clamp(globalFX.autoPanWidth + change, 0, 99); }
            else if (synthGridCol == 7) { globalFX.autoPanMix = std::clamp(globalFX.autoPanMix + change, 0, 99); }
        }
    }
}

// =========================================================================
// MAIN PROGRAM LOOP
// =========================================================================

int main() {
    InitWindow(WINDOW_WIDTH, WINDOW_HEIGHT, "8-Track Sequencer - Premium UI");
    if (!IsWindowReady()) {
        fprintf(stderr, "Failed to open display window (DISPLAY unset or X not ready).\n");
        return 1;
    }
    SetTargetFPS(60);

    RenderTexture2D oledScreen = LoadRenderTexture(OLED_WIDTH, OLED_HEIGHT);
    SetTextureFilter(oledScreen.texture, TEXTURE_FILTER_POINT);

    InitializeTracks();
    InitAudioEngine();
    InitMidi();
    InitOled();
    
#if defined(__linux__)
    std::thread encoderThread(runEncoderThread);
#endif
    
    // --- STARTUP BOOT ANIMATION STAGE ---
    bool playBootAnimation = true;
    int bootFrame = 0;

    while (playBootAnimation && !WindowShouldClose()) {
        usleep(83000); // stable ~12 FPS
        
        bootFrame++;
        if (bootFrame >= BOOT_FRAME_COUNT) {
            playBootAnimation = false;
        }

        CpuClearBackground(UI_BG);
        if (bootFrame < BOOT_FRAME_COUNT) {
            for (int r = 0; r < BOOT_ROWS; ++r) {
                for (int c = 0; c < BOOT_COLS; ++c) {
                    if (bootAnimationData[bootFrame][r][c] != 0) {
                        CpuDrawPixel(c, r, UI_ACTIVE);
                    }
                }
            }
        }

        UpdateTexture(oledScreen.texture, g_oledCPUPixels);
        UpdateOled(oledScreen);

        BeginDrawing();
            Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
            Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
            Vector2 origin = { 0.0f, 0.0f };
            DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
        EndDrawing();
    }
    
    // Time-based key repeat timers
    float keyRepeatTimer = 0.0f;
    float navRepeatTimer = 0.0f;
    float tempoRepeatTimer = 0.0f;
    float menuRepeatTimer = 0.0f;
    
    copiedStep = Step();
    hasCopiedStep = false;

    while (!WindowShouldClose()) {
        UiTickClock(GetFrameTime());
        PollUsbAudioDevice();
        bool blinkOn = UiBlink(UI_BLINK_PERIOD);

        // Detect Modifier Keys
        bool isCtrlDown = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) ||
                          IsKeyDown(KEY_LEFT_SUPER) || IsKeyDown(KEY_RIGHT_SUPER);

        int encoderTurn = 0;
        bool encoderButton = false;
        #if defined(__linux__)
        encoderTurn = g_encoderTurnQueue.exchange(0);
        encoderButton = g_encoderButtonState.load();
        g_hardwareEncoderClicked = encoderButton;
        #else
        g_hardwareEncoderClicked = false;
        #endif

        bool isShiftDown = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
                // Exclude Control modifier to prevent Ctrl+X step-popup triggers from writing parameter locks
                bool isAltDown = IsKeyDown(KEY_X) && !isCtrlDown;
                bool isAltHeld = IsKeyDown(KEY_X) && !isCtrlDown;
        
        #if defined(__linux__)
        if (isCtrlDown && isAltDown && IsKeyPressed(KEY_GRAVE)) {
            ShutdownOled();
            ShutdownAudioEngine();
            ShutdownMidi();
            std::cout << "[SYSTEM] Safe system shutdown initiated by keyboard..." << std::endl;
            system("sudo shutdown -h now");
        }
        #endif
        
        // --- GLOBAL ACTIVE PIANO KEYS STRING DETERMINATION ---
        std::string activeNotesString = "";
        int keysPressedCount = 0;
        if (liveKeyboardActive) {
            for (int i = 0; i < NUM_NOTES; ++i) {
                if (IsKeyDown(keyboardPiano[i].key)) {
                    if (keysPressedCount < 3) {
                        if (!activeNotesString.empty()) activeNotesString += " ";
                        activeNotesString += keyboardPiano[i].noteName;
                        keysPressedCount++;
                    } else if (keysPressedCount == 3) {
                        activeNotesString += "+";
                        keysPressedCount++;
                    }
                }
            }
        }

        // --- SMART TAB BUTTON MANAGER (MENU / SAFE SHUTDOWN) ---
                static float tabHoldTimer = 0.0f;
                static bool tabWasDown = false;

                if (IsKeyDown(KEY_TAB)) {
                    tabHoldTimer += GetFrameTime();
                    tabWasDown = true;

                    // Start showing visual countdown feedback after 1 second of holding
                    if (tabHoldTimer >= 1.0f) {
                        int remaining = 3 - (int)tabHoldTimer;
                        if (remaining < 1) remaining = 1;
                        
                        char shutBuf[64];
                        snprintf(shutBuf, sizeof(shutBuf), "SHUTDOWN IN %d...", remaining);
                        menuFeedback = shutBuf;
                    }
                    
                    // Trigger safe shutdown once held for a full 3 seconds
                    if (tabHoldTimer >= 3.0f) {
                        #if defined(__linux__)
                        // Unload all active hardware drivers cleanly to prevent card corruption
                        ShutdownOled();
                        ShutdownAudioEngine();
                        ShutdownMidi();
                        std::cout << "[SYSTEM] Safe system shutdown initiated by TAB hold..." << std::endl;
                        
                        // Instruct Linux to safely power down the Raspberry Pi
                        std::system("sudo shutdown -h now");
                        #else
                        menuFeedback = "MAC SHUTDOWN SIMULATED";
                        tabHoldTimer = 0.0f;
                        tabWasDown = false;
                        #endif
                    }
                } else {
                    if (tabWasDown) {
                        // Key was just released!
                        if (tabHoldTimer < 0.5f) {
                            // Short Press: Toggle the standard System Menu
                            systemMenuOpen = !systemMenuOpen;
                            systemMenuState = 0;
                            menuFeedback = systemMenuOpen ? "SYSTEM MENU OPEN" : "";
                        } else {
                            // Long Press aborted: Clear countdown and return to normal
                            menuFeedback = "";
                        }
                        tabHoldTimer = 0.0f;
                        tabWasDown = false;
                    }
                }
      
        // --- DIAGNOSTICS KEYBOARD INTERCEPT ---
        if (showDiagnostics) {
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER)) {
                showDiagnostics = false;
                menuFeedback = "DIAGNOSTICS CLOSED";
            }
            if (isCtrlDown && isShiftDown && IsKeyPressed(KEY_NINE)) {
                showDiagnostics = false;
                menuFeedback = "DIAGNOSTICS CLOSED";
            }
            if (IsKeyPressed(KEY_LEFT)) {
                if (g_midiManager && g_midiManager->isConnected()) {
                    g_midiManager->cyclePort(-1);
                    menuFeedback = "MIDI PORT PREVIOUS";
                }
            }
            if (IsKeyPressed(KEY_RIGHT)) {
                if (g_midiManager && g_midiManager->isConnected()) {
                    g_midiManager->cyclePort(1);
                    menuFeedback = "MIDI PORT NEXT";
                }
            }
            // Toggle internal ↔ external MIDI clock (UP or C)
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_C)) {
                const bool wasExt = g_useExternalMidiClock.load(std::memory_order_relaxed);
                if (!wasExt) {
                    // false → true: clear queued ticks, arm silence watchdog
                    g_externalMidiTicksQueued.store(0, std::memory_order_relaxed);
                    g_externalClockDisablePending.store(false, std::memory_order_relaxed);
                    {
                        using namespace std::chrono;
                        const uint64_t nowMs = (uint64_t)duration_cast<milliseconds>(
                            steady_clock::now().time_since_epoch()).count();
                        g_lastExternalClockMs.store(nowMs, std::memory_order_relaxed);
                    }
                    g_useExternalMidiClock.store(true, std::memory_order_relaxed);
                    menuFeedback = "CLK EXTERNAL";
                } else {
                    // true → false: pending disable so audio resets tick accumulator
                    g_externalMidiTicksQueued.store(0, std::memory_order_relaxed);
                    g_externalClockDisablePending.store(true, std::memory_order_release);
                    g_useExternalMidiClock.store(false, std::memory_order_relaxed);
                    menuFeedback = "CLK INTERNAL";
                }
            }

            CpuClearBackground(UI_BG);
            DrawHeaderRule();
            UIState state = {
                currentScreen, selectedTrack, cursorTrack, cursorStep,
                currentOctave, tempo, isPlaying, playhead,
                synthGridRow, synthGridCol, trackParamsGridCol,
                blinkOn, activeNotesString,
                systemMenuOpen, systemMenuCursor,
                menuFeedback,
                systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
            };
            DrawDiagnosticsScreen(state);

            UpdateTexture(oledScreen.texture, g_oledCPUPixels);
            UpdateOled(oledScreen);

            BeginDrawing();
                Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
                Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
                Vector2 origin = { 0.0f, 0.0f };
                DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
            EndDrawing();
            continue;
        }

        // --- MODAL POPUPS DISPATCH ---
                if (lfoPopupOpen) {
                    HandleLfoPopupInputs(encoderTurn, encoderButton, isShiftDown);
                    BeginTextureMode(oledScreen);
                        ClearBackground(UI_BG);
                        UIState state = {
                            currentScreen, selectedTrack, cursorTrack, cursorStep,
                            currentOctave, tempo, isPlaying, playhead,
                            synthGridRow, synthGridCol, trackParamsGridCol,
                            blinkOn, activeNotesString,
                            systemMenuOpen, systemMenuCursor,
                            menuFeedback,
                            systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
                        };
                        DrawFilterLfoPage(state);
                        DrawModulationPopup(state);
                    EndTextureMode();

                    // UPLOAD THE NEW CPU PIXELS TO THE GPU TEXTURE FOR MAC RENDER
                    UpdateTexture(oledScreen.texture, g_oledCPUPixels);

                    UpdateOled(oledScreen);
                    
                    BeginDrawing();
                        Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
                        Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
                        Vector2 origin = { 0.0f, 0.0f };
                        DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
                    EndDrawing();
                    continue;
                }

                if (enginePopupOpen) {
                    HandleEnginePopupInputs(encoderTurn, encoderButton, isShiftDown);
                    BeginTextureMode(oledScreen);
                        ClearBackground(UI_BG);
                        UIState state = {
                            currentScreen, selectedTrack, cursorTrack, cursorStep,
                            currentOctave, tempo, isPlaying, playhead,
                            synthGridRow, synthGridCol, trackParamsGridCol,
                            blinkOn, activeNotesString,
                            systemMenuOpen, systemMenuCursor,
                            menuFeedback,
                            systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
                        };
                        DrawActiveScreen(state);
                        DrawEnginePopup(state);
                    EndTextureMode();

                    UpdateTexture(oledScreen.texture, g_oledCPUPixels);
                    UpdateOled(oledScreen);

                    BeginDrawing();
                        Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
                        Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
                        Vector2 origin = { 0.0f, 0.0f };
                        DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
                    EndDrawing();
                    continue;
                }

        bool hubWasOpen = settingsHubOpen;
        int hubWasKind = settingsHubKind;

        if (isShiftDown && !isCtrlDown && IsKeyPressed(KEY_X) && !systemMenuOpen && !lfoPopupOpen && !enginePopupOpen) {
            if (settingsHubOpen && settingsHubKind == 0) {
                settingsHubOpen = false;
                activeStutterKey = -1;
                menuFeedback = "STEP / TRK CLOSED";
            } else {
                if (settingsHubOpen && settingsHubKind == 1) {
                    activeStutterKey = -1;
                }
                settingsHubOpen = true;
                settingsHubKind = 0;
                settingsHubTab = settingsHubSeqTab;
                settingsHubFocus = 0;
                menuFeedback = "STEP / TRK";
            }
        }

        if (isCtrlDown && IsKeyPressed(KEY_PERIOD) && !systemMenuOpen && !lfoPopupOpen && !enginePopupOpen) {
            if (settingsHubOpen && settingsHubKind == 1) {
                settingsHubOpen = false;
                activeStutterKey = -1;
                menuFeedback = "LIVE FX CLOSED";
            } else {
                if (settingsHubOpen && settingsHubKind == 0) {
                    settingsHubSeqTab = settingsHubTab;
                }
                settingsHubOpen = true;
                settingsHubKind = 1;
                settingsHubTab = 0;
                settingsHubFocus = 0;
                menuFeedback = "LIVE FX";
            }
        }

        if (settingsHubOpen && !systemMenuOpen) {
            if (hubWasOpen && settingsHubKind == hubWasKind) {
                HandleSettingsHubInputs(encoderTurn, encoderButton, isShiftDown);
            }
            if (settingsHubOpen) {
                BeginTextureMode(oledScreen);
                    ClearBackground(UI_BG);
                    UIState state = {
                        currentScreen, selectedTrack, cursorTrack, cursorStep,
                        currentOctave, tempo, isPlaying, playhead,
                        synthGridRow, synthGridCol, trackParamsGridCol,
                        blinkOn, activeNotesString,
                        systemMenuOpen, systemMenuCursor,
                        menuFeedback,
                        systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
                    };
                    DrawActiveScreen(state);
                    DrawSettingsHub(state);
                EndTextureMode();

                UpdateTexture(oledScreen.texture, g_oledCPUPixels);
                UpdateOled(oledScreen);

                BeginDrawing();
                    Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
                    Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
                    Vector2 origin = { 0.0f, 0.0f };
                    DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
                EndDrawing();
                continue;
            }
        }

        if (systemMenuOpen) {
            int menuDir = 0;
            bool triggerMenuNav = false;
            bool isUpDownHeld = IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN);
            if (isUpDownHeld) {
                if (menuRepeatTimer == 0.0f) {
                    triggerMenuNav = true;
                    menuRepeatTimer += GetFrameTime();
                } else {
                    menuRepeatTimer += GetFrameTime();
                    const float INITIAL_DELAY = 0.250f;
                    const float REPEAT_INTERVAL = 0.060f;
                    if (menuRepeatTimer >= INITIAL_DELAY) {
                        triggerMenuNav = true;
                        menuRepeatTimer -= REPEAT_INTERVAL;
                    }
                }

                if (triggerMenuNav) {
                    if (IsKeyDown(KEY_UP))    menuDir = -1;
                    if (IsKeyDown(KEY_DOWN))  menuDir = 1;
                }
            } else {
                menuRepeatTimer = 0.0f;
            }

            HandleSystemMenuInputs(menuDir, encoderTurn);
            if (!systemMenuOpen) {
                CpuClearBackground(UI_BG);
                DrawHeaderRule();
                UIState diagState = {
                    currentScreen, selectedTrack, cursorTrack, cursorStep,
                    currentOctave, tempo, isPlaying, playhead,
                    synthGridRow, synthGridCol, trackParamsGridCol,
                    blinkOn, activeNotesString,
                    systemMenuOpen, systemMenuCursor,
                    menuFeedback,
                    systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
                };
                DrawDiagnosticsScreen(diagState);
                UpdateTexture(oledScreen.texture, g_oledCPUPixels);
                UpdateOled(oledScreen);
                BeginDrawing();
                    Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
                    Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
                    Vector2 origin = { 0.0f, 0.0f };
                    DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
                EndDrawing();
                continue;
            }

            // --- DRAW TO CPU FRAMEBUFFER ---
            CpuClearBackground(UI_BG);
            DrawHeaderRule();

            UIState state = {
                currentScreen, selectedTrack, cursorTrack, cursorStep,
                currentOctave, tempo, isPlaying, playhead,
                synthGridRow, synthGridCol, trackParamsGridCol,
                blinkOn, activeNotesString,
                systemMenuOpen, systemMenuCursor,
                menuFeedback,
                systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
            };

            if (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8) DrawSequencerScreen(state);
            else if (currentScreen == SCREEN_SYNTH) DrawSynthScreen(state);
            else if (currentScreen == SCREEN_TRACK_PARAMS) DrawFilterLfoPage(state);
            else if (currentScreen == SCREEN_PLACEHOLDER) DrawPlaceholderPage(state);
            else if (currentScreen == SCREEN_GLOBAL_FX) DrawGlobalFXPage(state);

            if (lfoPopupOpen) DrawModulationPopup(state);
            DrawSystemMenu(state);

            UpdateTexture(oledScreen.texture, g_oledCPUPixels);
            UpdateOled(oledScreen);
            
            BeginDrawing();
                Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
                Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
                Vector2 origin = { 0.0f, 0.0f };
                DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
            EndDrawing();
            continue;
        }

        // --- GLOBAL LIVE KEYBOARD DISPATCH ---
        HandlePianoKeysInput(currentOctave);

        // --- GLOBAL KEY COMMAND PROCESSING ---
                if (IsActionKeyPressed()) {
                    // Check if we are selecting LFO rows on the parameters page to prevent play/stop triggers
                    bool isLfoRowSelected = (currentScreen == SCREEN_TRACK_PARAMS && (synthGridRow == 2 || synthGridRow == 4));

                    // Only toggle transport if we aren't in menus, popups, or selecting modal pages
                    if (!systemMenuOpen && !lfoPopupOpen && !enginePopupOpen && !settingsHubOpen && !isLfoRowSelected) {
                        isPlaying = !isPlaying;
                    }
                }

        // Delete Step (Backspace)
        if (IsKeyPressed(KEY_BACKSPACE) && !isShiftDown && !isCtrlDown) {
            bool isSequencerPage = (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8);
            if (isSequencerPage) {
                Step& step = tracks[selectedTrack].steps[cursorStep];
                step.note = -1;                  // Change empty string to -1 sentinel
                step.velocity = 0;
                // Removed step.condition = "";  // Deleted dead weight field
                step.retrigger = 0;
                step.microtiming = 0;
                step.params.reset();
                ChaosSyncSource(selectedTrack, cursorStep);
                menuFeedback = "STEP CLEARED";
            }
        }

        if (isShiftDown && !isCtrlDown) {
            // Shift + E: SOUND / FX picker (USB stays Shift+T on track 8)
            if (IsKeyPressed(KEY_E)) {
                const Track& trk = tracks[selectedTrack];
                enginePopupOpen = true;
                enginePopupTab = 0;
                g_enginePopupEncWasDown = true;
                fxPopupCursor = std::clamp(trk.trackFxType, (int)TRACK_FX_NONE, (int)TRACK_FX_REVERB);
                enginePopupCursor = (trk.engineType == ENGINE_USB)
                    ? LENG_DUAL_OSC
                    : LogicalEngineFrom(trk.engineType, trk.algorithm);
            }
            // Shift + T: track 8 USB bonus. Consume T so it does not play live F#.
            if (IsKeyPressed(KEY_T)) {
                if (selectedTrack == 7)
                    ToggleTrack8Usb();
            }
        }

        // --- TRACK MUTE / SOLO CONTROL ENGINE ---
        // 1. Unshifted M: Toggles mute on the currently selected active track
        if (IsKeyPressed(KEY_M) && !isShiftDown && !isCtrlDown) {
            tracks[selectedTrack].muted = !tracks[selectedTrack].muted;
            menuFeedback = tracks[selectedTrack].muted ? "TRACK MUTED" : "TRACK UNMUTED";
        }

        // 2. M + Modifiers + Keybed: Targeted Mute or Solo on any track
        if (IsKeyDown(KEY_M)) {
            int targetTrk = -1;
            if (IsKeyPressed(KEY_A))      targetTrk = 0;
            else if (IsKeyPressed(KEY_S)) targetTrk = 1;
            else if (IsKeyPressed(KEY_D)) targetTrk = 2;
            else if (IsKeyPressed(KEY_F)) targetTrk = 3;
            else if (IsKeyPressed(KEY_G)) targetTrk = 4;
            else if (IsKeyPressed(KEY_H)) targetTrk = 5;
            else if (IsKeyPressed(KEY_J)) targetTrk = 6;
            else if (IsKeyPressed(KEY_K)) targetTrk = 7;

            if (targetTrk >= 0) {
                if (isShiftDown) {
                    // M + Shift + Track Key: Mute/Unmute target
                    tracks[targetTrk].muted = !tracks[targetTrk].muted;
                    menuFeedback = tracks[targetTrk].muted ? "TRACK MUTED" : "TRACK UNMUTED";
                }
                else if (isCtrlDown) {
                    // M + Ctrl + Track Key: Solo target track
                    bool isAnyOtherUnmuted = false;
                    for (int t = 0; t < 8; ++t) {
                        if (t != targetTrk && !tracks[t].muted) {
                            isAnyOtherUnmuted = true;
                            break;
                        }
                    }
                    if (isAnyOtherUnmuted) {
                        for (int t = 0; t < 8; ++t) {
                            tracks[t].muted = (t != targetTrk);
                        }
                        menuFeedback = "TRACK SOLO ACTIVE";
                    } else {
                        for (int t = 0; t < 8; ++t) {
                            tracks[t].muted = false;
                        }
                        menuFeedback = "ALL TRACKS UNMUTED";
                    }
                }
            }
        }

        // --- PATTERN SWAPPING (Ctrl + ASDFGHJK) ---
        int targetPattern = -1;
        if (isCtrlDown && !IsKeyDown(KEY_M)) {
            if (IsKeyPressed(KEY_A))      targetPattern = 0;
            else if (IsKeyPressed(KEY_S)) targetPattern = 1;
            else if (IsKeyPressed(KEY_D)) targetPattern = 2;
            else if (IsKeyPressed(KEY_F)) targetPattern = 3;
            else if (IsKeyPressed(KEY_G)) targetPattern = 4;
            else if (IsKeyPressed(KEY_H)) targetPattern = 5;
            else if (IsKeyPressed(KEY_J)) targetPattern = 6;
            else if (IsKeyPressed(KEY_K)) targetPattern = 7;
        }

        if (targetPattern >= 0) {
            queuedPattern = targetPattern;
            menuFeedback = "PATTERN QUEUED";
        }

        // --- TRACK NAVIGATION (Shift + ASDFGHJK) ---
        int trackKeyTriggered = -1;
        if (isShiftDown && !IsKeyDown(KEY_M) && !isCtrlDown) {
            if (IsKeyPressed(KEY_A))      trackKeyTriggered = 0;
            else if (IsKeyPressed(KEY_S)) trackKeyTriggered = 1;
            else if (IsKeyPressed(KEY_D)) trackKeyTriggered = 2;
            else if (IsKeyPressed(KEY_F)) trackKeyTriggered = 3;
            else if (IsKeyPressed(KEY_G)) trackKeyTriggered = 4;
            else if (IsKeyPressed(KEY_H)) trackKeyTriggered = 5;
            else if (IsKeyPressed(KEY_J)) trackKeyTriggered = 6;
            else if (IsKeyPressed(KEY_K)) trackKeyTriggered = 7;
        }

        if (trackKeyTriggered >= 0) {
            selectedTrack = trackKeyTriggered;
            cursorTrack = trackKeyTriggered % 4;

            if (trackKeyTriggered < 4) {
                if (currentScreen == SCREEN_SEQ_5_8) {
                    currentScreen = SCREEN_SEQ_1_4;
                    activeScreenRow = 0;
                }
            } else {
                if (currentScreen == SCREEN_SEQ_1_4) {
                    currentScreen = SCREEN_SEQ_5_8;
                    activeScreenRow = 1;
                }
            }
        }

        // X modifies the clear gesture to affect only the selected step.
        if (IsKeyPressed(KEY_BACKSPACE) && isShiftDown && !isCtrlDown)
            ClearShiftBackspace(IsKeyDown(KEY_X));

        // Octave modification via Comma/Period (Only un-shifted)
        if (!isCtrlDown && !isShiftDown) {
            if (IsKeyPressed(KEY_COMMA)) {
                currentOctave--;
                if (currentOctave < 0) currentOctave = 0;
            }
            if (IsKeyPressed(KEY_PERIOD)) {
                currentOctave++;
                if (currentOctave > 8) currentOctave = 8;
            }
        }

        // --- CLIPBOARD COMMANDS (Ctrl+C to Copy, Shift+C to Paste) ---
        if (isCtrlDown) {
            if (IsKeyPressed(KEY_C)) {
                int activeTrack = (currentScreen == SCREEN_SEQ_5_8) ? cursorTrack + 4 : cursorTrack;
                copiedStep = tracks[activeTrack].steps[cursorStep];
                hasCopiedStep = true;
                menuFeedback = "STEP COPIED";
            }
        }
        
        if (isShiftDown && IsKeyPressed(KEY_C)) {
            if (hasCopiedStep) {
                int activeTrack = (currentScreen == SCREEN_SEQ_5_8) ? cursorTrack + 4 : cursorTrack;
                tracks[activeTrack].steps[cursorStep] = copiedStep;
                ChaosSyncSource(activeTrack, cursorStep);
                menuFeedback = "STEP PASTED";
            }
        }

        // BPM Tempo increments (Shift + Comma/Period)
        if (!isCtrlDown && isShiftDown) {
            double deltaTempo = 0.0;
            bool triggerTempo = false;
            bool isTempoKeyDown = IsKeyDown(KEY_COMMA) || IsKeyDown(KEY_PERIOD);

            if (isTempoKeyDown) {
                if (tempoRepeatTimer == 0.0f) {
                    triggerTempo = true;
                    tempoRepeatTimer += GetFrameTime();
                } else {
                    tempoRepeatTimer += GetFrameTime();
                    const float INITIAL_DELAY = 0.30f;
                    const float REPEAT_INTERVAL = 0.08f;
                    if (tempoRepeatTimer >= INITIAL_DELAY) {
                        triggerTempo = true;
                        tempoRepeatTimer -= REPEAT_INTERVAL;
                    }
                }
            } else {
                tempoRepeatTimer = 0.0f;
            }

            if (triggerTempo) {
                if (IsKeyDown(KEY_PERIOD)) deltaTempo = 1.0;
                if (IsKeyDown(KEY_COMMA))  deltaTempo = -1.0;

                // Hold Alt (X) alongside Shift to jump by 10 BPM
                if (isAltHeld) {
                    deltaTempo *= 10.0;
                }
                tempo += deltaTempo;
                if (tempo < 20.0)   tempo = 20.0;
                if (tempo > 300.0)  tempo = 300.0;
            }
        }

        // Polyphonic Live step disperser
        if (liveKeyboardActive && !isCtrlDown && (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8)) {
                   bool anyKeyPressed = false;
                   for (int i = 0; i < NUM_NOTES; ++i) {
                       if (IsKeyPressed(keyboardPiano[i].key)) {
                           anyKeyPressed = true;
                           break;
                       }
                   }

                   if (anyKeyPressed) {
                       std::vector<NoteBinding> heldNotes;
                       for (int i = 0; i < NUM_NOTES; ++i) {
                           if (IsKeyDown(keyboardPiano[i].key)) {
                               heldNotes.push_back(keyboardPiano[i]);
                           }
                       }

                       int notesToDisperse = std::min((int)heldNotes.size(), 4);
                       for (int n = 0; n < notesToDisperse; ++n) {
                           std::string noteName = heldNotes[n].noteName;
                           int octaveToUse = currentOctave;
                           
                           if (noteName == "C+") {
                               noteName = "C";
                               octaveToUse = currentOctave + 1;
                               if (octaveToUse > 8) octaveToUse = 8;
                           }
                           
                           std::string noteStr = noteName + std::to_string(octaveToUse);
                           int trackOffset = (currentScreen == SCREEN_SEQ_5_8) ? 4 : 0;
                           int targetTrack = trackOffset + ((cursorTrack + n) % 4);
                           
                           // Translate string notation to MIDI numbers on keypress
                           int midiNote = MaybeSnapMidi(NoteToMidi(noteStr), targetTrack);
                           tracks[targetTrack].steps[cursorStep].note = (int8_t)midiNote;
                           tracks[targetTrack].steps[cursorStep].velocity = 3;
                           ChaosSyncSource(targetTrack, cursorStep);
                       }
                   }
               }

        // Ctrl + Shift + 9 (or Cmd + Shift + 9) to toggle the Diagnostics screen
        if (isCtrlDown && isShiftDown && IsKeyPressed(KEY_NINE)) {
            showDiagnostics = !showDiagnostics;
            menuFeedback = showDiagnostics ? "DIAGNOSTICS OPEN" : "DIAGNOSTICS CLOSED";
        }
        
        // Shift + Navigations
        if (isShiftDown && !isCtrlDown) {
            bool triggerAction = false;
            bool anyEditKeyDown = IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) ||
                                  IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);

            if (anyEditKeyDown) {
                if (keyRepeatTimer == 0.0f) {
                    triggerAction = true;
                    keyRepeatTimer += GetFrameTime();
                } else {
                    keyRepeatTimer += GetFrameTime();
                    const float INITIAL_DELAY = 0.30f;
                    const float REPEAT_INTERVAL = 0.08f;
                    if (keyRepeatTimer >= INITIAL_DELAY) {
                        triggerAction = true;
                        keyRepeatTimer -= REPEAT_INTERVAL;
                    }
                }
            } else {
                keyRepeatTimer = 0.0f;
            }

            int activeTrack = (currentScreen == SCREEN_SEQ_5_8) ? cursorTrack + 4 : cursorTrack;
            Step& step = tracks[activeTrack].steps[cursorStep];
            bool isAltHeld = IsKeyDown(KEY_X);

            // Locate transposition triggers (Shift + Up/Down or Encoder Turn) inside main's loop:
                        if ((triggerAction || (encoderTurn != 0)) && !isAltHeld && (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8)) {
                            int8_t noteBefore = step.note;
                            int velBefore = step.velocity;
                            int keyRoot = ResolveTrackKeyRoot(activeTrack);
                            int keyLock = ResolveTrackKeyLock(activeTrack);
                            if (encoderTurn != 0 && !encoderButton) {
                                int8_t curNote = step.note;
                                if (curNote == -1) {
                                    step.note = DefaultStepNote(activeTrack);
                                    step.velocity = 3;
                                } else {
                                    step.note = (int8_t)StepMidiInScale(curNote, keyRoot, encoderTurn, keyLock);
                                }
                            } else {
                                if (IsKeyDown(KEY_UP)) {
                                    int8_t curNote = step.note;
                                    if (curNote == -1) {
                                        step.note = DefaultStepNote(activeTrack);
                                        step.velocity = 3;
                                    } else {
                                        step.note = (int8_t)StepMidiInScale(curNote, keyRoot, 1, keyLock);
                                    }
                                }
                                if (IsKeyDown(KEY_DOWN)) {
                                    int8_t curNote = step.note;
                                    if (curNote == -1) {
                                        step.note = DefaultStepNote(activeTrack);
                                        step.velocity = 3;
                                    } else {
                                        step.note = (int8_t)StepMidiInScale(curNote, keyRoot, -1, keyLock);
                                    }
                                }
                            }
                            
                            int velocityChange = 0;
                            if (encoderTurn != 0 && encoderButton) {
                                velocityChange = (encoderTurn > 0) ? 1 : -1;
                            } else if (IsKeyDown(KEY_RIGHT)) {
                                velocityChange = 1;
                            } else if (IsKeyDown(KEY_LEFT)) {
                                velocityChange = -1;
                            }

                            if (velocityChange != 0) {
                                int v = step.velocity + velocityChange;
                                if (v > 3) v = 3;
                                if (v < 0) v = 0;
                                step.velocity = v;
                                if (v > 0 && step.note == -1) {
                                    step.note = DefaultStepNote(activeTrack);
                                }
                            }

                            if (step.note != noteBefore || step.velocity != velBefore) {
                                // Mirror into the chaos source so the edit
                                // survives the next regeneration.
                                ChaosSyncSource(activeTrack, cursorStep);
                                UiNoteParamEdit(CurrentFocusId());
                            }
                        }
        }

        // --- MANAGE GRID PARAMETER CONTROLS ---
        ClampSynthGridOnSynthPage();
        HandleParameterEditingInput(encoderTurn, encoderButton, isShiftDown, isCtrlDown, GetFrameTime());

        // --- NAVIGATION INTERCEPT FOR SCREENS (Ctrl + Keys) ---
        if (isCtrlDown) {
            if (IsKeyPressed(KEY_RIGHT)) {
                if (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8) currentScreen = SCREEN_SYNTH;
                else if (currentScreen == SCREEN_SYNTH) currentScreen = SCREEN_TRACK_PARAMS;
                else if (currentScreen == SCREEN_TRACK_PARAMS) currentScreen = SCREEN_PLACEHOLDER;
                else if (currentScreen == SCREEN_PLACEHOLDER) currentScreen = SCREEN_GLOBAL_FX;
            }
            if (IsKeyPressed(KEY_LEFT)) {
                if (currentScreen == SCREEN_GLOBAL_FX) currentScreen = SCREEN_PLACEHOLDER;
                else if (currentScreen == SCREEN_PLACEHOLDER) currentScreen = SCREEN_TRACK_PARAMS;
                else if (currentScreen == SCREEN_TRACK_PARAMS) currentScreen = SCREEN_SYNTH;
                else if (currentScreen == SCREEN_SYNTH) {
                    if (selectedTrack >= 4) currentScreen = SCREEN_SEQ_5_8;
                    else currentScreen = SCREEN_SEQ_1_4;
                }
            }
            if (IsKeyPressed(KEY_DOWN)) {
                if (currentScreen == SCREEN_SEQ_1_4) {
                    currentScreen = SCREEN_SEQ_5_8;
                    activeScreenRow = 1;
                } else if (currentScreen == SCREEN_SYNTH || currentScreen == SCREEN_TRACK_PARAMS || currentScreen == SCREEN_PLACEHOLDER) {
                    selectedTrack = (selectedTrack + 1) % 8;
                    cursorTrack = selectedTrack % 4;
                }
            }
            if (IsKeyPressed(KEY_UP)) {
                if (currentScreen == SCREEN_SEQ_5_8) {
                    currentScreen = SCREEN_SEQ_1_4;
                    activeScreenRow = 0;
                } else if (currentScreen == SCREEN_SYNTH || currentScreen == SCREEN_TRACK_PARAMS || currentScreen == SCREEN_PLACEHOLDER) {
                    selectedTrack = (selectedTrack - 1 + 8) % 8;
                    cursorTrack = selectedTrack % 4;
                }
            }
        }
        else if (!isShiftDown) {
            bool anyNavKeyDown = IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN) ||
                                 IsKeyDown(KEY_LEFT) || IsKeyDown(KEY_RIGHT);
            bool triggerNav = false;

            if (anyNavKeyDown) {
                if (navRepeatTimer == 0.0f) {
                    triggerNav = true;
                    navRepeatTimer += GetFrameTime();
                } else {
                    navRepeatTimer += GetFrameTime();
                    const float INITIAL_DELAY = 0.25f;
                    const float REPEAT_INTERVAL = 0.06f;
                    if (navRepeatTimer >= INITIAL_DELAY) {
                        triggerNav = true;
                        navRepeatTimer -= REPEAT_INTERVAL;
                    }
                }
            } else {
                navRepeatTimer = 0.0f;
            }

            if (currentScreen == SCREEN_SEQ_1_4 || currentScreen == SCREEN_SEQ_5_8) {
                if (triggerNav) {
                    if (IsKeyDown(KEY_UP))    cursorTrack = (cursorTrack - 1 + 4) % 4;
                    if (IsKeyDown(KEY_DOWN))  cursorTrack = (cursorTrack + 1) % 4;
                    
                    if (IsKeyDown(KEY_LEFT)) {
                        MoveStepCursor(-1);
                    }
                    if (IsKeyDown(KEY_RIGHT)) {
                        MoveStepCursor(1);
                    }
                }

                if (currentScreen == SCREEN_SEQ_1_4) {
                    selectedTrack = cursorTrack;
                } else if (currentScreen == SCREEN_SEQ_5_8) {
                    selectedTrack = cursorTrack + 4;
                }
            }
            else if (currentScreen == SCREEN_SYNTH) {
                if (triggerNav) {
                    bool isAltHeld = IsKeyDown(KEY_X) && !isShiftDown && !isCtrlDown;
                    if (isAltHeld) {
                        if (IsKeyDown(KEY_LEFT))  MoveStepCursor(-1);
                        if (IsKeyDown(KEY_RIGHT)) MoveStepCursor(1);
                    } else {
                        if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN)) NavigateSynthGrid(1, 0);
                        if (IsKeyDown(KEY_LEFT)) NavigateSynthGrid(0, -1);
                        if (IsKeyDown(KEY_RIGHT)) NavigateSynthGrid(0, 1);
                    }
                }
            }
            else if (currentScreen == SCREEN_TRACK_PARAMS) {
                            if (IsActionKeyPressed()) {
                                if (synthGridRow == 2) {
                                    OpenLfoPopup(0, encoderButton);
                                } else if (synthGridRow == 4) {
                                    OpenLfoPopup(1, encoderButton);
                                }
                            }

                if (triggerNav) {
                    bool isAltHeld = IsKeyDown(KEY_X) && !isShiftDown && !isCtrlDown;
                    if (isAltHeld) {
                        if (IsKeyDown(KEY_LEFT))  MoveStepCursor(-1);
                        if (IsKeyDown(KEY_RIGHT)) MoveStepCursor(1);
                    } else {
                        if (IsKeyDown(KEY_UP)) {
                            synthGridRow--;
                            if (synthGridRow < 1) synthGridRow = 4;
                        }
                        if (IsKeyDown(KEY_DOWN)) {
                            synthGridRow++;
                            if (synthGridRow > 4) synthGridRow = 1;
                        }
                        if (IsKeyDown(KEY_LEFT)) {
                            synthGridCol--;
                            int maxCol = (synthGridRow == 3) ? 9 : 8;
                            if (synthGridCol < 0) synthGridCol = maxCol;
                        }
                        if (IsKeyDown(KEY_RIGHT)) {
                            synthGridCol++;
                            int maxCol = (synthGridRow == 3) ? 9 : 8;
                            if (synthGridCol > maxCol) synthGridCol = 0;
                        }
                    }
                }
            }
            else if (currentScreen == SCREEN_PLACEHOLDER) {
                if (triggerNav) {
                    bool isAltHeld = IsKeyDown(KEY_X) && !isShiftDown && !isCtrlDown;
                    if (isAltHeld) {
                        if (IsKeyDown(KEY_LEFT))  MoveStepCursor(-1);
                        if (IsKeyDown(KEY_RIGHT)) MoveStepCursor(1);
                    } else {
                        if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN)) NavigateTrackFxGrid(1, 0);
                        if (IsKeyDown(KEY_LEFT)) NavigateTrackFxGrid(0, -1);
                        if (IsKeyDown(KEY_RIGHT)) NavigateTrackFxGrid(0, 1);
                    }
                }
            }
            else if (currentScreen == SCREEN_GLOBAL_FX) {
                if (triggerNav) {
                    bool isAltHeld = IsKeyDown(KEY_X) && !isShiftDown && !isCtrlDown;
                    if (isAltHeld) {
                        if (IsKeyDown(KEY_LEFT))  MoveStepCursor(-1);
                        if (IsKeyDown(KEY_RIGHT)) MoveStepCursor(1);
                    } else {
                        if (IsKeyDown(KEY_UP) || IsKeyDown(KEY_DOWN)) {
                            synthGridRow = (synthGridRow == 1) ? 2 : 1;
                        }
                        if (IsKeyDown(KEY_LEFT)) {
                            synthGridCol--;
                            if (synthGridCol < 0) synthGridCol = 7;
                        }
                        if (IsKeyDown(KEY_RIGHT)) {
                            synthGridCol++;
                            if (synthGridCol > 7) synthGridCol = 0;
                        }
                    }
                }
            }
        }

        if (currentScreen == SCREEN_PLACEHOLDER) ClampTrackFxGrid();

        // Track/step/algorithm changes can shrink the visible engine controls.
        ClampSynthGridOnSynthPage();

        // --- DRAW VIRTUAL OLED FRAMEBUFFER ---
        CpuClearBackground(UI_BG);
        DrawHeaderRule();

        UIState state = {
            currentScreen, selectedTrack, cursorTrack, cursorStep,
            currentOctave, tempo, isPlaying, playhead,
            synthGridRow, synthGridCol, trackParamsGridCol,
            blinkOn, activeNotesString,
            systemMenuOpen, systemMenuCursor,
            menuFeedback,
            systemMenuState, fileBrowserCursor, g_typingBuffer.c_str(), g_typingCursor
        };

        // Focus captures are only trusted for the frame they arrive in.
        UiBeginFocusCapture();
        DrawActiveScreen(state);
        if (enginePopupOpen)
            DrawEnginePopup(state);

        // Keep numeric feedback available while editing the single-screen grid.
        DrawEditOverlay(CurrentFocusId());

        UpdateTexture(oledScreen.texture, g_oledCPUPixels);
        UpdateOled(oledScreen);

        // --- DESKTOP RAYLIB RENDERING STAGE ---
        BeginDrawing();
            
            Rectangle sourceRec = { 0.0f, 0.0f, (float)oledScreen.texture.width, (float)oledScreen.texture.height };
            Rectangle destRec = { 0.0f, 0.0f, (float)WINDOW_WIDTH, (float)WINDOW_HEIGHT };
            Vector2 origin = { 0.0f, 0.0f };
            DrawTexturePro(oledScreen.texture, sourceRec, destRec, origin, 0.0f, WHITE);
        EndDrawing();
    }

    ShutdownAudioEngine();
    ShutdownMidi();
    ShutdownOled();
    UnloadRenderTexture(oledScreen);
    CloseWindow();

#if defined(__linux__)
    g_encoderThreadRunning = false;
    if (encoderThread.joinable()) {
        encoderThread.join();
    }
#endif

    return 0;
}
