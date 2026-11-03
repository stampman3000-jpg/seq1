// Run from an isolated temporary working directory. Never opens user slots.
#include "Globals.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

static bool Check(bool okay, const char* what) {
    if (!okay) std::cerr << "FAIL: " << what << '\n';
    return okay;
}

static std::vector<std::string> Lines(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}

static bool WriteLines(const std::filesystem::path& path, const std::vector<std::string>& lines) {
    std::ofstream out(path);
    for (const auto& line : lines) out << line << '\n';
    return out.good();
}

// Convert our known, all-empty-note v10 fixture to its exact v5 block layout.
// Each v9 StepParams block has 94 lines; v5 stores the first 76.
// Each track ends with sample slot, sample name, and 23 appended track values.
static bool MakeLegacyV5(const std::filesystem::path& newer,
                         const std::filesystem::path& older, int trackCount) {
    auto source = Lines(newer);
    if (source.empty()) return false;
    auto output = std::vector<std::string>{};
    source[0] = source[0].substr(0, source[0].find_last_of(' ') + 1) + "5";
    size_t cursor = 0;
    for (int t = 0; t < trackCount; ++t) {
        auto firstStep = std::find(source.begin() + cursor, source.end(), "-");
        if (firstStep == source.end()) return false;
        size_t first = static_cast<size_t>(firstStep - source.begin());
        output.insert(output.end(), source.begin() + cursor, source.begin() + first);
        cursor = first;
        for (int s = 0; s < 32; ++s) {
            if (cursor + 11 + 94 > source.size() || source[cursor] != "-") return false;
            output.insert(output.end(), source.begin() + cursor,
                          source.begin() + cursor + 11 + 76);
            cursor += 11 + 94;
        }
        if (cursor + 1081 > source.size()) return false;
        output.insert(output.end(), source.begin() + cursor, source.begin() + cursor + 2);
        cursor += 1081;
    }
    if (cursor != source.size()) return false;
    return WriteLines(older, output);
}

static bool Same(const Track& trk, int dir, int pitch, int spray,
                 int lockDir, int lockPitch, int lockSpray) {
    const auto& sp = trk.steps[0].params;
    return trk.grainDirection == dir && trk.grainPitchScatter == pitch &&
           trk.grainSpray == spray && sp.grainDirection == lockDir &&
           sp.grainPitchScatter == lockPitch && sp.grainSpray == lockSpray;
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::filesystem::current_path(argv[1]);
    for (const auto* folder : {"patterns", "projects", "presets"})
        std::filesystem::create_directories(folder);

    tracks[0].engineType = ENGINE_SAMPLER;
    tracks[0].algorithm = ALGO_GRANULAR;
    tracks[0].sampleSlot = 0;
    tracks[0].grainDirection = 2;
    tracks[0].grainPitchScatter = 77;
    tracks[0].grainSpray = 41;
    tracks[0].steps[0].params.grainDirection = 1;
    tracks[0].steps[0].params.grainPitchScatter = 68;
    tracks[0].steps[0].params.grainSpray = 31;
    g_samplePool[0].name = "Empty";

    if (!Check(SavePattern(0, 0, "new"), "save v10 pattern")) return 1;
    if (!Check(SaveSoundPreset(0, 0, "new"), "save extended sound")) return 1;
    patterns[1].tracks[0] = tracks[0];
    if (!Check(SaveProject(0, "new"), "save v10 project")) return 1;

    tracks[0].grainDirection = tracks[0].grainPitchScatter = tracks[0].grainSpray = 0;
    tracks[0].steps[0].params.reset();
    if (!Check(LoadPattern(0, "slot_0_new"), "load v10 pattern") ||
        !Check(Same(tracks[0], 2, 77, 41, 1, 68, 31), "v10 pattern round trip")) return 1;
    tracks[0].grainDirection = tracks[0].grainPitchScatter = tracks[0].grainSpray = 0;
    if (!Check(LoadSoundPreset(0, "slot_0_new"), "load extended sound") ||
        !Check(tracks[0].grainDirection == 2 && tracks[0].grainPitchScatter == 77 &&
               tracks[0].grainSpray == 41, "sound round trip")) return 1;
    tracks[0].grainDirection = tracks[0].grainPitchScatter = tracks[0].grainSpray = 0;
    if (!Check(LoadProject("slot_0_new"), "load v10 project") ||
        !Check(Same(patterns[1].tracks[0], 2, 77, 41, 1, 68, 31), "v10 project round trip")) return 1;

    tracks[0].grainDirection = 99;
    tracks[0].grainPitchScatter = 123;
    tracks[0].grainSpray = -7;
    tracks[0].steps[0].params.grainDirection = 99;
    tracks[0].steps[0].params.grainPitchScatter = 123;
    tracks[0].steps[0].params.grainSpray = -7;
    if (!Check(SavePattern(0, 1, "clamp"), "save out-of-range fixture") ||
        !Check(LoadPattern(0, "slot_1_clamp"), "load out-of-range fixture") ||
        !Check(Same(tracks[0], 2, 99, 0, 2, 99, -1), "new-field load clamps")) return 1;

    if (!Check(MakeLegacyV5("patterns/slot_0_new.pat", "patterns/legacy.pat", 8),
               "make v5 pattern fixture") ||
        !Check(MakeLegacyV5("projects/slot_0_new.prj", "projects/legacy.prj", 64),
               "make v5 project fixture")) return 1;
    auto legacySound = Lines("presets/slot_0_new.snd");
    if (!Check(legacySound.size() > 3, "sound fixture length")) return 1;
    legacySound.resize(legacySound.size() - 23 - 32);
    if (!Check(WriteLines("presets/legacy.snd", legacySound), "make old sound fixture")) return 1;

    if (!Check(LoadPattern(0, "legacy"), "load v5 pattern") ||
        !Check(Same(tracks[0], 0, 0, 0, -1, -1, -1), "v5 defaults")) return 1;
    tracks[0].grainDirection = tracks[0].grainPitchScatter = tracks[0].grainSpray = 99;
    if (!Check(LoadSoundPreset(0, "legacy"), "load old sound") ||
        !Check(tracks[0].grainDirection == 0 && tracks[0].grainPitchScatter == 0 &&
               tracks[0].grainSpray == 0, "old sound defaults")) return 1;
    if (!Check(LoadProject("legacy"), "load v5 project") ||
        !Check(Same(patterns[1].tracks[0], 0, 0, 0, -1, -1, -1), "v5 project defaults")) return 1;
    std::cout << "PASS: v10 round trips and clamps; v5 pattern/project and old sound defaults\n";
    return 0;
}
