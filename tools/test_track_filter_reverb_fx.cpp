#include "../src/Formant_Filter_FX.hpp"
#include "../src/Dense_Reverb_FX.hpp"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>

static void testFormant() {
    constexpr float rates[]={32000.0f,44100.0f,48000.0f,96000.0f};
    for (float rate : rates) {
        FormantFilterFX a,u;
        assert(a.process(0.7f,0,50,75,0,0,rate)==0.7f);
        a.reset();
        float difference=0.0f, energyA=0.0f, energyU=0.0f;
        for (int i=0;i<4096;++i) {
            const float x=i==0 ? 1.0f : 0.0f;
            const float ya=a.process(x,0,50,75,0,99,rate);
            const float yu=u.process(x,99,50,75,0,99,rate);
            assert(std::isfinite(ya) && std::isfinite(yu));
            difference+=std::fabs(ya-yu);
            energyA+=ya*ya; energyU+=yu*yu;
        }
        assert(difference>0.25f && energyA>0.001f && energyU>0.001f);
        a.reset();
        for (int i=0;i<2048;++i)
            assert(a.process(0.0f,0,50,75,0,99,rate)==0.0f);
    }
    FormantFilterFX fx;
    for (int i=0;i<100000;++i) {
        const float x=0.7f*std::sin(i*0.019f);
        const float y=fx.process(x,(i/139)%100,(i/149)%100,(i/157)%100,
                                 (i/163)%100,(i/181)%100,48000.0f);
        assert(std::isfinite(y) && std::fabs(y)<5.0f);
    }
}

static void testReverb() {
    constexpr float rates[]={32000.0f,44100.0f,48000.0f,96000.0f};
    for (float rate : rates) {
        DenseReverbFX dense,sparse;
        assert(dense.process(0.7f,70,70,40,90,0,rate)==0.7f);
        dense.reset();
        float peak=0.0f,difference=0.0f;
        for (int i=0;i<20000;++i) {
            const float x=i==0 ? 1.0f : 0.0f;
            const float yd=dense.process(x,80,85,40,99,99,rate);
            const float ys=sparse.process(x,10,20,0,0,99,rate);
            assert(std::isfinite(yd) && std::isfinite(ys));
            peak=std::fmax(peak,std::fabs(yd));
            difference+=std::fabs(yd-ys);
        }
        assert(peak>0.01f && difference>0.5f);
        dense.reset();
        for (int i=0;i<3*DenseReverbFX::kCombSize;++i)
            assert(dense.process(0.0f,80,85,40,99,99,rate)==0.0f);
    }
    DenseReverbFX fx;
    for (int i=0;i<100000;++i) {
        const float x=0.7f*std::sin(i*0.013f);
        const float y=fx.process(x,(i/311)%100,(i/401)%100,(i/503)%100,
                                 (i/607)%100,(i/701)%100,48000.0f);
        assert(std::isfinite(y) && std::fabs(y)<8.0f);
    }

    DenseReverbFX shortTail,longTail;
    double shortLate=0.0,longLate=0.0;
    for (int i=0;i<48000;++i) {
        const float x=i==0 ? 1.0f : 0.0f;
        const float ys=shortTail.process(x,65,0,30,80,99,48000.0f);
        const float yl=longTail.process(x,65,99,30,80,99,48000.0f);
        if (i>24000) { shortLate+=ys*ys; longLate+=yl*yl; }
    }
    assert(longLate>shortLate*100.0 && longLate>0.00001);
}

static void benchmark() {
    static FormantFilterFX formants[8];
    static DenseReverbFX reverbs[8];
    volatile float sink=0.0f;
    const auto start=std::chrono::steady_clock::now();
    for (int i=0;i<48000;++i) for (int t=0;t<8;++t) {
        const float x=i%4000==0 ? 0.25f : 0.0f;
        const float f=formants[t].process(x,40,50,60,20,70,48000.0f);
        sink+=reverbs[t].process(f,60,60,30,70,50,48000.0f);
    }
    const double elapsed=std::chrono::duration<double>(
        std::chrono::steady_clock::now()-start).count();
    std::printf("formant=%zu bytes/track, reverb=%zu bytes/track; 8 tracks x 1 s chained=%.4f s, sink=%g\n",
        sizeof(FormantFilterFX),sizeof(DenseReverbFX),elapsed,static_cast<double>(sink));
    assert(sizeof(DenseReverbFX)<80000);
}

int main() {
    testFormant();
    testReverb();
    benchmark();
    std::puts("formant/reverb: all tests passed");
}
