#pragma once
#include "FMPlus_Reference.hpp"
#include <array>
#include <cstdint>
#include <cstring>
#include <fstream>

namespace FMPlus {
// Call only before starting the audio device. The rendering path receives a
// const reference and never performs filesystem access or allocates memory.
inline bool LoadTables(const char* path,Tables& tables) {
    std::ifstream f(path,std::ios::binary);
    char magic[4];
    if(!f.read(magic,4) || std::memcmp(magic,"FMP2",4)!=0) return false;
    auto readEntry=[&](const char* expected,uint32_t* dest,uint32_t count)->bool {
        char name[8];unsigned char length[4];
        if(!f.read(name,8) || !f.read(reinterpret_cast<char*>(length),4)) return false;
        char padded[8]{};std::strncpy(padded,expected,8);
        const uint32_t n=uint32_t(length[0])|(uint32_t(length[1])<<8)|
                         (uint32_t(length[2])<<16)|(uint32_t(length[3])<<24);
        if(std::memcmp(name,padded,8)!=0 || n!=count) return false;
        uint64_t checksum=14695981039346656037ull;
        for(uint32_t i=0;i<n;++i) {
            unsigned char b[3];
            if(!f.read(reinterpret_cast<char*>(b),3)) return false;
            for(unsigned char byte : b) checksum=(checksum^byte)*1099511628211ull;
            dest[i]=uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16);
        }
        unsigned char stored[8];
        if(!f.read(reinterpret_cast<char*>(stored),8)) return false;
        uint64_t expectedChecksum=0;
        for(int i=0;i<8;++i) expectedChecksum|=uint64_t(stored[i])<<(8*i);
        return checksum==expectedChecksum;
    };
    if(!readEntry("wave",tables.wave.data(),tables.wave.size()) ||
       !readEntry("pitch",tables.pitch.data(),tables.pitch.size()) ||
       !readEntry("tone",tables.tone.data(),tables.tone.size()) ||
       !readEntry("decay",tables.decay.data(),tables.decay.size()) ||
       !readEntry("kernel",tables.sawKernel.data(),tables.sawKernel.size()) ||
       !readEntry("filter",tables.sawFilter.data(),tables.sawFilter.size()) ||
       !readEntry("detune",tables.sawDetune.data(),tables.sawDetune.size())) return false;
    return f.peek()==std::char_traits<char>::eof();
}
} // namespace FMPlus
