// Run with a dedicated temporary directory; never touches user slots.
#include "Globals.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static bool Check(bool ok, const char* label) {
    if (!ok) std::cerr << "FAIL: " << label << '\n';
    return ok;
}
static std::vector<std::string> Lines(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}
static bool Write(const std::filesystem::path& path, const std::vector<std::string>& lines) {
    std::ofstream out(path);
    for (const auto& line : lines) out << line << '\n';
    return out.good();
}

// The fixture has empty notes. Every version adds only block tails:
// v6: 79 step/5 track, v7: 84/11, v8: 94/21, v9: 94/25.
static bool MakeOlder(const std::filesystem::path& newer,
                      const std::filesystem::path& older, int trackCount,
                      int sourceStep, int sourceTail, int targetStep,
                      int targetTail, char version) {
    auto src = Lines(newer);
    if (src.empty()) return false;
    src[0] = src[0].substr(0, src[0].find_last_of(' ') + 1) + version;
    std::vector<std::string> dst;
    size_t pos = 0;
    for (int t = 0; t < trackCount; ++t) {
        auto first = std::find(src.begin() + pos, src.end(), "-");
        if (first == src.end()) return false;
        size_t index = first - src.begin();
        dst.insert(dst.end(), src.begin() + pos, src.begin() + index);
        pos = index;
        for (int s = 0; s < 32; ++s) {
            if (pos + 11 + sourceStep > src.size() || src[pos] != "-") return false;
            dst.insert(dst.end(), src.begin() + pos, src.begin() + pos + 11 + targetStep);
            pos += 11 + sourceStep;
        }
        if (pos + sourceTail > src.size()) return false;
        dst.insert(dst.end(), src.begin() + pos, src.begin() + pos + targetTail);
        pos += sourceTail;
    }
    return pos == src.size() && Write(older, dst);
}

static bool Same(const Track& trk, int fx) {
    const StepParams& sp = trk.steps[0].params;
    const bool comb = fx == TRACK_FX_COMB;
    return trk.trackFxType == fx && (!comb || (trk.fxCombTune == 18 &&
           trk.fxCombFeedback == 67 && trk.fxCombDamp == 32 &&
           trk.fxCombDrive == 25 && trk.fxCombMix == 78 &&
           sp.fxCombTune == 10 && sp.fxCombFeedback == 65 &&
           sp.fxCombDamp == 40 && sp.fxCombDrive == 30 && sp.fxCombMix == 90)) &&
           (comb || (sp.fxCombTune == -1 && sp.fxCombFeedback == -1 && sp.fxCombMix == -1)) &&
           trk.tapeMix == 0 && sp.tapeMix == 44 &&
           trk.lfo1Slots[1].destParam == DEST_TAPE_MIX &&
           trk.grainDirection == 2 && sp.grainDirection == 1;
}

