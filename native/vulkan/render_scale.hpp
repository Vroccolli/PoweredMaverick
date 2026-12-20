#pragma once
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace poweredup::hires {
constexpr unsigned page=512*272*4;
struct Screen {
    int scale=1;
    unsigned target=0;
    std::vector<std::uint8_t> ram,reference[2];
#ifdef POWEREDUP_PC_VULKAN
    // Each GPU output page is packed in Windows DIB order, unlike ram.
    const std::uint8_t* dib[2]{};
#endif
    void select(int value){
#ifdef POWEREDUP_PC_VULKAN
        dib[0]=dib[1]=nullptr;
#endif
        scale=value>=2 && value<=4?value:1;
        for(auto& image:reference)image.clear();
    }
    const std::uint8_t* lookup(unsigned address,std::span<const std::uint8_t> scan,unsigned stride)const{
        unsigned off=address-0x04000000;
        if(scale==1 || stride!=512 || (off!=0 && off!=page) || scan.empty() || scan.size()>page)return nullptr;
        auto& ref=reference[off/page];
        if(ref.empty() || std::memcmp(ref.data(),scan.data(),scan.size()))return nullptr;
#ifdef POWEREDUP_PC_VULKAN
        if(dib[off/page])return dib[off/page];
#endif
        return ram.data()+off*scale*scale;
    }
};
inline Screen display;
}
