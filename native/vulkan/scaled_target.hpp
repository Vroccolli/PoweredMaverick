#pragma once
#include "render_scale.hpp"
#include "clear_rows.hpp"
#include "ge_sprite.hpp"

namespace poweredup::hires {
// Separate display-only color and depth. The guest always sees the native pass.
struct Target {
    int& scale=display.scale;
    std::span<const uint8_t> bytes()const{return display.ram;}
    template<int B>
    void expand(std::span<const uint8_t> src,unsigned off){
        auto dst=display.ram.data()+off*scale*scale;
        for(int y=0;y<272;y++){
            for(int x=0;x<512;x++)
                for(int i=0;i<scale;i++)
                    std::memcpy(dst+(x*scale+i)*B,src.data()+off+(512*y+x)*B,B);
            int pitch=512*scale*B;
            for(int i=1;i<scale;i++)std::memcpy(dst+i*pitch,dst,pitch);
            dst+=pitch*scale;
        }
    }
    void begin(std::span<const uint8_t> src,unsigned off){
        display.target=off;
#ifdef POWEREDUP_PC_VULKAN
        display.dib[off/page]=nullptr;
#endif
        display.reference[off/page].clear();
        display.ram.resize(0x154000*scale*scale);
        expand<4>(src,off);
        expand<2>(src,2*page);
    }
    void finish(std::span<const uint8_t> src,unsigned off){
        display.reference[off/page].assign(src.begin()+off,src.begin()+off+page);
    }
    void apply(const GeSpriteJob& j){j.apply(display.ram);}
    void apply(GeClearJob j){
        constexpr unsigned base=0x04000000;
        if(j.left>=j.right || j.top>=j.bottom)return;
        if(j.right>512 || j.bottom>272 ||
           (j.color_mask && (j.color_base!=base+display.target||j.color_stride!=512)) ||
           (j.clear_depth && (j.depth_base!=base+2*page||j.depth_stride!=512)))
            throw std::runtime_error("Unsupported scaled clear");
        j.color_base=base+(j.color_base-base)*scale*scale;
        j.depth_base=base+(j.depth_base-base)*scale*scale;
        j.color_stride*=scale; j.depth_stride*=scale;
        j.left*=scale; j.top*=scale; j.right*=scale; j.bottom*=scale;
        if(!clear_rows(display.ram,j,true))throw std::runtime_error("Overlapping scaled clear");
    }
};
inline Target screen;
}
