// Explicit live Mac/Pi startup probe: opens the default audio device briefly.
// It uses the app's normal device configuration without loading a project or
// triggering notes.
#ifndef AUDIO_ENGINE_SOURCE
#error "Set AUDIO_ENGINE_SOURCE to an absolute Audio_Engine.cpp path"
#endif
#include AUDIO_ENGINE_SOURCE
#include <chrono>
#include <cstdio>
#include <thread>

int main() {
    const auto start=std::chrono::steady_clock::now();
    InitAudioEngine();
    const bool opened=g_audioInitialized;
    const bool tables=FMPlusTablesReady();
    const int rate=GetAudioSampleRate(),period=GetAudioPeriodFrames();
    const ma_context* context=opened ? ma_device_get_context(&g_audioDevice) : nullptr;
    const bool hardware=context && context->backend!=ma_backend_null;
    const char* backend=context ? ma_get_backend_name(context->backend) : "none";
    if(opened) std::this_thread::sleep_for(std::chrono::milliseconds(250));
    ShutdownAudioEngine();
    const double seconds=std::chrono::duration<double>(std::chrono::steady_clock::now()-start).count();
    std::printf("Audio backend: %s; device: %s; private tables: %s; %d Hz / %d frames; %.3f s including 250 ms stream\n",
                backend,opened?"opened":"FAILED",tables?"ready":"MISSING",rate,period,seconds);
    return opened && tables && hardware ? 0 : 1;
}
