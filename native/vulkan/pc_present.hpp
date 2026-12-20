#pragma once
#include <future>
#include <cstring>
#include <vector>
#include <cstdint>

namespace poweredup::pc_present {
// A single pending presentation is shared by the Windows view and the
// Vulkan uploader. Both must finish using a page before we reuse it.
// Only the game thread publishes futures and starts new submissions.
inline std::shared_future<bool> pending;
inline void waitForWindow(){
    if(pending.valid())pending.wait();
}
inline void (*waitForImage)()=nullptr;

struct Present {
    HDC screen=nullptr;
    HWND owner=nullptr;
    const uint8_t* source=nullptr;
    bool finish(){
        if(!screen)return false;
        bool shown=pending.get();
        pending={};
        ReleaseDC(owner,screen);
        screen=nullptr;
        return shown;
    }
    template<class Draw>
    bool start(HWND window,std::vector<uint32_t>& pixels,Draw draw){
        if(!source)return false;
        owner=window;
        screen=GetDC(window);
        RECT area{};
        GetClientRect(window,&area);
        auto copy=[&,image=source]{
            if(waitForImage)waitForImage();
            std::memcpy(pixels.data(),image,pixels.size()*4);
        };
        source=nullptr;
        if(!screen){copy();return false;}
        auto task=[dc=screen,area,copy,draw]{
            try{
                copy();
                bool shown=draw(dc,area);
                GdiFlush();
                return shown;
            }catch(...){return false;}
        };
        try{pending=std::async(std::launch::async,task).share();}
        catch(...){
            ReleaseDC(owner,screen);
            screen=nullptr;
            copy();
            return false;
        }
        return true;
    }
};
}
