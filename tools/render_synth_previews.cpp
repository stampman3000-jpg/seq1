// Standalone, deterministic raster harness for the 256x64 synth screen.
// Build against the project's existing object files (omit main.cpp.o).
#include "Globals.hpp"
#include "UI_Draw.hpp"
#include "UI_Screens.hpp"

#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

struct Preview {
    std::string name;
    std::array<Color, OLED_WIDTH * OLED_HEIGHT> pixels;
};

static bool SavePixels(const Color* pixels, int width, int height, const fs::path& path) {
    Image image{};
    image.data = const_cast<Color*>(pixels);
    image.width = width;
    image.height = height;
    image.mipmaps = 1;
    image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return ExportImage(image, path.string().c_str());
}

static int FocusId(const UIState& state) {
    return static_cast<int>(state.currentScreen) * 100000 + state.selectedTrack * 1000
         + state.synthGridRow * 100 + state.synthGridCol * 10 + state.trackParamsGridCol;
}

static Preview Render(const std::string& name, UIState& state, bool showEditReadout = false) {
    UiBeginFocusCapture();
    CpuClearBackground(UI_BG);
    DrawHeaderRule();
    DrawSynthScreen(state);
    if (showEditReadout) {
        UiNoteParamEdit(FocusId(state));
        DrawEditOverlay(FocusId(state));
    }
    Preview result{name, {}};
    std::copy(std::begin(g_oledCPUPixels), std::end(g_oledCPUPixels), result.pixels.begin());
    return result;
}

static bool SaveContactSheet(const std::vector<Preview>& previews, const fs::path& path) {
    constexpr int scale = 2;
    constexpr int labelHeight = 14;
    constexpr int columns = 3;
    constexpr int tileWidth = OLED_WIDTH * scale;
    constexpr int tileHeight = OLED_HEIGHT * scale + labelHeight;
    const int rows = (static_cast<int>(previews.size()) + columns - 1) / columns;
    std::vector<Color> sheet(columns * tileWidth * rows * tileHeight, UI_BG);
    const int sheetWidth = columns * tileWidth;
    for (size_t i = 0; i < previews.size(); ++i) {
        const int ox = static_cast<int>(i % columns) * tileWidth;
        const int oy = static_cast<int>(i / columns) * tileHeight;

        // Use the UI's own 5x5 font for labels in the sheet header.
        CpuClearBackground(UI_BG);
        Draw5x5String(previews[i].name.c_str(), 2, 3, UI_VALUE);
        for (int y = 0; y < labelHeight; ++y)
            for (int x = 0; x < tileWidth; ++x)
                sheet[(oy + y) * sheetWidth + ox + x] = g_oledCPUPixels[(y % OLED_HEIGHT) * OLED_WIDTH + (x / scale)];

        for (int y = 0; y < OLED_HEIGHT; ++y) {
            for (int x = 0; x < OLED_WIDTH; ++x) {
                const Color c = previews[i].pixels[y * OLED_WIDTH + x];
                const int dx = ox + x * scale;
                const int dy = oy + labelHeight + y * scale;
                sheet[dy * sheetWidth + dx] = c;
                sheet[dy * sheetWidth + dx + 1] = c;
                sheet[(dy + 1) * sheetWidth + dx] = c;
                sheet[(dy + 1) * sheetWidth + dx + 1] = c;
            }
        }
    }
    return SavePixels(sheet.data(), sheetWidth, rows * tileHeight, path);
}

static void ConfigureEngine(Track& trk, int logicalEngine) {
    switch (logicalEngine) {
        case LENG_DUAL_OSC: trk.engineType = ENGINE_SYNTH; trk.algorithm = ALGO_PARALLEL; break;
        case LENG_FM:       trk.engineType = ENGINE_SYNTH; trk.algorithm = ALGO_CARRIER_MOD; break;
        case LENG_SAMPLE:   trk.engineType = ENGINE_SAMPLER; trk.algorithm = ALGO_SAMPLE; break;
        case LENG_GRAIN:    trk.engineType = ENGINE_SAMPLER; trk.algorithm = ALGO_GRANULAR; break;
        case LENG_PERC:     trk.engineType = ENGINE_SYNTH; trk.algorithm = ALGO_PERC; break;
        case LENG_COMB:     trk.engineType = ENGINE_SYNTH; trk.algorithm = ALGO_COMB; break;
        case LENG_RUNG:     SetLogicalEngine(trk,LENG_RUNG); break;
        case LENG_PRISM:    SetLogicalEngine(trk,LENG_PRISM); break;
        case LENG_LATEX:    SetLogicalEngine(trk,LENG_LATEX); break;
        case LENG_FM_STATIC: case LENG_FM_PARALLEL: case LENG_FM_DYNAMIC: case LENG_SUPER_SAW:
            SetLogicalEngine(trk,logicalEngine); break;
    }
}

