// Standalone 256x64 layout studies. Uses Soundboy's actual CPU drawing and
// fonts, but does not add engines, touch audio, or open a window/device.
#include "UI_Draw.hpp"
#include <array>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using OledImage = std::array<Color, OLED_WIDTH * OLED_HEIGHT>;

struct Draft {
    const char* name;
    const char* slug;
    std::array<const char*,8> labels;
    std::array<int,8> values;
};

static bool Save(const Color* pixels, int w, int h, const fs::path& path) {
    Image image{};
    image.data = const_cast<Color*>(pixels);
    image.width=w; image.height=h; image.mipmaps=1;
    image.format=PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return ExportImage(image,path.string().c_str());
}

static OledImage DrawDraft(const Draft& d) {
    CpuClearBackground(UI_BG);
    Draw3x5String("TRACK 1",3,2,UI_LABEL);
    Draw5x5String(d.name,43,2,UI_VALUE);
    Draw3x5String("STEP 01",188,2,UI_LABEL);
    DrawPixelLine(1,9,254,9,UI_CHROME);
    DrawPixelLine(181,11,181,62,UI_CHROME);

    // Eight controls in the familiar two-row engine grid. The first is shown
    // focused and one other has an illustrative step-lock dot.
    for (int i=0;i<8;++i) {
        const int col=i%4, row=i/4;
        const int x=4+col*44, y=13+row*24;
        const bool focused=(i==0), locked=(i==2);
        if (focused) {
            DrawRectangle(x-1,y-1,21,7,UI_ACTIVE);
            Draw3x5String(d.labels[i],x,y,UI_BG);
        } else Draw3x5String(d.labels[i],x,y,UI_LABEL);
        if (locked) DrawRectangle(x+20,y,2,2,UI_ACTIVE);
        char value[8];
        if (d.values[i]<0) std::snprintf(value,sizeof value,"--");
        else std::snprintf(value,sizeof value,"%03d",d.values[i]);
        Draw3x5String(value,x+26,y,UI_VALUE);
        const int lineY=y+12;
        DrawPixelLine(x,lineY,x+35,lineY,UI_CHROME);
        if (d.values[i]>=0) {
            int marker=x+std::clamp(d.values[i],0,127)*35/127;
            DrawPixelLine(marker,lineY-2,marker,lineY+2,focused?UI_ACTIVE:UI_VALUE);
        }
    }

    Draw3x5String("AMP",187,12,UI_LABEL);
    DrawPixelRectLines(185,19,67,21,UI_CHROME);
    DrawPixelLine(187,37,194,22,UI_VALUE);
    DrawPixelLine(194,22,204,29,UI_VALUE);
    DrawPixelLine(204,29,235,29,UI_VALUE);
    DrawPixelLine(235,29,250,37,UI_VALUE);
    static constexpr const char* adsr[]={"A","D","S","R"};
    static constexpr int values[]={5,37,72,28};
    for(int i=0;i<4;++i) {
        int x=185+i*17;
        Draw3x5String(adsr[i],x,44,UI_LABEL);
        char value[4];std::snprintf(value,sizeof value,"%02d",values[i]);
        Draw3x5String(value,x+5,44,UI_VALUE);
        DrawPixelLine(x,55,x+12,55,UI_CHROME);
        DrawPixelLine(x+(values[i]*12/99),53,x+(values[i]*12/99),57,UI_VALUE);
    }
    OledImage result;
    std::copy(std::begin(g_oledCPUPixels),std::end(g_oledCPUPixels),result.begin());
    return result;
}

int main(int argc,char** argv) {
    fs::path out = argc > 1 ? argv[1] : "build/fmplus-drafts";
    fs::create_directories(out);
    const Draft drafts[] = {
        {"FM+ STATIC","fm-static", {"1FRQ","1FIN","1ENV","1FB","2FRQ","2VOL","TONE","TUNE"}, {60,64,80,30,80,64,98,64}},
        {"FM+ PARALLEL","fm-parallel", {"1FRQ","1ENV","2FRQ","2ENV","3FRQ","3ENV","TONE","TUNE"}, {60,64,80,64,102,80,98,64}},
        {"FM+ DYNAMIC","fm-dynamic", {"1FRQ","1FEN","1VOL","1VEN","2FRQ","2ENV","2FB","TUNE"}, {64,64,64,64,74,80,30,64}},
        {"SUPERWAVE SAW","superwave-saw", {"UNIL","UNIW","UNIX","DRIV","SUBX","SUB1","SUB2","TUNE"}, {64,64,64,0,0,0,0,64}}
    };
    constexpr int scale=3, gap=12, w=OLED_WIDTH*scale, h=OLED_HEIGHT*scale;
    const int sheetW=2*w+gap, sheetH=2*h+gap;
    std::vector<Color> sheet(static_cast<size_t>(sheetW)*sheetH, UI_BG);
    for (int n=0;n<4;++n) {
        OledImage screen=DrawDraft(drafts[n]);
        if (!Save(screen.data(),OLED_WIDTH,OLED_HEIGHT,out/(std::string(drafts[n].slug)+".png"))) return 1;
        const int ox=(n%2)*(w+gap),oy=(n/2)*(h+gap);
        for (int y=0;y<OLED_HEIGHT;++y) for(int x=0;x<OLED_WIDTH;++x)
            for(int dy=0;dy<scale;++dy) for(int dx=0;dx<scale;++dx)
                sheet[(oy+y*scale+dy)*sheetW+ox+x*scale+dx]=screen[y*OLED_WIDTH+x];
    }
    if (!Save(sheet.data(),sheetW,sheetH,out/"all-four.png")) return 1;
    std::printf("OLED drafts: %s\n",out.string().c_str());
}
