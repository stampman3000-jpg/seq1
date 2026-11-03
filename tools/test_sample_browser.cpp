// Exercise the real browser helpers without an audio device or user's files.
#define main SoundboyInteractiveMain
#include "../src/main.cpp"
#undef main

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

static bool Has(const std::vector<std::string>& list, const std::string& name) {
    return std::find(list.begin(), list.end(), name) != list.end();
}

static void Write16(std::ofstream& out, unsigned value) {
    const char b[] = {char(value & 255u), char((value >> 8) & 255u)};
    out.write(b, 2);
}

static void Write32(std::ofstream& out, unsigned value) {
    Write16(out, value & 65535u);
    Write16(out, value >> 16);
}

static void WriteTestWav(const char* path) {
    // A short, non-silent 32 kHz PCM fixture; no device is involved.
    std::ofstream out(path, std::ios::binary);
    assert(out);
    constexpr unsigned frames = 64, bytes = frames * 2;
    out.write("RIFF", 4); Write32(out, 36 + bytes); out.write("WAVE", 4);
    out.write("fmt ", 4); Write32(out, 16); Write16(out, 1); Write16(out, 1);
    Write32(out, 32000); Write32(out, 64000); Write16(out, 2); Write16(out, 16);
    out.write("data", 4); Write32(out, bytes);
    for (unsigned i = 0; i < frames; ++i)
        Write16(out, i % 2 ? 3000u : static_cast<unsigned>(static_cast<uint16_t>(-3000)));
    assert(out.good());
}

int main() {
    // This process runs in the runner's disposable directory, never the
    // user's sample library. Verify the existing recursive scan's path names.
    std::filesystem::create_directories("samples/kicks");
    WriteTestWav("samples/kicks/tape kick.wav");
    std::ofstream("samples/ambient.wav").put('\0');
    std::ofstream("samples/ignore.txt").put('\0');
    const auto scanned = GetFileList("samples", ".wav");
    assert(scanned.size() == 2);
    assert(Has(scanned,"ambient") && Has(scanned,"kicks/tape kick"));

    systemMenuCursor = 6;
    systemMenuState = 1;
    g_sampleSearchQuery.clear();
    g_sampleSearchEditing = false;
    g_sampleSearchCursor = 0;
    const std::vector<std::string> original = {
        "Acoustic/KICK_03", "Bass/Wavetable", "DRUMS/Kick 01",
        "drums/Snare", "Other/perc-KICK"
    };
    SampleSearchSetFiles(original);
    assert(g_fileList == original && fileBrowserCursor == 0);

    SampleSearchOpen();
    assert(g_sampleSearchEditing);
    for (char c : std::string("kIcK")) SampleSearchInsert(c);
    assert(g_fileList.size() == 3);
    assert(Has(g_fileList,"Acoustic/KICK_03"));
    assert(Has(g_fileList,"DRUMS/Kick 01"));
    assert(Has(g_fileList,"Other/perc-KICK"));
    assert(!Has(g_fileList,"drums/Snare"));
    SampleSearchFinish(false);
    assert(!g_sampleSearchEditing);

    // A selected name must survive moving to slot selection and later edits.
    systemMenuState = 1;
    fileBrowserCursor = 1;
    const std::string selected = g_fileList[fileBrowserCursor];
    assert(SampleBrowserSelect());
    assert(systemMenuState == 2 && fileBrowserCursor == 0);
    assert(g_pendingSamplePath == selected);
    SampleSearchOpen();
    SampleSearchInsert('z');
    assert(g_pendingSamplePath == selected);
    SampleSearchFinish(true);
    assert(g_fileList.size() == 3 && g_pendingSamplePath == selected);

    // Reopening import rescans its snapshot while preserving the chosen filter.
    SampleSearchSetFiles(original);
    systemMenuState = 1;
    assert(g_sampleSearchQuery == "KICK" && g_fileList.size() == 3);
    assert(g_pendingSamplePath.empty() && fileBrowserCursor == 0);

    // Editing the query to zero results must not select a stale entry.
    systemMenuState = 1;
    SampleSearchOpen();
    SampleSearchInsert('z');
    assert(g_fileList.empty());
    assert(!SampleBrowserSelect() && systemMenuState == 1);
    SampleSearchBackspace();
    assert(g_fileList.size() == 3);
    SampleSearchFinish(false);

    // Cancel restores the query and visible results from before editing.
    const std::string savedQuery = g_sampleSearchQuery;
    const std::vector<std::string> savedList = g_fileList;
    SampleSearchOpen();
    SampleSearchBackspace();
    assert(g_sampleSearchQuery != savedQuery);
    SampleSearchFinish(true);
    assert(g_sampleSearchQuery == savedQuery && g_fileList == savedList);
    assert(!g_sampleSearchEditing);

    // Erasing all characters restores the full list, including nested paths.
    SampleSearchOpen();
    while (g_sampleSearchCursor < static_cast<int>(g_sampleSearchQuery.size()))
        SampleSearchMove(1);
    while (!g_sampleSearchQuery.empty()) SampleSearchBackspace();
    assert(g_fileList == original);
    SampleSearchFinish(false);
    assert(fileBrowserCursor >= 0 && fileBrowserCursor < static_cast<int>(g_fileList.size()));

    // Encoder editing can create a character, move the cursor and delete it.
    SampleSearchOpen();
    SampleSearchCycle(1);
    assert(g_sampleSearchQuery.size() == 1);
    SampleSearchMove(1);
    SampleSearchBackspace();
    assert(g_sampleSearchQuery.empty() && g_fileList == original);
    SampleSearchMove(-1);
    assert(g_sampleSearchCursor == 0);
    SampleSearchFinish(false);

    // Non-matching searches and out-of-range cursors remain safe.
    SampleSearchOpen();
    for (char c : std::string("not-a-sample")) SampleSearchInsert(c);
    assert(g_fileList.empty());
    fileBrowserCursor = 42;
    SampleSearchApply();
    assert(fileBrowserCursor == 0 && !SampleBrowserSelect());
    SampleSearchFinish(true);
    assert(g_fileList == original);

    // Existing letter-group jump remains usable on the visible list.
    g_fileList = {"A/a", "A/b", "B/c", "C/d"};
    assert(JumpFileListLetterGroup(0,1) == 2);
    assert(JumpFileListLetterGroup(2,1) == 3);
    assert(JumpFileListLetterGroup(3,1) == 0);
    assert(JumpFileListLetterGroup(0,-1) == 3);

    // End-to-end: filter a real temporary sample path with spaces, choose a
    // pool slot, and import the latched match through the real loader.
    g_sampleSearchQuery.clear();
    SampleSearchSetFiles(scanned);
    systemMenuState = 1;
    SampleSearchOpen();
    for (char c : std::string("tape")) SampleSearchInsert(c);
    SampleSearchFinish(false);
    assert(g_fileList.size() == 1 && g_fileList[0] == "kicks/tape kick");
    assert(SampleBrowserSelect());
    g_samplePool[3].name = "untouched";
    g_samplePool[3].pcmData = {10, 20, 30};
    assert(SampleBrowserImport(5));
    assert(g_samplePool[5].name == "kicks/tape kick");
    assert(!g_samplePool[5].pcmData.empty());
    assert(g_samplePool[3].name == "untouched");
    assert((g_samplePool[3].pcmData == std::vector<int16_t>{10, 20, 30}));
    puts("PASS: sample browser filtering, query editing, selection and letter groups");
}