int main(int argc, char** argv) {
    const fs::path outDir = argc > 1 ? fs::path(argv[1]) : fs::path("build/engine-previews");
    fs::create_directories(outDir);

    // CPU raster and image export require no window. Keyboard state defaults
    // to released; the encoder flag supplies deterministic step inspection.
    SetTargetFPS(30);

    // Synthetic waveform fixture, deliberately held only in memory.
    SampleAsset& sample = g_samplePool[0];
    sample.name = "PREVIEW";
    sample.pcmData.resize(4096);
    for (size_t i = 0; i < sample.pcmData.size(); ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(sample.pcmData.size());
        const float env = 0.35f + 0.65f * std::sin(PI * t);
        const float wave = std::sin(2.0f * PI * (4.0f * t + 8.0f * t * t));
        sample.pcmData[i] = static_cast<int16_t>(env * wave * 30000.0f);
    }
    for (int i = 0; i < 97; ++i) {
        const float t = static_cast<float>(i) / 96.0f;
        sample.visualPeaks[i] = static_cast<uint8_t>(std::clamp(1 + 9 * std::abs(std::sin(PI * (3.0f * t + 0.25f))), 0.0f, 11.0f));
    }

    std::string activeNotes;
    UIState state{SCREEN_SYNTH, 0, 0, 3, 4, 120.0, false, 0, 1, 0, 0, false,
                  activeNotes, false, 0, "", 0, 0, "", 0};
    constexpr std::array<const char*, LOGICAL_ENGINE_COUNT> names = {
        "DUAL OSC", "FM", "SAMPLE", "GRAIN", "PERC", "COMB", "RUNG", "PRISM", "LATEX",
        "FM+ STATIC", "FM+ PARALLEL", "FM+ DYNAMIC", "SUPERWAVE SAW"
    };
    std::vector<Preview> defaults, specialCases;
    std::array<std::vector<Preview>, LOGICAL_ENGINE_COUNT> focusSheets;
    std::vector<std::string> missingEditReadouts;
    std::vector<std::string> invisibleSelections;
    auto samePixels = [](const Preview& a, const Preview& b) {
        return std::equal(a.pixels.begin(), a.pixels.end(), b.pixels.begin(), [](Color x, Color y) {
            return x.r == y.r && x.g == y.g && x.b == y.b && x.a == y.a;
        });
    };

    for (int engine = 0; engine < LOGICAL_ENGINE_COUNT; ++engine) {
        Track& trk = tracks[0];
        ConfigureEngine(trk, engine);
        state.synthGridRow = 1;
        state.synthGridCol = 0;
        state.cursorStep = 3;
        state.playhead = 7;
        g_hardwareEncoderClicked = false;
        trk.steps[state.cursorStep].params.reset();

        const std::string base = names[engine];
        defaults.push_back(Render(base + " DEFAULT", state));
        if (!SavePixels(defaults.back().pixels.data(), OLED_WIDTH, OLED_HEIGHT,
                        outDir / ("default-" + std::to_string(engine + 1) + ".png"))) {
            std::cerr << "Failed writing default preview\n";
            return 1;
        }

        // Match the valid navigation grid for each engine. Synth-family engines
        // use rows 1-2, columns 0-11. Sample exposes row 1 columns 0-12 and row
        // 2 columns 0-5; Grain extends the latter through column 8.
        const int row1Max = engine>=LENG_FM_STATIC ? 7 : (engine == LENG_SAMPLE || engine == LENG_GRAIN) ? 12 : 11;
        const int row2Max = engine>=LENG_FM_STATIC ? 3 : engine == LENG_GRAIN ? 8 : engine == LENG_SAMPLE ? 5 : 11;
        state.synthGridRow = 0;
        state.synthGridCol = 0;
        g_hardwareEncoderClicked = false;
        const Preview unselected = Render(base + " BASELINE", state);
        for (int row = 1; row <= 2; ++row) {
            const int maxCol = row == 1 ? row1Max : row2Max;
            for (int col = 0; col <= maxCol; ++col) {
                // The granular layout omits slice-division control at row 2,
                // column 2; main's navigation now skips this hole.
                if ((engine == LENG_SAMPLE || engine == LENG_GRAIN) && row == 1 && col == 0) continue;
                if (engine == LENG_GRAIN && row == 2 && col == 2) continue;
                state.synthGridRow = row;
                state.synthGridCol = col;
                g_hardwareEncoderClicked = false;
                const std::string suffix = "r" + std::to_string(row) + "-c" + std::to_string(col);
                Preview selected = Render(base + " " + suffix, state);
                Preview edited = Render(base + " " + suffix + " EDIT", state, true);
                if (samePixels(selected, unselected)) invisibleSelections.push_back(base + " " + suffix);
                if (samePixels(selected, edited)) missingEditReadouts.push_back(base + " " + suffix);
                const fs::path prefix = "focus-" + std::to_string(engine + 1) + "-" + suffix;
                if (!SavePixels(selected.pixels.data(), OLED_WIDTH, OLED_HEIGHT, outDir / (prefix.string() + ".png")) ||
                    !SavePixels(edited.pixels.data(), OLED_WIDTH, OLED_HEIGHT, outDir / (prefix.string() + "-edit.png"))) {
                    std::cerr << "Failed writing focus preview " << prefix << "\n";
                    return 1;
                }
                focusSheets[engine].push_back(std::move(edited));
            }
        }

        // Alt-click reveals step locks. Exercise mode toggles in both directions
        // for the two sampler engines.
        StepParams& lock = trk.steps[state.cursorStep].params;
        lock.reset();
        if (engine == LENG_SAMPLE || engine == LENG_GRAIN) {
            lock.algorithm = engine == LENG_SAMPLE ? ALGO_GRANULAR : ALGO_SAMPLE;
            state.synthGridRow = 2;
            state.synthGridCol = 0;
            g_hardwareEncoderClicked = true;
            Preview algoLock = Render(engine == LENG_SAMPLE ? "SAMPLE TO GRAIN LOCK" : "GRAIN TO SAMPLE LOCK", state);
            const std::string lockName = engine == LENG_SAMPLE ? "sample-to-grain" : "grain-to-sample";
            if (!SavePixels(algoLock.pixels.data(), OLED_WIDTH, OLED_HEIGHT,
                            outDir / ("step-algorithm-lock-" + lockName + ".png"))) {
                std::cerr << "Failed writing algorithm-lock preview\n";
                return 1;
            }
            specialCases.push_back(std::move(algoLock));
        }

        // Force max and signed edge values for a few representative controls.
        lock.algorithm = -1;
        state.synthGridRow = 1;
        state.synthGridCol = engine == LENG_SAMPLE || engine == LENG_GRAIN ? 12 : 11;
        if (engine == LENG_SAMPLE || engine == LENG_GRAIN) lock.volume = 99;
        else lock.masterVolume = 99;
        g_hardwareEncoderClicked = true;
        Preview maxLock = Render(base + " MAX LOCK", state);
        if (!SavePixels(maxLock.pixels.data(), OLED_WIDTH, OLED_HEIGHT,
                        outDir / ("step-max-lock-" + std::to_string(engine + 1) + ".png"))) {
            std::cerr << "Failed writing max-lock preview\n";
            return 1;
        }
        lock.volume = -1;
        lock.masterVolume = -1;
        if (engine == LENG_SAMPLE || engine == LENG_GRAIN) {
            lock.sampleTune = -24;
            state.synthGridRow = 2;
            state.synthGridCol = 3;
        } else if (engine == LENG_COMB) {
            lock.coarse = -96;
            state.synthGridRow = 1;
            state.synthGridCol = 1;
        } else {
            lock.fine = -99;
            state.synthGridRow = 1;
            state.synthGridCol = 2;
        }
        Preview signedFine = Render(base + " SIGNED PITCH", state);
        if (!SavePixels(signedFine.pixels.data(), OLED_WIDTH, OLED_HEIGHT,
                        outDir / ("step-signed-pitch-" + std::to_string(engine + 1) + ".png"))) {
            std::cerr << "Failed writing signed-pitch preview\n";
            return 1;
        }
        if (engine == LENG_SAMPLE || engine == LENG_GRAIN) lock.sampleTune = 24;
        else if (engine == LENG_COMB) lock.coarse = 24;
        else lock.fine = 99;
        Preview positivePitch = Render(base + " POSITIVE PITCH", state);
        if (!SavePixels(positivePitch.pixels.data(), OLED_WIDTH, OLED_HEIGHT,
                        outDir / ("step-positive-pitch-" + std::to_string(engine + 1) + ".png"))) {
            std::cerr << "Failed writing positive-pitch preview\n";
            return 1;
        }
        specialCases.push_back(std::move(maxLock));
        specialCases.push_back(std::move(signedFine));
        specialCases.push_back(std::move(positivePitch));
        g_hardwareEncoderClicked = false;
    }

    CpuClearBackground(UI_BG);
    enginePopupCursor=LOGICAL_ENGINE_COUNT-1;
    DrawEnginePopup(state);
    if(!SavePixels(g_oledCPUPixels,OLED_WIDTH,OLED_HEIGHT,outDir/"engine-picker.png")) return 1;

    bool ok = SaveContactSheet(defaults, outDir / "defaults-contact.png") &&
              SaveContactSheet(specialCases, outDir / "step-lock-edge-cases-contact.png");
    for (int engine = 0; engine < LOGICAL_ENGINE_COUNT; ++engine) {
        ok = SaveContactSheet(focusSheets[engine], outDir / ("engine-" + std::to_string(engine + 1) + "-focus-contact.png")) && ok;
    }
    if (!ok) {
        std::cerr << "Failed writing contact sheet\n";
        return 1;
    }
    std::cout << "Wrote default, all-control focus/edit, and step-lock edge-case previews to " << outDir << "\n";
    if (!invisibleSelections.empty()) {
        std::cout << "Selections identical to the no-focus baseline:\n";
        for (const std::string& position : invisibleSelections) std::cout << "  " << position << "\n";
    }
    if (!missingEditReadouts.empty()) {
        std::cout << "Focus positions with no edit overlay (label/value capture missing or readout fully obscured):\n";
        for (const std::string& position : missingEditReadouts) std::cout << "  " << position << "\n";
    }
    if (!invisibleSelections.empty() || !missingEditReadouts.empty()) return 1;
    std::cout << "PASS: every valid engine control has a visible selection and edit readout\n";
    return 0;
}