static bool NewFields(const Track& trk) {
    const StepParams& sp = trk.steps[0].params;
    return trk.fxFormVowel == 3 && trk.fxFormShift == 61 &&
           trk.fxFormReso == 72 && trk.fxFormDrive == 23 && trk.fxFormMix == 83 &&
           trk.fxVerbSize == 42 && trk.fxVerbDecay == 86 && trk.fxVerbDamp == 34 &&
           trk.fxVerbDiffuse == 68 && trk.fxVerbMix == 59 &&
           sp.fxFormVowel == 4 && sp.fxFormShift == 62 && sp.fxFormReso == 71 &&
           sp.fxFormDrive == 22 && sp.fxFormMix == 82 &&
           sp.fxVerbSize == 41 && sp.fxVerbDecay == 85 && sp.fxVerbDamp == 33 &&
           sp.fxVerbDiffuse == 67 && sp.fxVerbMix == 58;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::filesystem::current_path(argv[1]);
    for (auto folder : {"patterns", "projects", "presets"})
        std::filesystem::create_directories(folder);

    Track fresh;
    if (!Check(fresh.trackFxType == TRACK_FX_NONE && fresh.fxCombTune == 50 &&
               fresh.fxCombFeedback == 50 && fresh.fxCombDamp == 45 &&
               fresh.fxCombDrive == 0 && fresh.fxCombMix == 50 &&
               fresh.fxFormVowel == 0 && fresh.fxFormShift == 50 &&
               fresh.fxFormReso == 55 && fresh.fxFormDrive == 0 && fresh.fxFormMix == 50 &&
               fresh.fxVerbSize == 55 && fresh.fxVerbDecay == 60 && fresh.fxVerbDamp == 45 &&
               fresh.fxVerbDiffuse == 75 && fresh.fxVerbMix == 35,
               "new defaults")) return 1;
    tracks[0].trackFxType = TRACK_FX_COMB;
    tracks[0].fxCombTune = 18; tracks[0].fxCombFeedback = 67;
    tracks[0].fxCombDamp = 32; tracks[0].fxCombDrive = 25; tracks[0].fxCombMix = 78;
    auto& sp = tracks[0].steps[0].params;
    sp.fxCombTune = 10; sp.fxCombFeedback = 65; sp.fxCombDamp = 40;
    sp.fxCombDrive = 30; sp.fxCombMix = 90;
    tracks[0].fxFormVowel = 3; tracks[0].fxFormShift = 61;
    tracks[0].fxFormReso = 72; tracks[0].fxFormDrive = 23; tracks[0].fxFormMix = 83;
    tracks[0].fxVerbSize = 42; tracks[0].fxVerbDecay = 86;
    tracks[0].fxVerbDamp = 34; tracks[0].fxVerbDiffuse = 68; tracks[0].fxVerbMix = 59;
    sp.fxFormVowel = 4; sp.fxFormShift = 62; sp.fxFormReso = 71;
    sp.fxFormDrive = 22; sp.fxFormMix = 82;
    sp.fxVerbSize = 41; sp.fxVerbDecay = 85; sp.fxVerbDamp = 33;
    sp.fxVerbDiffuse = 67; sp.fxVerbMix = 58;
    sp.tapeMix = 44; tracks[0].tapeMix = 0;
    tracks[0].lfo1Slots[1] = ModSlot{1, 0, DEST_TAPE_MIX, 52};
    tracks[0].grainDirection = 2; sp.grainDirection = 1;
    g_samplePool[0].name = "Empty";
    tracks[0].pitchSweepDepth = 73; tracks[0].pitchSweepTime = 48;
    tracks[0].bitRed = 67; tracks[0].glideTime = 32;
    patterns[1].tracks[0] = tracks[0];
    if (!Check(SavePattern(0, 0, "v8") && SaveProject(0, "v8") &&
               SaveSoundPreset(0, 0, "v8"), "save v8")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadPattern(0, "slot_0_v8") && Same(tracks[0], TRACK_FX_COMB) &&
               NewFields(tracks[0]) && tracks[0].pitchSweepDepth == 73 &&
               tracks[0].pitchSweepTime == 48 && tracks[0].bitRed == 67 && tracks[0].glideTime == 32, "v9 pattern")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadProject("slot_0_v8") && Same(patterns[1].tracks[0], TRACK_FX_COMB) &&
               NewFields(patterns[1].tracks[0]) && patterns[1].tracks[0].pitchSweepDepth == 73 &&
               patterns[1].tracks[0].pitchSweepTime == 48 && patterns[1].tracks[0].bitRed == 67 &&
               patterns[1].tracks[0].glideTime == 32, "v9 project")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadSoundPreset(0, "slot_0_v8") && tracks[0].trackFxType == TRACK_FX_COMB &&
               tracks[0].fxCombMix == 78 && tracks[0].fxFormVowel == 3 &&
               tracks[0].fxVerbMix == 59 && tracks[0].pitchSweepDepth == 73 &&
               tracks[0].pitchSweepTime == 48 && tracks[0].bitRed == 67 && tracks[0].glideTime == 32, "v9 sound")) return 1;

    // Sound presets name samples by a full line, and must fail without
    // modifying a live track or pool when input is missing/corrupt.
    tracks[0].engineType = ENGINE_SAMPLER;
    tracks[0].sampleSlot = 0;
    g_samplePool[0].name = "a sample with spaces.wav";
    g_samplePool[0].pcmData = {1, 2, 3};
    if (!Check(SaveSoundPreset(0, 9, "spaced") &&
               LoadSoundPreset(0, "slot_9_spaced") &&
               g_samplePool[0].name == "a sample with spaces.wav", "sample name spaces")) return 1;
    auto spaced = Lines("presets/slot_9_spaced.snd");
    if (!Check(spaced.size() > 25, "sound fixture size")) return 1;
    auto missing = spaced;
    missing[missing.size()-24-32] = "missing sample.wav";
    tracks[0].morph = 7;
    if (!Check(Write("presets/missing.snd", missing) && !LoadSoundPreset(0, "missing") &&
               tracks[0].morph == 7 && g_samplePool[0].name == "a sample with spaces.wav" &&
               g_samplePool[0].pcmData == std::vector<int16_t>({1,2,3}),
               "missing sample rejects without mutation")) return 1;
    auto invalidSlot = spaced;
    invalidSlot[invalidSlot.size()-25-32] = "16";
    if (!Check(Write("presets/invalid-slot.snd", invalidSlot) &&
               !LoadSoundPreset(0, "invalid-slot") && tracks[0].morph == 7,
               "invalid sample slot rejected")) return 1;
    if (!Check(Write("presets/short.snd", {"0"}) && !LoadSoundPreset(0, "short") &&
               tracks[0].morph == 7, "truncated sound core rejected")) return 1;
    auto partialV9 = spaced; partialV9.pop_back();
    if (!Check(Write("presets/partial-v9.snd", partialV9) &&
               !LoadSoundPreset(0, "partial-v9") && tracks[0].morph == 7,
               "partial v9 sound rejected")) return 1;
    std::filesystem::create_directory("presets/slot_8_failure.snd");
    if (!Check(!SaveSoundPreset(0, 8, "failure") &&
               std::filesystem::is_directory("presets/slot_8_failure.snd") &&
               std::filesystem::is_regular_file("presets/slot_8_failure.snd.tmp"),
               "failed rename preserves destination and temp")) return 1;
    g_samplePool[0].name = "Empty"; g_samplePool[0].pcmData.clear();

    if (!Check(MakeOlder("patterns/slot_0_v8.pat", "patterns/v9.pat", 8, 94, 1081, 94, 25, '9') &&
               MakeOlder("projects/slot_0_v8.prj", "projects/v9.prj", 64, 94, 1081, 94, 25, '9'),
               "exact v9 fixtures") ||
        !Check(LoadPattern(0, "v9") && tracks[0].pitchSweepDepth == 73 &&
               LoadProject("v9") && patterns[1].tracks[0].glideTime == 32,
               "v9 pattern and project compatibility")) return 1;
    if (!Check(MakeOlder("patterns/v9.pat", "patterns/v8.pat", 8, 94, 25, 94, 21, '8') &&
               MakeOlder("projects/v9.prj", "projects/v8.prj", 64, 94, 25, 94, 21, '8'),
               "exact v8 fixtures")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadPattern(0, "v8") && NewFields(tracks[0]) && tracks[0].pitchSweepDepth == 0,
               "v8 pattern defaults missing sound fields")) return 1;
    if (!Check(LoadProject("v8") && NewFields(patterns[1].tracks[0]) &&
               patterns[1].tracks[0].glideTime == 0, "v8 project defaults missing sound fields")) return 1;
    if (!Check(MakeOlder("patterns/v8.pat", "patterns/v7.pat", 8, 94, 21, 84, 11, '7') &&
               MakeOlder("projects/v8.prj", "projects/v7.prj", 64, 94, 21, 84, 11, '7'),
               "exact v7 fixtures")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadPattern(0, "v7") && Same(tracks[0], TRACK_FX_COMB) &&
               tracks[0].fxFormVowel == 0 && tracks[0].steps[0].params.fxFormVowel == -1,
               "v7 pattern keeps selector and defaults new fields")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadProject("v7") && Same(patterns[1].tracks[0], TRACK_FX_COMB) &&
               patterns[1].tracks[0].fxVerbMix == 35,
               "v7 project keeps selector and defaults new fields")) return 1;
    if (!Check(MakeOlder("patterns/v7.pat", "patterns/v6.pat", 8, 84, 11, 79, 5, '6') &&
               MakeOlder("projects/v7.prj", "projects/v6.prj", 64, 84, 11, 79, 5, '6'),
               "exact v6 fixtures")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadPattern(0, "v6") && Same(tracks[0], TRACK_FX_TAPE), "v6 pattern tape/mix0/locks")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadProject("v6") && Same(patterns[1].tracks[0], TRACK_FX_TAPE), "v6 project tape/mix0/locks")) return 1;
    auto v7Sound = Lines("presets/slot_0_v8.snd");
    v7Sound.resize(v7Sound.size() - 32);
    v7Sound.resize(v7Sound.size() - 4);
    if (!Check(Write("presets/v8.snd", v7Sound) && LoadSoundPreset(0, "v8"), "v8 sound")) return 1;
    v7Sound.resize(v7Sound.size() - 10);
    if (!Check(Write("presets/v7.snd", v7Sound), "v7 sound fixture")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadSoundPreset(0, "v7") && tracks[0].trackFxType == TRACK_FX_COMB &&
               tracks[0].fxCombTune == 18 && tracks[0].fxFormVowel == 0 &&
               tracks[0].fxVerbMix == 35, "v7 sound defaults")) return 1;
    auto sound = v7Sound;
    sound.resize(sound.size() - 6);
    if (!Check(Write("presets/old.snd", sound), "old sound fixture")) return 1;
    tracks[0].trackFxType = TRACK_FX_COMB;
    if (!Check(LoadSoundPreset(0, "old") && tracks[0].trackFxType == TRACK_FX_TAPE &&
               tracks[0].tapeMix == 0, "old sound tape/mix0")) return 1;
    auto oldestSound = sound;
    oldestSound.resize(oldestSound.size() - 3);
    if (!Check(Write("presets/oldest.snd", oldestSound) &&
               LoadSoundPreset(0, "oldest") && tracks[0].trackFxType == TRACK_FX_TAPE,
               "sound without grain or FX extension")) return 1;
    sound.push_back("2");
    if (!Check(Write("presets/truncated.snd", sound), "truncated sound fixture")) return 1;
    tracks[0].trackFxType = TRACK_FX_NONE;
    if (!Check(!LoadSoundPreset(0, "truncated") && tracks[0].trackFxType == TRACK_FX_NONE,
               "truncated sound leaves track unchanged")) return 1;
    auto partialV8Sound = v7Sound;
    partialV8Sound.push_back("40");
    if (!Check(Write("presets/truncated_v8.snd", partialV8Sound), "partial v8 sound fixture")) return 1;
    tracks[0].fxFormVowel = 17;
    if (!Check(!LoadSoundPreset(0, "truncated_v8") && tracks[0].trackFxType == TRACK_FX_NONE &&
               tracks[0].fxFormVowel == 17, "partial v8 sound leaves track unchanged")) return 1;

    auto roundTripInsert = [](int selector, int slot, const char* name, int destination) {
        if (!LoadPattern(0, "slot_0_v8")) return false;
        tracks[0].trackFxType = selector;
        tracks[0].lfo2Slots[1] = ModSlot{1, 0, destination, 74};
        patterns[1].tracks[0] = tracks[0];
        if (!SavePattern(0, slot, name) || !SaveProject(slot, name) ||
            !SaveSoundPreset(0, slot, name)) return false;
        std::string saved = "slot_" + std::to_string(slot) + "_" + name;
        tracks[0] = Track{};
        if (!LoadPattern(0, saved) || tracks[0].trackFxType != selector ||
            !NewFields(tracks[0]) || tracks[0].lfo2Slots[1].destParam != destination)
            return false;
        tracks[0] = Track{};
        if (!LoadProject(saved) || patterns[1].tracks[0].trackFxType != selector ||
            !NewFields(patterns[1].tracks[0]) ||
            patterns[1].tracks[0].lfo2Slots[1].destParam != destination)
            return false;
        tracks[0] = Track{};
        return LoadSoundPreset(0, saved) && tracks[0].trackFxType == selector &&
               tracks[0].fxFormVowel == 3 && tracks[0].fxVerbMix == 59 &&
               tracks[0].lfo2Slots[1].destParam == destination;
    };
    if (!Check(roundTripInsert(TRACK_FX_FORMANT, 3, "formant", DEST_FORM_MIX),
               "formant pattern/project/preset, locks, LFO") ||
        !Check(roundTripInsert(TRACK_FX_REVERB, 4, "reverb", DEST_VERB_MIX),
               "reverb pattern/project/preset, locks, LFO")) return 1;

    tracks[0].trackFxType = 99;
    tracks[0].fxCombTune = -8; tracks[0].fxCombFeedback = 140;
    tracks[0].steps[0].params.fxCombMix = 140;
    tracks[0].fxFormShift = -9; tracks[0].fxVerbDiffuse = 120;
    tracks[0].steps[0].params.fxFormDrive = -8;
    tracks[0].steps[0].params.fxVerbMix = 144;
    if (!Check(SavePattern(0, 1, "clamp") && LoadPattern(0, "slot_1_clamp") &&
               tracks[0].trackFxType == TRACK_FX_REVERB && tracks[0].fxCombTune == 0 &&
               tracks[0].fxCombFeedback == 99 && tracks[0].steps[0].params.fxCombMix == 99 &&
               tracks[0].fxFormShift == 0 && tracks[0].fxVerbDiffuse == 99 &&
               tracks[0].steps[0].params.fxFormDrive == -1 &&
               tracks[0].steps[0].params.fxVerbMix == 99,
               "v8 clamps")) return 1;
    auto bad = Lines("patterns/slot_0_v8.pat");
    bad.pop_back();
    if (!Check(Write("patterns/truncated.pat", bad), "truncated pattern fixture")) return 1;
    tracks[0].trackFxType = TRACK_FX_NONE;
    if (!Check(!LoadPattern(0, "truncated") && tracks[0].trackFxType == TRACK_FX_NONE,
               "truncated pattern leaves live state unchanged")) return 1;
    auto badProject = Lines("projects/slot_0_v8.prj");
    badProject.pop_back();
    if (!Check(Write("projects/truncated.prj", badProject), "truncated project fixture")) return 1;
    const int beforeProjectFx = patterns[1].tracks[0].trackFxType;
    if (!Check(!LoadProject("truncated") && patterns[1].tracks[0].trackFxType == beforeProjectFx,
               "truncated project leaves live state unchanged")) return 1;

    // New destinations are appended IDs: all three save formats must retain
    // them, alongside an existing Tape route from the compatibility fixture.
    tracks[0] = Track{};
    tracks[0].lfo1Slots[0] = ModSlot{1, 0, DEST_ENGINE_SHAPE, 45};
    tracks[0].lfo1Slots[1] = ModSlot{1, 0, DEST_COMB_TUNE, 35};
    tracks[0].lfo2Slots[0] = ModSlot{1, 0, DEST_ENGINE_MOTION, -60};
    patterns[1].tracks[0] = tracks[0];
    if (!Check(SavePattern(0, 2, "lfo") && SaveProject(1, "lfo") &&
               SaveSoundPreset(0, 2, "lfo"), "save new LFO routes")) return 1;
    auto hasRoutes = [](const Track& value) {
        return value.lfo1Slots[0].destParam == DEST_ENGINE_SHAPE &&
               value.lfo1Slots[1].destParam == DEST_COMB_TUNE &&
               value.lfo2Slots[0].destParam == DEST_ENGINE_MOTION;
    };
    tracks[0] = Track{};
    if (!Check(LoadPattern(0, "slot_2_lfo") && hasRoutes(tracks[0]), "pattern LFO routes")) return 1;
    if (!Check(LoadProject("slot_1_lfo") && hasRoutes(patterns[1].tracks[0]), "project LFO routes")) return 1;
    tracks[0] = Track{};
    if (!Check(LoadSoundPreset(0, "slot_2_lfo") && hasRoutes(tracks[0]), "preset LFO routes")) return 1;
    ResetTrackToDefault(0);
    if (!Check(tracks[0].trackFxType == TRACK_FX_NONE && tracks[0].fxFormReso == 55 &&
               tracks[0].fxVerbDiffuse == 75, "reset track defaults")) return 1;
    SelectTrackFx(0, TRACK_FX_REVERB);
    if (!Check(tracks[0].trackFxType == TRACK_FX_REVERB, "selector supports reverb")) return 1;
    std::cout << "PASS: track FX storage v10, v9/v8/v7/v6 compatibility, sound tail, clamps, truncation\n";
}
