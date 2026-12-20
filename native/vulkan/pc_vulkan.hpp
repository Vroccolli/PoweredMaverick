#pragma once
#include <unordered_map>
#include <cstdarg>
#include <cstdio>
#include <fstream>
#include <future>
#include <chrono>
#include <vulkan/vulkan.h>
#include <windows.h>
#undef small
#include "pc_shader.hpp"
#include "pc_present.hpp"

namespace poweredup {
struct PcSpriteView {
    static const auto& fragments(const GeSpriteJob& j){return j.fragments_;}
    static bool depth(const GeSpriteJob& j){return j.depth_;}
    static auto state(const GeSpriteJob& j){
        auto& p=j.pipeline_;
        unsigned flags=unsigned(p.textured_)|(p.texture_alpha_<<1)|(p.double_color_<<2)|(p.blend_<<3)|
                       (p.write_depth_<<4)|(p.depth_function_<<8);
        return std::array<unsigned,5>{flags,j.z_,j.color_,p.alpha_function_|(p.alpha_reference_<<8)|
                                      (p.alpha_mask_<<16),p.preserve_mask_};
    }
};
}
namespace poweredup::mesh::pc_vk {
using Bytes=std::span<const unsigned char>;
inline void logline(const char* fmt,...){
    if(auto file=std::fopen("vulkan.log","a")){
        va_list args;
        va_start(args,fmt);
        std::vfprintf(file,fmt,args);
        va_end(args);
        std::fclose(file);
    }
}
#include "gpu_vk.hpp"
#undef VKCALL

struct Stream {
    static constexpr unsigned limit=32*1024*1024;
    std::vector<unsigned> words;
    std::array<std::vector<unsigned>,64*34> bins;
    std::unordered_map<const GeTexture*,unsigned> textures;
    unsigned target,scale;
    unsigned append(const void* ptr,size_t bytes){
        auto pos=words.size();
        check(bytes%4==0 && bytes<=limit-pos*4,"Vulkan scene too large");
        words.resize(pos+bytes/4);
        std::memcpy(words.data()+pos,ptr,bytes);
        return unsigned(pos);
    }
    unsigned put(std::initializer_list<unsigned> list){return append(list.begin(),4*list.size());}
    void bin(unsigned kind,unsigned l,unsigned t,unsigned r,unsigned b){
        unsigned j=put({kind,l,t,r,b});
        for(unsigned y=t/8;y<(b+7)/8;y++)for(unsigned x=l/8;x<(r+7)/8;x++)
            bins[64*y+x].push_back(j);
    }
    void clear(const GeClearJob& j){
        if(j.left>=j.right || j.top>=j.bottom)return;
        check(j.right<=512 && j.bottom<=272 &&
              (!j.color_mask || (j.color_base==0x04000000+target && j.color_stride==512)) &&
              (!j.clear_depth || (j.depth_base==0x04000000+2*hires::page && j.depth_stride==512)),
              "Vulkan clear surface");
        bin(0,j.left,j.top,j.right,j.bottom);
        put({j.color_mask,j.color,j.clear_depth?unsigned(j.depth):65536u});
    }
    void sprite(const GeSpriteJob& j){
        const auto& fs=PcSpriteView::fragments(j);
        if(fs.empty())return;
        auto state=PcSpriteView::state(j);
        unsigned first=(fs.front().color_offset-target)/4;
        unsigned last=(fs.back().color_offset-target)/4;
        unsigned l=first%512,t=first/512,r=last%512+1,b=last/512+1;
        check(l<r && t<b && b<=272 && (r-l)*(b-t)==fs.size(),"Vulkan sprite bounds");
        bin(1,l,t,r,b);
        append(state.data(),sizeof(state));
        auto pos=words.size();
        if(state[0]&1){
            check(pos+fs.size()<=limit/4,"Vulkan sprite size");
            words.resize(pos+fs.size());
        }
        unsigned i=0;
        for(unsigned y=t;y<b;++y)for(unsigned x=l;x<r;++x,++i){
            unsigned off=512*y+x;
            check(fs[i].color_offset==target+4*off &&
                  (!PcSpriteView::depth(j)||fs[i].depth_offset==2*hires::page+2*off),"Vulkan sprite layout");
            if(state[0]&1)words[pos+i]=fs[i].texel;
        }
    }
    void strip(const Strip& st){
        auto reg=[&](unsigned op)->unsigned{return st.data(op);};
        unsigned x0=reg(0xd4)&1023,y0=reg(0xd4)>>10,x1=1+(reg(0xd5)&1023),y1=1+(reg(0xd5)>>10);
        check(x0<x1 && y0<y1 && x1<=512 && y1<=272,"Vulkan scissor");
        unsigned tex=0,width=0,height=0;
        if(reg(0x1e)){
            auto& offset=textures[st.tex.get()];
            auto raw=st.tex->pixels();
            width=st.tex->width();height=st.tex->height();
            check(width && height && raw.size()==size_t(width)*height,"Vulkan texture layout");
            if(!offset)offset=append(raw.data(),raw.size()*4);
            tex=offset;
        }
        unsigned flags=unsigned(bool(reg(0x24)))|(bool(reg(0x27))<<1)|((reg(0x23)&&!reg(0xe7))<<2)|
                       (bool(reg(0x21))<<3)|((reg(0x23)?reg(0xde):1)<<8);
        unsigned state=put({tex,width,height,reg(0xc7)|(reg(0xc6)?2u:0u),flags,reg(0xdd),
            reg(0x22)?reg(0xdb):1,reg(0xd8),reg(0xd9),reg(0xda),reg(0xdc),reg(0xe9),
            reg(0xdf),reg(0xe0),reg(0xe1),reg(0xe8)|0xff000000});
        static_assert(sizeof(Point)==40);
        if(st.pts.size()<3)return;
        unsigned start=append(st.pts.data(),st.pts.size()*sizeof(Point));
        for(unsigned i=2;i<st.pts.size();i++){
            unsigned a=i-2+(i&1),b=i-1-(i&1);
            auto& A=st.pts[a];auto& B=st.pts[b];auto& D=st.pts[i];
            if(A.q<=0 || B.q<=0 || D.q<=0)continue;
            float ax=A.x*scale,ay=A.y*scale;
            float area=(B.x*scale-ax)*(D.y*scale-ay)-(B.y*scale-ay)*(D.x*scale-ax);
            if(std::abs(area)<1e-6f || (reg(0x1d)&&((area>0)!=bool(reg(0x9b)))))continue;
            if(area<0){std::swap(a,b);area=-area;}
            auto bound=[](float v,unsigned lo,unsigned hi){return unsigned(std::clamp(v,float(lo),float(hi)));};
            unsigned l=bound(std::min({A.x,B.x,D.x}),x0,x1),t=bound(std::min({A.y,B.y,D.y}),y0,y1);
            unsigned r=bound(std::max({A.x,B.x,D.x})+1,x0,x1),bot=bound(std::max({A.y,B.y,D.y})+1,y0,y1);
            if(l>=r || t>=bot)continue;
            bin(state,l,t,r,bot);
            put({start+10*a,start+10*b,start+10*i,std::bit_cast<unsigned>(area)});
        }
    }
    void snapshot(std::span<const uint8_t> ram,unsigned off){
        target=off;scale=hires::display.scale;
        words.resize(4+bins.size()*2);
        for(auto& list:bins)list.clear();
        textures.clear();
        words[0]=scale;words[3]=target*4;
        check(ram.size()>=0x154000,"Vulkan VRAM size");
        words[1]=append(ram.data()+target,hires::page);
        words[2]=append(ram.data()+2*hires::page,hires::page/2);
    }
    template<class Work>
    void pack(const Work& work){
        for(auto& item:work){
            if(auto s=std::get_if<Strip>(&item))strip(*s);
            else if(auto j=std::get_if<GeClearJob>(&item))clear(*j);
            else sprite(std::get<GeSpriteJob>(item));
        }
        unsigned slot=4;
        for(auto& list:bins){
            words[slot++]=unsigned(words.size());
            if(!list.empty())append(list.data(),list.size()*4);
            words[slot++]=unsigned(words.size());
        }
    }
};
struct Renderer {
    Gpu gpu;
    Stream stream;
    bool ready=false,disabled=false,inFlight=false;
    void wait(){
        if(inFlight){
            gpu.join();
            inFlight=false;
        }
    }
    unsigned finished=0,fallback=0;
    ~Renderer(){
        pc_present::waitForWindow();
        logline("Submitted %u scaled Vulkan passes, %u fallbacks\n",finished,fallback);
    }
    void failed(const std::exception& e,bool fatal){
        if(fatal || !fallback)logline("%s%s\n",e.what(),fatal?" - disabling Vulkan":"");
        disabled|=fatal;
        ++fallback;
    }
};
inline Renderer renderer;
#ifdef PC_VK_REPLAY
template<class Draw>
void compareFrame(const void* pixels,const Stream& stream,Draw software){
    auto target=stream.target;
    auto src=std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(stream.words.data()),stream.words.size()*4);
    hires::display.ram.resize(0x154000*9);
    hires::display.target=target;
    auto prepare=[&]<int B>(unsigned index,unsigned offset){
        auto input=src.subspan(stream.words[index]*4,512*272*B);
        auto dest=hires::display.ram.data()+offset*9;
        for(unsigned y=0;y<816;++y)for(unsigned x=0;x<1536;++x)
            std::memcpy(dest+B*(1536*y+x),input.data()+B*(512*(y/3)+x/3),B);
    };
    prepare.template operator()<4>(1,target);
    prepare.template operator()<2>(2,2*hires::page);
    software();
    auto dump=[](const char* name,const void* image){
        std::ofstream out(std::string(name)+std::to_string(intro::poll)+".rgba",std::ios::binary);
        int stride=name[0]=='g'?1440:1536;
        for(int y=0;y<816;++y)
            out.write(static_cast<const char*>(image)+4*y*stride,1440*4);
    };
    dump("gpu-",pixels);
    dump("cpu-",hires::display.ram.data()+target*9);
 }
