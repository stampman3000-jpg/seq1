// Device-free checks of the real 256x64 sample-browser framebuffer.
#include "../src/UI_Screens.hpp"
#include "../src/UI_Draw.hpp"
#include "../src/Globals.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <string>

static UIState Browser(int cursor) {
    static const std::string notes;
    return UIState{SCREEN_SYNTH, 0, 0, 0, 4, 120.0f, false, 0, 1, 0, 0,
                   false, notes, true, 6, "", 1, cursor, "", 0};
}
static bool Same(Color a, Color b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}
static Color Pixel(int x, int y) { return g_oledCPUPixels[y * OLED_WIDTH + x]; }
static void Draw(int cursor) {
    CpuClearBackground(UI_BG);
    DrawSystemMenu(Browser(cursor));
}
static void Save(const char* path) {
    FILE* f = std::fopen(path, "wb");
    assert(f);
    std::fprintf(f, "P6\n%d %d\n255\n", OLED_WIDTH, OLED_HEIGHT);
    for (Color p : g_oledCPUPixels) {
        const unsigned char rgb[] = {p.r, p.g, p.b};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}
int main(int argc, char** argv) {
    g_sampleSearchEditing = false;
    g_sampleSearchCursor = 0;
    g_sampleSearchQuery.clear();
    g_fileList.clear();
    Draw(0);
    std::array<Color, OLED_WIDTH * OLED_HEIGHT> empty{};
    std::copy(std::begin(g_oledCPUPixels), std::end(g_oledCPUPixels), empty.begin());
    g_sampleSearchQuery = "not-present";
    Draw(0);
    bool bodyDiffers = false;
    for (int y = 27; y < 38; ++y)
        for (int x = 80; x < 150; ++x)
            if (!Same(empty[y * OLED_WIDTH + x], Pixel(x, y))) bodyDiffers = true;
    assert(bodyDiffers); // Distinct NO FILES / NO MATCHES messages.

    g_sampleSearchQuery.clear();
    g_fileList = {"slot_not-a-number_safely-displayed", "drums/kick",
                  "long-folder-name/subfolder/very-long-sample-name-909-kick",
                  "vocal/hello"};
    Draw(2);
    assert(Same(Pixel(52, 42), UI_VALUE)); // Third visible row is selected.
    assert(Same(Pixel(201, 22), UI_CHROME)); // Scrollbar track for ordinary WAVs.
    for (int y = 9; y < 55; ++y)
        for (int x = 208; x < OLED_WIDTH; ++x)
            assert(Same(Pixel(x, y), UI_BG)); // Long paths do not spill outside.
    if (argc > 1) Save(argv[1]);

    // A 20-character query scrolls to keep the insertion caret visible.
    g_sampleSearchQuery = "abcdefghijklmnopqrst";
    g_sampleSearchEditing = true;
    g_sampleSearchCursor = 20;
    Draw(0);
    assert(Same(Pixel(189, 17), UI_ACTIVE));
    g_sampleSearchCursor = 0;
    Draw(0);
    assert(Same(Pixel(128, 11), UI_ACTIVE));
    std::puts("PASS: sample search header, cursor, empty states, rows, clipping and scrollbar");
}
