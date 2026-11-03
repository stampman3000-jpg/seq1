#pragma once
#include "Prism_Engine.hpp"
// Private drawing implementation for the approved 256x64 engine identities.
// Coordinates intentionally match the pixel studies. Parameter bindings keep
// the existing input grid; this file never writes to a Track or StepParams.
namespace EngineUi {
struct SynthBinding {
    const char* shortName;
    const char* fullName;
    int StepParams::*step;
    int Track::*track;
};

struct SynthViewParam {
    const char* shortName = "";
    const char* fullName = "";
    char display[20] = {};
    int value = 0;
    bool locked = false;
    bool valid = false;
};

static const SynthBinding kVoiceTop[] = {
    {"WAVE", "OSC A WAVE", &StepParams::morph, &Track::morph},
    {"CRS", "COARSE", &StepParams::coarse, &Track::coarse},
    {"FINE", "FINE", &StepParams::fine, &Track::fine},
    {"VOL", "OSC A LEVEL", &StepParams::volume, &Track::volume},
    {"ATK", "AMP ATTACK", &StepParams::attack, &Track::attack},
    {"DEC", "AMP DECAY", &StepParams::decay, &Track::decay},
    {"SUS", "AMP SUSTAIN", &StepParams::sustain, &Track::sustain},
    {"REL", "AMP RELEASE", &StepParams::release, &Track::release},
    {"P.D", "PITCH DEPTH", &StepParams::pitchSweepDepth, &Track::pitchSweepDepth},
    {"P.T", "PITCH TIME", &StepParams::pitchSweepTime, &Track::pitchSweepTime},
    {"FB", "FEEDBACK", &StepParams::fmFeedback, &Track::fmFeedback},
    {"LVL", "MASTER LEVEL", &StepParams::masterVolume, &Track::masterVolume}
};
static const SynthBinding kVoiceBottom[] = {
    {"WAVE", "OSC B WAVE", &StepParams::morph2, &Track::morph2},
    {"CRS", "COARSE", &StepParams::coarse2, &Track::coarse2},
    {"FINE", "FINE", &StepParams::fine2, &Track::fine2},
    {"VOL", "OSC B LEVEL", &StepParams::volume2, &Track::volume2},
    {"ATK", "OSC B ATTACK", &StepParams::attack2, &Track::attack2},
    {"DEC", "OSC B DECAY", &StepParams::decay2, &Track::decay2},
    {"SUS", "OSC B SUSTAIN", &StepParams::sustain2, &Track::sustain2},
    {"REL", "OSC B RELEASE", &StepParams::release2, &Track::release2},
    {"N.A", "NOISE ATTACK", &StepParams::noiseAttack, &Track::noiseAttack},
    {"N.H", "NOISE HOLD", &StepParams::noiseHold, &Track::noiseHold},
    {"N.D", "NOISE DECAY", &StepParams::noiseDecay, &Track::noiseDecay},
    {"N.V", "NOISE LEVEL", &StepParams::noiseVolume, &Track::noiseVolume}
};
static const SynthBinding kStringTop[] = {
    {"TONE", "STRING TONE", &StepParams::morph, &Track::morph},
    {"FREQ", "FREQUENCY", &StepParams::coarse, &Track::coarse},
    {"FB", "FEEDBACK", &StepParams::fmFeedback, &Track::fmFeedback},
    {"LPF", "LOW PASS", &StepParams::morph2, &Track::morph2},
    {"ATK", "AMP ATTACK", &StepParams::attack, &Track::attack},
    {"DEC", "AMP DECAY", &StepParams::decay, &Track::decay},
    {"SUS", "AMP SUSTAIN", &StepParams::sustain, &Track::sustain},
    {"REL", "AMP RELEASE", &StepParams::release, &Track::release},
    {"P.D", "PITCH DEPTH", &StepParams::pitchSweepDepth, &Track::pitchSweepDepth},
    {"P.T", "PITCH TIME", &StepParams::pitchSweepTime, &Track::pitchSweepTime},
    {"SRR", "SAMPLE RATE", &StepParams::bitRed, &Track::bitRed},
    {"LVL", "MASTER LEVEL", &StepParams::masterVolume, &Track::masterVolume}
};
static const SynthBinding kStringBottom[] = {
    {"DPT", "STRIKE DEPTH", &StepParams::volume2, &Track::volume2},
    {"BASE", "STRIKE BASE", &StepParams::fine, &Track::fine},
    {"WID", "STRIKE WIDTH", &StepParams::fine2, &Track::fine2},
    {"VOL", "BODY LEVEL", &StepParams::volume, &Track::volume},
    {"ATK", "STRIKE ATTACK", &StepParams::attack2, &Track::attack2},
    {"DEC", "STRIKE DECAY", &StepParams::decay2, &Track::decay2},
    {"SUS", "STRIKE SUSTAIN", &StepParams::sustain2, &Track::sustain2},
    {"REL", "STRIKE RELEASE", &StepParams::release2, &Track::release2},
    {"N.A", "NOISE ATTACK", &StepParams::noiseAttack, &Track::noiseAttack},
    {"N.H", "NOISE HOLD", &StepParams::noiseHold, &Track::noiseHold},
    {"N.D", "NOISE DECAY", &StepParams::noiseDecay, &Track::noiseDecay},
    {"N.V", "NOISE LEVEL", &StepParams::noiseVolume, &Track::noiseVolume}
};
static const SynthBinding kSampleTop[] = {
    {"MODE", "PLAY MODE", &StepParams::sampleLoop, &Track::sampleLoop},
    {"START", "START", &StepParams::sampleStart, &Track::sampleStart},
    {"LEN", "LENGTH", &StepParams::sampleLength, &Track::sampleLength},
    {"L.ST", "LOOP START", &StepParams::loopStart, &Track::loopStart},
    {"L.END", "LOOP END", &StepParams::loopEnd, &Track::loopEnd},
    {"ATK", "AMP ATTACK", &StepParams::attack, &Track::attack},
    {"DEC", "AMP DECAY", &StepParams::decay, &Track::decay},
    {"SUS", "AMP SUSTAIN", &StepParams::sustain, &Track::sustain},
    {"REL", "AMP RELEASE", &StepParams::release, &Track::release},
    {"P.D", "PITCH DEPTH", &StepParams::pitchSweepDepth, &Track::pitchSweepDepth},
    {"P.T", "PITCH TIME", &StepParams::pitchSweepTime, &Track::pitchSweepTime},
    {"BITS", "BIT CRUSH", &StepParams::bitRed, &Track::bitRed},
    {"VOL", "LEVEL", &StepParams::volume, &Track::volume}
};
static const SynthBinding kSampleBottom[] = {
    {"ENGINE", "ENGINE", &StepParams::algorithm, &Track::algorithm},
    {"SLOT", "SAMPLE SLOT", &StepParams::sampleSlot, &Track::sampleSlot},
    {"DIV", "SLICE DIVISIONS", &StepParams::sliceDivisions, &Track::sliceDivisions},
    {"CRS", "COARSE", &StepParams::sampleTune, &Track::sampleTune},
    {"FINE", "FINE", &StepParams::fine2, &Track::fine2},
    {"POS", "POSITION", &StepParams::grainPosition, &Track::grainPosition},
    {"SIZE", "GRAIN SIZE", &StepParams::grainSize, &Track::grainSize},
    {"DENS", "GRAIN DENSITY", &StepParams::grainDensity, &Track::grainDensity},
    {"SCAT", "GRAIN SCATTER", &StepParams::grainScatter, &Track::grainScatter}
};

// Grain uses the previously inert loop-control positions for independent
// direction, pitch drift and harmonic spray. Sample retains its loop fields.
static const SynthBinding kGrainDirection = {"DIR", "GRAIN DIRECTION", &StepParams::grainDirection, &Track::grainDirection};
static const SynthBinding kGrainDrift = {"DRIFT", "GRAIN PITCH DRIFT", &StepParams::grainPitchScatter, &Track::grainPitchScatter};
static const SynthBinding kGrainSpray = {"SPRAY", "HARMONIC SPRAY", &StepParams::grainSpray, &Track::grainSpray};
static const SynthBinding* SampleTopBinding(int algorithm,int col) {
    if (col<1 || col>=13) return nullptr;
    if (algorithm==ALGO_GRANULAR) {
        if (col==0) return &kGrainDirection;
        if (col==3) return &kGrainDrift;
        if (col==4) return &kGrainSpray;
    }
    return &kSampleTop[col];
}

// Show the nominal modulator/carrier ratio without changing the stored 0..127
// control, its P-lock, or the machine's own smoothing and frequency laws.
static bool FMPlusFrequencyDisplay(int engine, int parameter, int value,
                                   char* display, size_t size) {
    const int raw = std::clamp(value, 0, 127);
    const bool tableFrequency = (engine == 0 && (parameter == 0 || parameter == 4)) ||
                                (engine == 1 && (parameter == 0 || parameter == 2 || parameter == 4));
    if (tableFrequency) {
        static const char* const ratios[] = {
            "1/64", "1/32", "1/16", "3/32", "1/8", "5/32", "3/16", "1/4",
            "5/16", "3/8", "7/16", "1/2", "5/8", "3/4", "7/8", "1",
            "5/4", "3/2", "7/4", "2", "5/2", "3", "7/2", "4"
        };
        // The model indexes with (48 * ((raw << 16) + 0x8000)) >> 24.
        const int index = (3 * (2 * raw + 1)) >> 5;
        snprintf(display, size, "%s", ratios[index]);
        return true;
    }
    if (engine != 2 || (parameter != 0 && parameter != 4)) return false;

    // Dynamic's first frequency is linear; its second is squared. At raw 127
    // the DSP saturates just below the nominal upper bound (2x or 4x).
    double ratio = raw == 127 ? 2.0 : raw / 64.0;
    if (parameter == 4) ratio *= ratio;
    if (raw == 0) snprintf(display, size, "0");
    else if (ratio < 0.0005) snprintf(display, size, "2E-4");
    else if (ratio < 1.0) {
        char valueText[16];
        snprintf(valueText, sizeof(valueText), "%.3f", ratio);
        // Omit the leading zero to keep the smallest 3x5 OLED cells clear.
        snprintf(display, size, "%s", valueText[0] == '0' ? valueText + 1 : valueText);
    } else snprintf(display, size, "%.2f", ratio);
    return true;
}

static SynthViewParam SynthParameter(const Track& trk, const StepParams& sp,
                                    int algorithm, bool stepMode, int row, int col) {
    SynthViewParam result;
    if (TrackIsFMPlus(trk)) {
        if ((row == 1 || row == 2) && col >= 0 && col < 4) {
            const int engine = FMPlusIndex(trk.algorithm);
            const int index = (row - 1) * 4 + col;
            const int locked = sp.fmPlus[engine][index];
            result.value = stepMode && locked != -1 ? locked : trk.fmPlus[engine][index];
            result.locked = stepMode && locked != -1;
            result.shortName = result.fullName = FMPlusControlName(engine, index);
            result.valid = true;
            if (FMPlusFrequencyDisplay(engine, index, result.value, result.display, sizeof(result.display))) {
                const int op = index == 0 ? 0 : (engine == 1 && index == 4) ? 2 : 1;
                static const char* const names[] = {"OP 1 RATIO", "OP 2 RATIO", "OP 3 RATIO"};
                result.fullName = names[op];
            } else snprintf(result.display, sizeof(result.display), "%d", result.value);
            return result;
        }
        if (row != 1 || col < 4 || col > 7) return result;
    }
    if (trk.engineType == ENGINE_USB) {
        if (row == 1 && col == 0) {
            result.shortName = "SOURCE"; result.fullName = "USB SOURCE";
            result.value = GetUsbCaptureIndex() + 1; result.valid = true;
            snprintf(result.display, sizeof(result.display), "%02d", result.value);
        } else if (row == 1 && col == 1) {
            result.shortName = "LEVEL"; result.fullName = "INPUT LEVEL";
            result.value = stepMode && sp.masterVolume != -1 ? sp.masterVolume : trk.masterVolume;
            result.locked = stepMode && sp.masterVolume != -1; result.valid = true;
            snprintf(result.display, sizeof(result.display), "%d", result.value);
        }
        return result;
    }
    const SynthBinding* binding = nullptr;
    if (trk.engineType == ENGINE_SAMPLER) {
        if (row == 1) binding = SampleTopBinding(algorithm,col);
        if (row == 2 && col == 0) binding = algorithm == ALGO_GRANULAR ? &kGrainDirection : &kSampleTop[0];
        if (row == 2 && col > 0 && col < 9 &&
            !(algorithm == ALGO_GRANULAR && col == 2) &&
            !(algorithm == ALGO_SAMPLE && col >= 6)) binding = &kSampleBottom[col];
    } else if (TrackIsComb(trk)) {
        if (row == 1 && col >= 0 && col < 12) binding = &kStringTop[col];
        if (row == 2 && col >= 0 && col < 12) binding = &kStringBottom[col];
    } else {
        if (row == 1 && col >= 0 && col < 12) binding = &kVoiceTop[col];
        if (row == 2 && col >= 0 && col < 12) binding = &kVoiceBottom[col];
    }
    if (!binding) return result;
    int stepValue = sp.*(binding->step);
    result.value = (stepMode && stepValue != -1) ? stepValue : trk.*(binding->track);
    result.locked = stepMode && stepValue != -1;
    result.shortName = binding->shortName;
    result.fullName = binding->fullName;
    result.valid = true;
    if (trk.engineType == ENGINE_SAMPLER) {
        if (row == 2 && col == 0) {
            if (algorithm == ALGO_GRANULAR) {
                const char* directions[]={"FWD","REV","RND"};
                snprintf(result.display,sizeof(result.display),"%s",directions[std::clamp(result.value,0,2)]);
            } else snprintf(result.display, sizeof(result.display), "%s", result.value ? "LOOP" : "1 SHOT");
        }
        else if (row == 2 && col == 1) snprintf(result.display, sizeof(result.display), "%02d", result.value + 1);
    } else if (!TrackIsComb(trk)) {
        if (row == 1 && col == 0) {
            result.shortName = TrackIsPerc(trk) ? "BODY" : algorithm == ALGO_CARRIER_MOD ? "CARR" : "OSC A";
            result.fullName = TrackIsPerc(trk) ? "BODY WAVE" : algorithm == ALGO_CARRIER_MOD ? "CARRIER WAVE" : "OSC A WAVE";
        } else if (row == 1 && col == 3) result.fullName = TrackIsPerc(trk) ? "BODY LEVEL" : algorithm == ALGO_CARRIER_MOD ? "CARRIER LEVEL" : "OSC A LEVEL";
        else if (row == 1 && col == 10 && algorithm == ALGO_PARALLEL) { result.shortName = "ANLG"; result.fullName = "ANALOG"; }
        else if (row == 2 && col == 0) {
            result.shortName = TrackIsPerc(trk) ? "STRIKE" : algorithm == ALGO_CARRIER_MOD ? "MOD" : "OSC B";
            result.fullName = TrackIsPerc(trk) ? "STRIKE WAVE" : algorithm == ALGO_CARRIER_MOD ? "MOD WAVE" : "OSC B WAVE";
        } else if (row == 2 && col == 1 && (TrackIsPerc(trk) || algorithm == ALGO_CARRIER_MOD)) {
            result.shortName = "RATIO"; result.fullName = "RATIO";
            if (result.value == 0) snprintf(result.display, sizeof(result.display), "0.5");
        } else if (row == 2 && col == 3) {
            result.shortName = TrackIsPerc(trk) ? "MIX" : algorithm == ALGO_CARRIER_MOD ? "INDEX" : "VOL";
            result.fullName = TrackIsPerc(trk) ? "STRIKE MIX" : algorithm == ALGO_CARRIER_MOD ? "MOD INDEX" : "OSC B LEVEL";
        } else if (row == 2 && col >= 4 && col <= 7) {
            static const char* percNames[] = {"STRIKE ATTACK", "STRIKE DECAY", "STRIKE SUSTAIN", "STRIKE RELEASE"};
            static const char* fmNames[] = {"MOD ATTACK", "MOD DECAY", "MOD SUSTAIN", "MOD RELEASE"};
            result.fullName = TrackIsPerc(trk) ? percNames[col - 4] : algorithm == ALGO_CARRIER_MOD ? fmNames[col - 4] : result.fullName;
        }
    }
    if (TrackIsRung(trk)) {
        if (row == 1 && col == 0) {result.shortName="EDGE";result.fullName="OSCILLATOR EDGE";}
        if (row == 1 && col == 10) {result.shortName="RUNG";result.fullName="RUNG FEEDBACK";}
        if (row == 2 && col == 0) {result.shortName="MEM";result.fullName="REGISTER MEMORY";}
        if (row == 2 && col == 1) {result.shortName="CLK";result.fullName="CLOCK SEMITONES";}
        if (row == 2 && col == 3) {result.shortName="LOG";result.fullName="LOGIC LEVEL";}
        if (row == 2 && col >= 4 && col <= 7) {
            static const char* names[]={"LOGIC ATTACK","LOGIC DECAY","LOGIC SUSTAIN","LOGIC RELEASE"};
            result.fullName=names[col-4];
        }
    }
    if (TrackIsPrism(trk)) {
        if (row==1 && col==0) {result.shortName="SCAN";result.fullName="WAVETABLE SCAN";}
        if (row==1 && col==10) {result.shortName="WARP";result.fullName="PHASE WARP";}
        if (row==2 && col==0) {
            result.shortName="BANK";result.fullName="WAVETABLE BANK";
            static const char* banks[]={"GLASS","VOWEL","WIRE","ALIEN"};
            const int index=std::clamp((result.value+16)/33,0,3);
            snprintf(result.display,sizeof(result.display),"%02d %s",result.value,banks[index]);
        }
        if (row==2 && col==1) {result.shortName="TRVL";result.fullName="ENVELOPE TRAVEL";}
        if (row==2 && col==2) {result.shortName="GRIT";result.fullName="DIGITAL GRIT";result.value=std::clamp(result.value,0,99);}
        if (row==2 && col==3) {result.shortName="SUB";result.fullName="SUB LEVEL";}
        if (row==2 && col>=4 && col<=7) {
            static const char* names[]={"TRAVEL SUB ATTACK","TRAVEL SUB DECAY","TRAVEL SUB SUSTAIN","TRAVEL SUB RELEASE"};
            result.fullName=names[col-4];
        }
    }
    if (TrackIsLatex(trk)) {
        if (row==1 && col==0) {result.shortName="GRIP";result.fullName="CONTACT GRIP";}
        if (row==1 && col==10) {result.shortName="TENS";result.fullName="MATERIAL TENSION";}
        if (row==2 && col==0) {result.shortName="SURF";result.fullName="MATERIAL SURFACE";}
        if (row==2 && col==1) {result.shortName="SPD";result.fullName="CONTACT SPEED";result.value=std::clamp(result.value,0,99);}
        if (row==2 && col==2) {result.shortName="POS";result.fullName="CONTACT POSITION";result.value=std::clamp(result.value,0,99);}
        if (row==2 && col==3) {result.shortName="PUSH";result.fullName="BOW PUSH";}
        if (row==2 && col>=4 && col<=7) {
            static const char* names[]={"PUSH ATTACK","PUSH DECAY","PUSH SUSTAIN","PUSH RELEASE"};
            result.fullName=names[col-4];
        }
    }
    if (!result.display[0]) snprintf(result.display, sizeof(result.display), "%d", result.value);
    return result;
}

static int SynthEffective(int step, int track, bool stepMode) {
    return (stepMode && step != -1) ? step : track;
}

constexpr int kTopY = UI_BODY_TOP + 2;
constexpr int kBottomY = kTopY + 28;
constexpr int kSourceW = 54;
constexpr int kEnvelopeX = 109;
constexpr int kDividerX = 179;
constexpr int kFxX = 184;

struct Context {
    const UIState& ui;
    const Track& track;
    const StepParams& step;
    bool inspecting;
    int algorithm;
    SynthViewParam params[2][13];
    explicit Context(const UIState& state)
        : ui(state), track(tracks[state.selectedTrack]), step(track.steps[state.cursorStep].params),
          inspecting(IsKeyDown(KEY_X) || g_hardwareEncoderClicked),
          algorithm(inspecting ? ResolveTrackAlgorithm(track, step)
                               : SanitizeAlgorithm(track.engineType, track.algorithm)) {
        for (int row = 1; row <= 2; ++row)
            for (int col = 0; col < 13; ++col)
                params[row-1][col] = SynthParameter(track, step, algorithm, inspecting, row, col);
    }
    const SynthViewParam& p(int row, int col) const { return params[row-1][col]; }
    int v(int row, int col) const { return p(row,col).value; }
    bool focused(int row, int col) const { return ui.synthGridRow == row && ui.synthGridCol == col; }
};

static void TextRight(const char* text, int right, int y, Color ink = UI_VALUE) {
    Draw3x5String(text, right - MeasureText3x5(text) + 1, y, ink);
}
static void Number(int value, int x, int y, Color ink = UI_VALUE, bool pad = false) {
    char text[16]; snprintf(text, sizeof(text), pad ? "%02d" : "%d", value);
    Draw3x5String(text, x, y, ink);
}
static void LockDot(const Context& c, int row, int col, int x, int y) {
    if (!c.p(row,col).locked) return;
    DrawRectangle(x-1,y-1,4,4,UI_BG);
    DrawRectangle(x,y,2,2,UI_ACTIVE);
}
static void Tag(const Context& c, int row, int col, const char* text, int x, int y) {
    DrawSelectableLabel3x5(text,x,y,c.focused(row,col),c.p(row,col).locked ? UI_ACTIVE : UI_LABEL);
}
static void Arrow(int x1, int y1, int x2, int y2, Color ink=UI_VALUE) {
    DrawPixelLine(x1,y1,x2,y2,ink);
    if (x2>x1) { DrawPixelLine(x2-2,y2-2,x2,y2,ink); DrawPixelLine(x2,y2,x2-2,y2+2,ink); }
    else if (x2<x1) { DrawPixelLine(x2+2,y2-2,x2,y2,ink); DrawPixelLine(x2,y2,x2+2,y2+2,ink); }
    else if (y2>y1) { DrawPixelLine(x2-2,y2-2,x2,y2,ink); DrawPixelLine(x2,y2,x2+2,y2-2,ink); }
    else { DrawPixelLine(x2-2,y2+2,x2,y2,ink); DrawPixelLine(x2,y2,x2+2,y2+2,ink); }
}
static float WaveAt(float phase, int morph) {
    phase -= floorf(phase);
    const float sine=sinf(phase*2.0f*PI);
    const float triangle=1.0f-4.0f*fabsf(phase-0.5f);
    const float saw=phase*2.0f-1.0f;
    const float square=phase<0.5f ? 1.0f : -1.0f;
    const float m=std::clamp(morph,0,99)/33.0f;
    if (m<1.0f) return sine+(triangle-sine)*m;
    if (m<2.0f) return triangle+(saw-triangle)*(m-1.0f);
    return saw+(square-saw)*(m-2.0f);
}
static void Wave(int x,int y,int w,int h,int morph,float cycles=1.15f,float decay=0.0f,Color ink=UI_VALUE) {
    int previous=y+h/2;
    for (int dx=0;dx<w;++dx) {
        float t=(float)dx/std::max(1,w-1);
        float v=WaveAt(t*cycles,morph)*expf(-t*decay);
        int py=y+(h-1)/2-(int)roundf(v*(h-1)*0.5f);
        if (dx) DrawPixelLine(x+dx-1,previous,x+dx,py,ink);
        previous=py;
    }
}
static void Circle(int x,int y,int r,Color ink=UI_LABEL) { DrawCircleLines(x,y,r,ink); }
static void FocusSource(const Context& c,int row,int x,int y,int w,int h) {
    if (c.focused(row,0)) {
        // Side brackets avoid drawing a frame through the source-name/value.
        const int top=row==1?16:41, bottom=row==1?30:54;
        DrawPixelLine(0,top,0,bottom,UI_ACTIVE);DrawPixelLine(0,top,2,top,UI_ACTIVE);
        DrawPixelLine(0,bottom,2,bottom,UI_ACTIVE);
        DrawPixelLine(53,top,53,bottom,UI_ACTIVE);DrawPixelLine(51,top,53,top,UI_ACTIVE);
        DrawPixelLine(51,bottom,53,bottom,UI_ACTIVE);
    }
    LockDot(c,row,0,x+w-3,y+1);
}
static void SourceValue(const Context& c,int row,const char* prefix,int x,int y) {
    char text[16]; snprintf(text,sizeof(text),"%s%02d",prefix,c.v(row,0));
    Draw3x5String(text,x,y,c.p(row,0).locked ? UI_ACTIVE : UI_LABEL);
}
static void Mini(const Context& c,int row,int col,const char* label,int x,int y) {
    const auto& p=c.p(row,col);
    const int textWidth=MeasureText3x5(p.display);
    Draw3x5String(p.display,x+7-textWidth/2,y+1,p.locked ? UI_ACTIVE : UI_VALUE);
    DrawPixelLine(x,y+10,x+13,y+10,UI_CHROME);
    DrawPixelLine(x+7,y+8,x+7,y+12,UI_LABEL);
    Tag(c,row,col,label,x,y+15);
    LockDot(c,row,col,x+13,y+14);
}
static void Envelope(const Context& c,int row,int firstCol,int x,int y,int w=64) {
    const int a=std::clamp(c.v(row,firstCol),0,99);
    const int d=std::clamp(c.v(row,firstCol+1),0,99);
    const int sustain=std::clamp(c.v(row,firstCol+2),0,99);
    const int release=std::clamp(c.v(row,firstCol+3),0,99);
    // A shared display curve, with independently moving A/D/S/R handles.
    // This schematic does not change the DSP envelope or claim a time scale.
    float total=(float)(a+d+release)+90.0f;
    int ax=x+2+(int)((w-9)*a/total);
    int dx=ax+3+(int)((w-9)*d/total);
    int rx=x+w-3-(int)((w-9)*release/total);
    rx=std::max(dx+1,std::min(x+w-2,rx));
    int sy=y+11-(sustain*11+49)/99;
    DrawPixelLine(x,y+11,x+w-1,y+11,UI_CHROME);
    DrawPixelLine(x,y+11,ax,y,UI_VALUE);
    int previous=y;
    for(int px=ax;px<=dx;++px) {
        float t=(float)(px-ax)/std::max(1,dx-ax);
        int py=y+(int)roundf((sy-y)*(1.0f-expf(-3.0f*t))/(1.0f-expf(-3.0f)));
        if(px>ax) DrawPixelLine(px-1,previous,px,py,UI_VALUE);
        previous=py;
    }
    DrawPixelLine(dx,sy,rx,sy,UI_VALUE);
    previous=sy;
    for(int px=rx;px<x+w;++px) {
        float t=(float)(px-rx)/std::max(1,x+w-1-rx);
        int py=sy+(int)roundf((y+11-sy)*(1.0f-expf(-3.0f*t))/(1.0f-expf(-3.0f)));
        if(px>rx) DrawPixelLine(px-1,previous,px,py,UI_VALUE);
        previous=py;
    }
    static const char* names[]={"A","D","S","R"};
    for(int i=0;i<4;++i) {
        int xx=x+i*(w/4);
        Tag(c,row,firstCol+i,names[i],xx,y+17);
        Number(c.v(row,firstCol+i),xx+4,y+17,c.p(row,firstCol+i).locked ? UI_ACTIVE : UI_VALUE,true);
        LockDot(c,row,firstCol+i,xx+w/4-3,y+14);
        if(c.focused(row,firstCol+i)) {
            const int hx=i==0?ax:i==1?dx:i==2?rx:x+w-1;
            const int hy=i==0?y:i==1?sy:i==2?sy:y+11;
            DrawRectangle(hx-1,hy-1,3,3,UI_ACTIVE);
        }
    }
}
static void Level(const Context& c,int row,int col,int x,int y,const char* label,int tx,int ty) {
    const int n=std::clamp(c.v(row,col),0,99);
    for(int i=0;i<5;++i) {
        Color ink=n>i*20 ? UI_VALUE : UI_CHROME;
        DrawPixelLine(x+i*2,y+12-i*3,x+i*2,y+13,ink);
    }
    char text[16];snprintf(text,sizeof(text),"%s%02d",label,n);
    Tag(c,row,col,text,tx,ty);
    LockDot(c,row,col,252,y);
}
static void Pitch(const Context& c,int depthCol,int timeCol) {
    const int d=std::clamp(c.v(1,depthCol),0,99), t=std::clamp(c.v(1,timeCol),0,99);
    DrawPitchCurve(d,t,185,kTopY,23,13,false,UI_VALUE);
    char label[8];snprintf(label,sizeof(label),"D%02d",d);
    Tag(c,1,depthCol,label,184,28);
    snprintf(label,sizeof(label),"T%02d",t);Tag(c,1,timeCol,label,196,28);
    LockDot(c,1,depthCol,193,25);LockDot(c,1,timeCol,205,25);
}
static void VoiceRight(const Context& c) {
    Envelope(c,1,4,kEnvelopeX,kTopY);
    Envelope(c,2,4,kEnvelopeX,kBottomY);
    DrawPixelLine(kDividerX,10,kDividerX,61,UI_CHROME);
    Pitch(c,8,9);
    char label[12];
    if(c.algorithm==ALGO_PARALLEL) {
        Wave(213,13,17,9,66,1.6f,0.0f,UI_LABEL);
        snprintf(label,sizeof(label),"AN%02d",c.v(1,10));
    } else if(TrackIsLatex(c.track)) {
        // A spring returning from the rubbing surface.
        DrawPixelLine(214,12,216,12,UI_LABEL);
        const int teeth=2+std::clamp(c.v(1,10),0,99)/25;
        int px=216,py=12;
        for(int i=0;i<teeth;++i) {
            const int nx=216+(i+1)*12/teeth,ny=(i&1)?13:21;
            DrawPixelLine(px,py,nx,ny,UI_VALUE);px=nx;py=ny;
        }
        DrawPixelLine(px,py,230,22,UI_LABEL);
        snprintf(label,sizeof(label),"TS%02d",c.v(1,10));
    } else if(TrackIsPrism(c.track)) {
        // A phase ramp bent through a prism; width follows the warp control.
        const int width=3+std::clamp(c.v(1,10),0,99)*10/99;
        DrawPixelLine(213,23,213+width,12,UI_VALUE);
        DrawPixelLine(213+width,12,230,23,UI_VALUE);
        DrawPixelLine(213,23,230,23,UI_LABEL);
        DrawPixelLine(216,20,226,20,UI_CHROME);
        snprintf(label,sizeof(label),"WP%02d",c.v(1,10));
    } else if(TrackIsRung(c.track)) {
        // Three DAC taps returning into the oscillator: a feedback ladder.
        for(int i=0;i<3;++i) {
            const int x=214+i*5,y=21-i*4;
            DrawPixelLine(x,y,x+4,y,UI_VALUE);
            if(i<2) DrawPixelLine(x+4,y,x+4,y-4,UI_VALUE);
        }
        DrawPixelLine(228,13,230,13,UI_LABEL);DrawPixelLine(230,13,230,23,UI_LABEL);
        Arrow(229,23,216,23,UI_LABEL);
        snprintf(label,sizeof(label),"RG%02d",c.v(1,10));
    } else if(TrackIsComb(c.track)) {
        DrawConcentricSquares(c.v(1,10),213,11,18,13,false,UI_VALUE);
        snprintf(label,sizeof(label),"SR%02d",c.v(1,10));
    } else {
        DrawPixelLine(214,22,214,12,UI_LABEL);DrawPixelLine(214,12,229,12,UI_LABEL);
        DrawPixelLine(229,12,229,22,UI_LABEL);DrawPixelLine(229,22,220,22,UI_LABEL);
        Arrow(221,22,216,22,UI_VALUE);
        snprintf(label,sizeof(label),"FB%02d",c.v(1,10));
    }
    Tag(c,1,10,label,211,28);LockDot(c,1,10,230,25);
    Level(c,1,11,241,11,"MV",237,28);
    DrawAhdEnvelope(c.v(2,8),c.v(2,9),c.v(2,10),185,39,46,12,UI_VALUE);
    static const char* nk[]={"A","H","D"};
    for(int i=0;i<3;++i) {
        snprintf(label,sizeof(label),"%s%d",nk[i],c.v(2,8+i));
        Tag(c,2,8+i,label,184+i*16,56);
        LockDot(c,2,8+i,196+i*16,53);
    }
    Level(c,2,11,241,39,"NV",237,56);
    DrawPixelLine(106,35,255,35,UI_CHROME);
}
static void VoiceMachine(const Context& c) {
    const bool string=TrackIsComb(c.track), perc=TrackIsPerc(c.track);
    if(c.algorithm==ALGO_PARALLEL) {
        for(int row=1;row<=2;++row) {
            const int cy=row==1?23:49;
            Circle(17,cy,10);Wave(9,cy-4,17,8,c.v(row,0),1.1f);
            DrawPixelLine(29,cy,42,cy,UI_LABEL);
        }
        DrawPixelLine(42,23,42,49,UI_LABEL);Circle(42,35,3,UI_VALUE);
        Draw3x5String("+",41,33,UI_VALUE);Arrow(46,35,52,35);
        SourceValue(c,1,"A",2,9);SourceValue(c,2,"B",2,58);
    } else if(c.algorithm==ALGO_CARRIER_MOD) {
        for(int row=1;row<=2;++row) {
            const int y=row==1?11:40;
            DrawPixelLine(3,y+3,6,y,UI_LABEL);DrawPixelLine(6,y,42,y,UI_LABEL);
            DrawPixelLine(42,y,46,y+4,UI_LABEL);DrawPixelLine(46,y+4,46,y+17,UI_LABEL);
            DrawPixelLine(46,y+17,43,y+20,UI_LABEL);DrawPixelLine(43,y+20,3,y+20,UI_LABEL);
            DrawPixelLine(3,y+20,3,y+3,UI_LABEL);
            Draw3x5String(row==1?"C":"M",6,y+3,UI_LABEL);
            SourceValue(c,row,"W",31,y+3);
            Wave(7,y+10,34,8,c.v(row,0));
        }
        DrawPixelLine(46,47,51,47,UI_VALUE);DrawPixelLine(51,47,51,35,UI_VALUE);
        DrawPixelLine(51,35,17,35,UI_VALUE);Circle(17,35,3);Arrow(17,32,17,29);
        Arrow(46,20,52,20);
    } else if(TrackIsLatex(c.track)) {
        // A contact shoe rubbing a stretched band. Static material geometry,
        // pressure and contact position are shown without fake live telemetry.
        const int contact=10+std::clamp(c.v(2,2),0,99)*29/99;
        const int grip=std::clamp(c.v(1,0),0,99);
        DrawRectangle(3,23,3,8,UI_VALUE);DrawRectangle(48,23,3,8,UI_VALUE);
        int previous=27;
        for(int x=6;x<48;++x) {
            const float t=(x-6)/41.0f;
            const int py=27-(int)roundf(sinf(t*PI)*sinf(t*2*PI)*(2+grip/20));
            if(x>6)DrawPixelLine(x-1,previous,x,py,UI_VALUE);previous=py;
        }
        DrawPixelRectLines(contact-5,14,11,4,UI_LABEL);
        for(int i=-3;i<=3;i+=2)DrawPixelLine(contact+i,18,contact+i-1,21,UI_VALUE);
        Arrow(contact+8,15,std::min(49,contact+13),15,UI_LABEL);
        const int surface=std::clamp(c.v(2,0),0,99);
        for(int layer=0;layer<2;++layer) {
            previous=49;
            for(int x=5;x<49;++x) {
                const float t=(x-5)/43.0f;
                const int py=49-(int)roundf(sinf(t*PI*(2+layer+surface/25.0f))*(1-t)*5);
                if(x>5)DrawPixelLine(x-1,previous,x,py,layer?UI_CHROME:UI_VALUE);previous=py;
            }
        }
        DrawPixelLine(5,54,48,54,UI_CHROME);
        SourceValue(c,1,"GRIP",2,9);SourceValue(c,2,"SURF",2,58);
    } else if(TrackIsPrism(c.track)) {
        // Four stacked wave slices and a two-axis spectral map. The front
        // slice uses the same table reader as audio, at the base scan position.
        const float scan=std::clamp(c.v(1,0),0,99)/99.0f;
        const float bank=std::clamp(c.v(2,0),0,99)/99.0f;
        for(int layer=3;layer>=0;--layer) {
            const int x0=4+layer*3, y0=23-layer*3;
            int previous=y0;
            for(int dx=0;dx<35;++dx) {
                const float value=Prism::PreviewWave(dx/34.0f,std::clamp(scan+layer*.07f,0.0f,1.0f),bank);
                const int y=y0-(int)roundf(value*5.0f);
                if(dx) DrawPixelLine(x0+dx-1,previous,x0+dx,y,layer==0?UI_VALUE:UI_CHROME);
                previous=y;
            }
        }
        DrawPixelRectLines(4,40,45,15,UI_LABEL);
        for(int x=1;x<8;++x)DrawPixelLine(4+x*44/8,41,4+x*44/8,53,UI_CHROME);
        for(int y=1;y<4;++y)DrawPixelLine(5,40+y*14/4,47,40+y*14/4,UI_CHROME);
        const int cx=5+(int)(scan*42),cy=41+(int)(bank*12);
        DrawRectangle(cx-1,cy-1,3,3,UI_VALUE);
        const int travel=std::clamp(c.v(2,1),-99,99)*20/99;
        const int ex=std::clamp(cx+travel,5,47);
        if(ex!=cx)Arrow(cx,cy,ex,cy,UI_LABEL);
        SourceValue(c,1,"SCAN",2,9);SourceValue(c,2,"BANK",2,58);
    } else if(TrackIsRung(c.track)) {
        // Clockwork: oscillator -> eight memory cells -> three-tap DAC ->
        // feedback. This is a schematic, not fabricated live-register data.
        Circle(16,23,9,UI_LABEL);
        Wave(9,19,15,8,c.v(1,0));
        DrawPixelLine(26,23,45,23,UI_VALUE);
        DrawPixelRectLines(34,14,12,5,UI_CHROME);
        DrawPixelLine(40,19,40,23,UI_LABEL);
        DrawPixelLine(45,23,49,23,UI_LABEL);
        DrawPixelLine(49,23,49,38,UI_LABEL);
        Arrow(49,38,46,41,UI_VALUE);
        for(int i=0;i<8;++i) {
            const int x=3+i*6;
            DrawPixelRectLines(x,42,4,5,UI_VALUE);
            if(i<7) DrawPixelLine(x+4,44,x+5,44,UI_CHROME);
        }
        const int memory=std::clamp(c.v(2,0),0,99);
        DrawPixelLine(4,39,48,39,memory>49?UI_VALUE:UI_CHROME);
        Arrow(9,39,4,39,memory>49?UI_VALUE:UI_CHROME);
        DrawPixelLine(4,39,4,41,UI_LABEL);
        int previous=54;
        for(int i=0;i<6;++i) {
            const int x=10+i*6;
            const int y=54-((i*3+1)%7)*std::clamp(c.v(1,10),0,99)/99;
            DrawPixelLine(x,previous,x,y,UI_VALUE);
            DrawPixelLine(x,y,x+5,y,UI_VALUE);previous=y;
        }
        DrawPixelLine(4,33,4,35,UI_CHROME);DrawPixelLine(4,35,30,35,UI_CHROME);
        DrawPixelLine(30,35,30,28,UI_CHROME);Arrow(30,28,26,28,UI_LABEL);
        SourceValue(c,1,"EDGE",2,9);SourceValue(c,2,"MEM",2,58);
    } else if(string) {
        // Tension: pinned string, a standing wave, and an excitation pulse.
        DrawRectangle(3,24,3,7,UI_VALUE);DrawRectangle(48,24,3,7,UI_VALUE);
        DrawPixelLine(6,27,47,27,UI_CHROME);
        float harmonics=1.0f+std::clamp(c.v(1,0),0,99)/33.0f;
        int previous=27;
        for(int x=6;x<48;++x) {
            float t=(float)(x-6)/41.0f;
            int py=27-(int)roundf(sinf(t*PI*harmonics)*sinf(t*PI)*6.0f);
            if(x>6) DrawPixelLine(x-1,previous,x,py,UI_VALUE);
            previous=py;
        }
        DrawPixelLine(18,12,22,12,UI_LABEL);DrawPixelLine(22,12,20,17,UI_LABEL);
        DrawPixelLine(20,17,18,12,UI_LABEL);DrawPixel(20,19,UI_VALUE);
        const int peak=52-std::clamp(c.v(2,0),0,99)*11/99;
        const int spread=2+std::clamp(c.v(2,2),0,99)*6/99;
        DrawPixelLine(5,52,13,52,UI_VALUE);DrawPixelLine(13,52,16,peak,UI_VALUE);
        DrawPixelLine(16,peak,16+spread,51,UI_VALUE);
        DrawPixelLine(16+spread,51,28,52,UI_VALUE);DrawPixelLine(28,52,48,52,UI_VALUE);
        DrawPixelLine(14,40,21,40,UI_CHROME);DrawPixelLine(14,39,14,41,UI_CHROME);
        DrawPixelLine(21,39,21,41,UI_CHROME);
        SourceValue(c,1,"TN",2,9);SourceValue(c,2,"DP",2,58);
    } else if(perc) {
        // Assembly: a striker feeding a membrane, with its separate decay.
        DrawPixelRectLines(4,12,7,8,UI_LABEL);DrawPixelLine(7,20,7,26,UI_VALUE);
        DrawPixelLine(7,26,14,26,UI_VALUE);DrawRectangle(12,23,5,7,UI_VALUE);
        Arrow(17,26,24,26);Circle(37,26,12);Circle(37,26,8,UI_CHROME);
        Circle(37,26,2+std::clamp(c.v(1,0),0,99)/33,UI_VALUE);
        Wave(3,44,47,12,c.v(2,0),2.0f,1.5f+(99-std::clamp(c.v(2,5),0,99))/25.0f);
        const int sparks=std::clamp(c.v(2,11),0,99)/20;
        for(int i=0;i<sparks;++i) DrawPixel(25+i*5,42+(i&1)*2,UI_LABEL);
        SourceValue(c,1,"B",2,33);SourceValue(c,2,"S",2,58);
    }
    FocusSource(c,1,1,10,52,24);FocusSource(c,2,1,38,52,24);
    const char* normalTop[]={"CRS","FIN","LV"};
    const char* normalBottom[]={"CRS","FIN","LV"};
    const char* stringTop[]={"FRQ","FB","LP"};
    const char* stringBottom[]={"BAS","WID","LV"};
    for(int i=0;i<3;++i) {
        Mini(c,1,i+1,string?stringTop[i]:normalTop[i],56+i*17,11);
        const char* label=TrackIsLatex(c.track)?(i==0?"SPD":i==1?"POS":"PSH"):TrackIsPrism(c.track)?(i==0?"TRV":i==1?"GRT":"SUB"):string?stringBottom[i]:i==0&&TrackIsRung(c.track)?"CLK":i==2&&TrackIsRung(c.track)?"LOG":i==0&&(perc||c.algorithm==ALGO_CARRIER_MOD)?"RAT":i==2&&perc?"MX":i==2&&c.algorithm==ALGO_CARRIER_MOD?"IX":normalBottom[i];
        Mini(c,2,i+1,label,56+i*17,39);
    }
    DrawPixelLine(54,10,54,61,UI_CHROME);
}
static void SampleMini(const Context& c,int col,const char* label,int x) {
    const auto& p=c.p(2,col);
    Draw3x5String(p.display,x+5-MeasureText3x5(p.display)/2,43,p.locked?UI_ACTIVE:UI_VALUE);
    DrawPixelLine(x-3,51,x+15,51,UI_CHROME);DrawPixel(x+5,50,UI_VALUE);
    Tag(c,2,col,label,x+5-MeasureText3x5(label)/2,56);
    LockDot(c,2,col,x+14,53);
}
static void SampleSource(const Context& c) {
    const bool grain=c.algorithm==ALGO_GRANULAR;
    const int slot=std::clamp(c.v(2,1),0,15);
    const auto& sample=g_samplePool[slot];
    DrawPixelRectLines(2,10,101,25,UI_LABEL);
    for(int i=0;i<97;++i) {
        int height=std::clamp((int)sample.visualPeaks[i],0,10);
        if(grain) {
            if(i%3==0) DrawPixelLine(4+i,23-height/3,4+i,23+height/3,UI_CHROME);
        } else DrawPixelLine(4+i,23-height,4+i,23+height,UI_VALUE);
    }
    const int start=std::clamp(c.v(1,1),0,99);
    const int length=std::clamp(c.v(1,2),0,99);
    const int end=std::min(99,start+length);
    const int position=std::clamp(c.v(2,5),0,99);
    if(sample.pcmData.empty()) {
        DrawRectangle(19,19,68,8,UI_BG);Draw3x5String("EMPTY SLOT",33,20,UI_LABEL);
    } else if(grain) {
        const int size=std::clamp(c.v(2,6),0,99);
        const int density=std::clamp(c.v(2,7),0,99);
        const int scatter=std::clamp(c.v(2,8),0,99);
        const int count=2+density/16;
        const int regionLeft=4+start*96/99;
        const int regionRight=4+end*96/99;
        const int regionSpan=std::max(1,regionRight-regionLeft);
        const int grainWidth=std::min(4+size*12/99,regionSpan);
        const int centre=regionLeft+position*regionSpan/99;
        for(int i=0;i<count;++i) {
            int offset=(((i*29+7)%61)-30)*scatter*regionSpan/(30*99);
            int gx=std::clamp(centre+offset-grainWidth/2,regionLeft,std::max(regionLeft,regionRight-grainWidth));
            int gy=13+(i&1)*3;
            DrawPixelRectLines(gx,gy,grainWidth,17,UI_VALUE);
            if(grainWidth>=4) {
                DrawPixelLine(gx+1,23,gx+grainWidth/2,gy+2,UI_VALUE);
                DrawPixelLine(gx+grainWidth/2,gy+2,gx+grainWidth-2,23,UI_VALUE);
            }
        }
    } else {
        const int divisions=std::clamp(c.v(2,2),1,64);
        const int note=c.track.steps[c.ui.cursorStep].note;
        const int slice=note>=0 ? SliceIndexFromMidi(note,divisions) : 0;
        const int rangeStart=4+start*96/99;
        const int rangeEnd=4+end*96/99;
        const int span=rangeEnd-rangeStart;
        for(int i=1;i<divisions;++i) {
            int px=rangeStart+span*i/divisions;
            DrawPixelLine(px,12,px,14,UI_LABEL);DrawPixelLine(px,31,px,33,UI_LABEL);
        }
        const int sx=rangeStart+span*slice/divisions;
        const int ex=rangeStart+span*(slice+1)/divisions;
        DrawPixelLine(sx,13,ex,13,UI_VALUE);
        DrawPixelLine(sx,13,sx,32,UI_VALUE);DrawPixelLine(ex,13,ex,32,UI_VALUE);
        const int pos=sx+(ex-sx)*position/99;
        Arrow(pos,31,pos,27,UI_ACTIVE);
        if(c.v(2,0)!=0) {
            int ls=std::clamp(c.v(1,3),0,99),le=std::clamp(c.v(1,4),0,99);
            if(le<=ls) le=99;
            const int loopStart=pos+(ex-pos)*ls/99;
            const int loopEnd=pos+(ex-pos)*le/99;
            for(int y=16;y<=30;y+=3) { DrawPixel(loopStart,y,UI_ACTIVE);DrawPixel(loopEnd,y,UI_ACTIVE); }
        }
    }
    // Start/end markers are always the same track/step values as the handles.
    for(int value : {start,end}) {
        int px=4+value*96/99;
        for(int y=12;y<=33;y+=3) DrawPixel(px,y,UI_LABEL);
    }
    const char* sampleNames[]={"SS","SE","LS","LE"};
    const char* grainNames[]={"SS","SE","DRIFT","SPRAY"};
    const char* const* names=grain?grainNames:sampleNames;
    const int values[]={start,end,c.v(1,3),c.v(1,4)};
    for(int i=0;i<4;++i) {
        const int grainXs[]={3,25,47,77};
        const int x=grain?grainXs[i]:3+i*26;
        Tag(c,1,i+1,names[i],x,38);
        Number(values[i],x+MeasureText3x5(names[i])+2,38,c.p(1,i+1).locked?UI_ACTIVE:UI_VALUE,true);
        LockDot(c,1,i+1,grain?x+(i<2?19:26):x+21,35);
        if(c.focused(1,i+1)) {
            const int px=4+std::clamp(values[i],0,99)*96/99;
            // SS/SE are absolute; loop markers above are slice-relative.
            if(i<2) DrawPixelLine(px,12,px,33,UI_ACTIVE);
        }
    }
    if (grain) {
        const char* directions[]={"FWD","REV","RND"};
        Tag(c,2,0,directions[std::clamp(c.v(2,0),0,2)],3,47);
        LockDot(c,2,0,15,46);
    } else {
        // Both choices stay visible: the prior single 1S/LP label made the
        // loop option easy to miss. It remains one existing input target.
        const bool looping=c.v(2,0)!=0;
        for (int i=0;i<2;++i) {
            const int x=i?17:3;
            const char* text=i?"LP":"1S";
            const bool current=looping==(i!=0);
            if (current && !c.focused(2,0)) DrawPixelRectLines(x-1,46,9,7,UI_VALUE);
            DrawSelectableLabel3x5(text,x,47,current&&c.focused(2,0),current?UI_VALUE:UI_LABEL);
        }
        LockDot(c,2,0,2,44);
    }
    char label[40];snprintf(label,sizeof(label),"SMP %02d:%.8s",slot+1,sample.name.c_str());
    Tag(c,2,1,label,3,56);LockDot(c,2,1,79,54);
    if(!grain) {
        Number(c.v(2,2),88,47,UI_VALUE,true);Tag(c,2,2,"DIV",87,56);LockDot(c,2,2,100,53);
    }
    SampleMini(c,3,"CRS",111);SampleMini(c,4,"FNE",135);SampleMini(c,5,"POS",160);
    Envelope(c,1,5,109,11,65);
    DrawPixelLine(kDividerX,10,kDividerX,61,UI_CHROME);
    Pitch(c,9,10);
    DrawConcentricSquares(c.v(1,11),214,11,17,13,false,UI_VALUE);
    snprintf(label,sizeof(label),"BC%02d",c.v(1,11));Tag(c,1,11,label,212,28);LockDot(c,1,11,231,25);
    Level(c,1,12,241,11,"V",239,28);
    if(grain) {
        const char* labels[]={"SIZE","DENS","SCAT"};
        const int xs[]={185,209,234};
        for(int i=0;i<3;++i) {
            const int col=6+i,x=xs[i];
            snprintf(label,sizeof(label),"%d",c.v(2,col));
            Draw5x5String(label,x+7-MeasureText5x5(label)/2,43,c.p(2,col).locked?UI_ACTIVE:UI_VALUE);
            Tag(c,2,col,labels[i],x+7-MeasureText3x5(labels[i])/2,56);
            LockDot(c,2,col,x+18,53);
        }
        DrawPixelLine(184,51,253,51,UI_CHROME);
    } else {
        snprintf(label,sizeof(label),"%.16s",sample.name.c_str());Draw3x5String(label,186,44,UI_LABEL);
        snprintf(label,sizeof(label),"%.2f SEC",sample.pcmData.size()/32000.0);
        Draw3x5String(label,186,54,UI_LABEL);
    }
}
static void UsbSource(const Context& c) {
    Tag(c,1,0,"SRC",8,20);
    char name[30];snprintf(name,sizeof(name),"%.28s",GetUsbCaptureName(GetUsbCaptureIndex()));
    Draw3x5String(name,8,32,UI_VALUE);
    char rate[32];snprintf(rate,sizeof(rate),"%d %d",GetAudioSampleRate(),GetAudioPeriodFrames());
    Draw3x5String(rate,8,42,UI_LABEL);
    Level(c,1,1,218,18,"LVL",212,54);LockDot(c,1,1,231,51);
}
static void Header(const Context& c) {
    // Engine, pattern queue, inspected/live step and tempo all remain visible.
    char text[40];snprintf(text,sizeof(text),"T%d",c.ui.selectedTrack+1);Draw5x5String(text,2,1,UI_VALUE);
    const char* name=c.track.engineType==ENGINE_USB?"USB IN":TrackIsFMPlus(c.track)?LogicalEngineName(LogicalEngineFrom(c.track.engineType,c.algorithm)):TrackIsComb(c.track)?"STRING":
        c.track.engineType==ENGINE_SAMPLER?(c.algorithm==ALGO_GRANULAR?"GRANULAR":"SAMPLER"):
        c.algorithm==ALGO_LATEX?"LATEX":c.algorithm==ALGO_PRISM?"PRISM":c.algorithm==ALGO_RUNG?"RUNG":c.algorithm==ALGO_CARRIER_MOD?"FM":c.algorithm==ALGO_PERC?"PERC":"DUAL OSC";
    Draw5x5String(name,18,1,UI_VALUE);
    if(queuedPattern>=0) snprintf(text,sizeof(text),"P%d>P%d",activePattern+1,queuedPattern+1);
    else snprintf(text,sizeof(text),"P%d",activePattern+1);
    Draw3x5String(text,114,1,UI_LABEL);
    snprintf(text,sizeof(text),"S%02d",(c.inspecting?c.ui.cursorStep:c.ui.playhead)+1);
    Draw3x5String(text,158,1,c.inspecting?UI_ACTIVE:UI_LABEL);
    if(c.inspecting) {
        int locks=0;for(const auto& row:c.params)for(const auto& p:row)if(p.valid&&p.locked)++locks;
        snprintf(text,sizeof(text),"L%02d",locks);Draw3x5String(text,178,1,locks?UI_ACTIVE:UI_LABEL);
    }
    snprintf(text,sizeof(text),"%d",(int)c.ui.tempo);TextRight(text,224,1,UI_VALUE);
    Draw3x5String("BPM",229,1,UI_LABEL);
    DrawHeaderRule();
}
static void FMPlusMachine(const Context& c) {
    DrawPixelLine(181,11,181,62,UI_CHROME);
    for (int row=1; row<=2; ++row) for (int col=0; col<4; ++col) {
        const int x=4+col*44, y=13+(row-1)*24;
        const auto& p=c.p(row,col);
        Tag(c,row,col,p.shortName,x,y);
        LockDot(c,row,col,x+20,y);
        TextRight(p.display,x+37,y,p.locked?UI_ACTIVE:UI_VALUE);
        DrawSlider(p.value,0,127,x,y+12,35,c.focused(row,col),false,UI_VALUE);
    }
    Draw3x5String("AMP",187,12,UI_LABEL);
    DrawPixelRectLines(185,19,67,21,UI_CHROME);
    DrawAdsrEnvelope(c.v(1,4),c.v(1,5),c.v(1,6),c.v(1,7),187,21,63,16,UI_VALUE);
    for (int i=0;i<4;++i) {
        const int x=185+i*17, col=4+i;
        const auto& p=c.p(1,col);
        static const char* const labels[]={"A","D","S","R"};
        Tag(c,1,col,labels[i],x,42);
        LockDot(c,1,col,x+11,42);
        TextRight(p.display,x+15,49,p.locked?UI_ACTIVE:UI_VALUE);
        DrawSlider(p.value,0,99,x,59,12,c.focused(1,col),false,UI_VALUE);
    }
    if (!FMPlusTablesReady()) {
        DrawRectangle(3,27,174,8,UI_BG);
        Draw3x5String("PRIVATE TABLES MISSING",4,28,UI_ACTIVE);
    }
}
static void Draw(const UIState& state) {
    Context c(state);
    Header(c);
    if(TrackIsFMPlus(c.track)) FMPlusMachine(c);
    else if(c.track.engineType==ENGINE_USB) UsbSource(c);
    else if(c.track.engineType==ENGINE_SAMPLER) SampleSource(c);
    else { VoiceMachine(c);VoiceRight(c); }
    // Existing transient readout, fed from the exact binding that is edited.
    if(state.synthGridRow>=1&&state.synthGridRow<=2&&state.synthGridCol>=0&&state.synthGridCol<13) {
        const auto& selected=c.p(state.synthGridRow,state.synthGridCol);
        if(selected.valid) {
            char name[32];
            snprintf(name,sizeof(name),"%s%s",selected.locked?"LOCK ":"",selected.fullName);
            UiCaptureFocusText(name,selected.display);
        }
    }
}
} // namespace EngineUi