#endif
template<class Work,class Transaction,class Native,class Verify>
bool render(const Work& work,Transaction& tx,unsigned target,Native native,Verify verify){
    auto& r=renderer;
    if(r.disabled)return false;
    auto& s=r.stream;
    auto& gpu=r.gpu;
    auto& display=hires::display;
    auto& ref=display.reference[target/hires::page];
    try{
        if(!r.ready){
            gpu.init(pc_shader,Stream::limit,hires::page*32,true);
            pc_present::waitForImage=[](){renderer.wait();};
            r.ready=true;
        }
        s.snapshot(tx.bytes(),target);
    }catch(const std::exception& e){r.failed(e,true);return false;}
    ref.clear();
    display.dib[target/hires::page]=nullptr;
    using Clock=std::chrono::steady_clock;
    auto begin=Clock::now();
    auto ms=[&]{return std::chrono::duration<double,std::milli>(Clock::now()-begin).count();};
    double packed=0,submitted=0;
    // The guest pass writes only to the transaction. The uploader works from
    // its own snapshot and the immutable jobs. Join before releasing either.
    auto upload=[&]{
        try{s.pack(work);}
        catch(const std::exception& e){r.failed(e,false);return false;}
        packed=ms();
        try{
            pc_present::waitForWindow();
            r.wait();
            auto bytes=s.words.size()*4;
            std::memcpy(gpu.mapped[0],s.words.data(),bytes);
            gpu.record(60*s.scale,34*s.scale,bytes);
            gpu.launch();
            r.inFlight=true;
            submitted=ms();
            return true;
        }catch(const std::exception& e){r.failed(e,true);return false;}
    };
    std::future<bool> pending;
    try{pending=std::async(std::launch::async,upload);}
    catch(const std::exception& e){r.failed(e,true);return false;}
    try{native();}
    catch(...){
        if(pending.get())try{r.wait();}catch(const std::exception& e){r.failed(e,true);}
        throw;
    }
    double guest=ms();
    if(!pending.get())return true;
    try{
        auto elapsed=ms();
        auto pixels=static_cast<uint8_t*>(gpu.mapped[1])+target*16;
#ifdef PC_VK_REPLAY
        if(std::getenv("POWEREDUP_VERIFY_VK") && (intro::poll==3480 || intro::poll==3840)){
            r.wait();
            if(s.scale==3)compareFrame(pixels,s,verify);
        }
#endif
        display.target=target;
        display.dib[target/hires::page]=pixels;
        hires::screen.finish(tx.bytes(),target);
        ++r.finished;
#ifdef PC_VK_REPLAY
        if(r.finished%30==0)logline("poll %u input %zu KB pack %.2f submit %.2f guest %.2f cpu %.2f ms\n",
            intro::poll,s.words.size()/256,packed,submitted,guest,elapsed);
#endif
    }catch(const std::exception& e){r.failed(e,true);}
    return true;
}
}
