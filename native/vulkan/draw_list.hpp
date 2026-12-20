#pragma once
#ifdef SWITCH_DRAW_WORKERS
#include "switch_workers.hpp"
#endif
#include "mesh.hpp"
#ifdef LIVE_GE
#include "switch_live.hpp"
#include "switch_sprite_rows.hpp"
#ifdef SWITCH_RELEASE
#include "switch_sprite_batch.hpp"
#endif
#endif
#include "scaled_target.hpp"
#include <execution>
#include <exception>
#include <cstdlib>
#include <variant>
#ifdef POWEREDUP_PC_VULKAN
#include "pc_vulkan.hpp"
#endif
#ifdef CASTLE_PROFILE
#include "switch_profile.hpp"
#endif

namespace poweredup::mesh {
#ifdef LIVE_GE
using ActiveSprite=RowSprite;
#else
using ActiveSprite=GeSpriteJob;
#endif
// Reuse only the backing store. Every submission owns its jobs until
// all workers finish, including on an exception or nested submission.
template<class Job>
struct WorkList final : std::vector<Job> {
    inline static thread_local std::vector<Job> spare;
    WorkList(){this->swap(spare);}
    ~WorkList(){this->clear();this->swap(spare);}
};
// Keep submission order inside each row. Split only consecutive strips with
// identical buffer layouts and disjoint color and depth allocations.
template<int S,class Work,class Transaction>
void draw_pass(const Work& work,Transaction& tx) {
    auto bytes=tx.bytes();
    std::span<uint8_t> ram{const_cast<uint8_t*>(bytes.data()),bytes.size()};
    const auto get=[&](size_t i){return std::get_if<Strip>(&work[i]);};
#if defined(SWITCH_RELEASE) && defined(LIVE_RASTER)
    size_t stripEnd=work.size();
    while(stripEnd&&!get(stripEnd-1))--stripEnd;
#endif
#ifdef CASTLE_PROFILE
    const bool serial=castle_profile::singlePass;
#else
    static const bool serial=std::getenv("POWEREDUP_SERIAL_GE")!=nullptr;
#endif
    for(size_t i=0;i<work.size();){
        auto first=get(i);
        if(!first){
#if defined(SWITCH_RELEASE) && defined(LIVE_RASTER)
            if(i<stripEnd && switch_hd::continuationPage>=0)
                switch_hd::costs.splitFlags|=std::holds_alternative<GeClearJob>(work[i])?1u:2u;
            if(auto clear=std::get_if<GeClearJob>(&work[i]))switch_hd::beforeClear(*clear);
#endif
#if defined(SWITCH_RELEASE) && defined(LIVE_GE)
            // A clear, a model or a different surface ends the run. For
            // unrecognized layouts use the original per-job transaction.
            if(!serial&&!tx.regions.full && std::holds_alternative<ActiveSprite>(work[i])){
                std::array<const ActiveSprite*,switch_sprites::limit> group;
                unsigned n=0;
                while(i+n<work.size() && n<group.size()){
                    auto job=std::get_if<ActiveSprite>(&work[i+n]);
                    if(!job)break;
                    group[n++]=job;
                }
                if(n>=2){
                    tx.applySprites({group.data(),n});
                    i+=n;
                    continue;
                }
            }
#endif
            std::visit([&](const auto& job){
#ifdef CASTLE_PROFILE
                castle_profile::Timer timer{std::is_same_v<std::decay_t<decltype(job)>,ActiveSprite>
                    ?castle_profile::sprites:castle_profile::clears};
#endif
                if constexpr(!std::is_same_v<std::decay_t<decltype(job)>,Strip>)tx.apply(job);
            },work[i++]);
            continue;
        }
#ifdef CASTLE_PROFILE
        castle_profile::Timer timer{castle_profile::strips};
#endif
        size_t end=i+1;
        unsigned height=1+(first->data(0xd5)>>10);
        for(;end<work.size();++end){
            auto next=get(end);
            if(!next || first->data(0x9c)!=next->data(0x9c) || first->data(0x9d)!=next->data(0x9d)
               || first->data(0x9e)!=next->data(0x9e) || first->data(0x9f)!=next->data(0x9f))break;
            height=std::max(height,1+(next->data(0xd5)>>10));
        }
        const uint64_t fb=first->data(0x9c),zb=first->data(0x9e);
        const auto color_end=fb+uint64_t(height)*4*(first->data(0x9d)&2047);
        const auto depth_end=zb+uint64_t(height)*2*(first->data(0x9f)&2047);
#ifdef LIVE_GE
        if constexpr(S==1){
            if(end-i>=4){
                bool cpu=live_ge::Renderer::unsupported(*first)!=0;
                for(size_t j=i+1;j<end;++j){
                    if(cpu!=(live_ge::Renderer::unsupported(*get(j))!=0)){end=j;break;}
                }
            }
            auto clear=i?std::get_if<GeClearJob>(&work[i-1]):nullptr;
            bool zero=clear && clear->left==0 && clear->top==0 && clear->right==480 &&
                clear->bottom==272 && clear->color_mask==0xffffffff && clear->clear_depth &&
                !clear->color && !clear->depth && clear->color_base==0x4000000+fb &&
                clear->depth_base==0x4000000+zb && clear->color_stride==512 && clear->depth_stride==512;
            bool more=false;
#if defined(SWITCH_RELEASE) && defined(LIVE_RASTER)
            more=end<stripEnd;
#endif
            if(end-i>=4 && live_ge::submit(get,i,end,ram,zero,more)){
#if defined(SWITCH_RELEASE) && defined(LIVE_RASTER)
                if(live_ge::renderer->pending.tail)return;
#endif
                i=end;
                continue;
            }
        }
#endif
#if defined(SWITCH_RELEASE) && defined(LIVE_RASTER)
        // Measure only software strips between hardware groups. Preserve
        // the first rejection reason, depth state and blend code per window.
        struct SplitTimer {
            uint64_t start=0;
            ~SplitTimer(){if(start)switch_hd::costs.splitCpuUs+=live_ge::us()-start;}
        } splitTimer;
        if(end<stripEnd && switch_hd::continuationPage>=0){
            auto& costs=switch_hd::costs;
            costs.splitFlags|=4;
            costs.splitCpuStrips+=unsigned(end-i);
            if(!costs.splitState)
                costs.splitState=(unsigned(live_ge::Renderer::unsupported(*first))<<24)|
                    (unsigned(end-i<4)<<23)|((first->data(0x23)&1)<<22)|((first->data(0xde)&7)<<19)|
                    ((first->data(0x21)&1)<<18)|(first->data(0xdf)&0xffff);
            splitTimer.start=live_ge::us();
        }
#endif
        bool small=end-i<4;
#ifdef SWITCH_DRAW_WORKERS
        // A single full-screen rectangle can cover the entire image.
        if(small)for(size_t j=i;j<end;++j)
            if(get(j)->maxY-get(j)->minY>=64)small=false;
#endif
        if(serial||small||height<32||height>1024||!(color_end<=zb||depth_end<=fb)){
            for(;i<end;++i)get(i)->template apply<S>(ram);
            continue;
        }
#ifdef SWITCH_DRAW_WORKERS
        constexpr unsigned bands=9;
#else
        constexpr unsigned bands=16;
        std::array<unsigned,bands> indices{};
        for(unsigned b=0;b<bands;++b)indices[b]=b;
#endif
        std::array<std::exception_ptr,bands> errors{};
#ifdef SWITCH_DRAW_WORKERS
        switch_draw::pool.run(bands,[&](unsigned band) noexcept {
#else
        std::for_each(std::execution::par,indices.begin(),indices.end(),[&](unsigned band) noexcept {
#endif
            try {
                for(size_t j=i;j<end;++j)
                    get(j)->template apply<S>(ram,band*height/bands,(band+1)*height/bands);
            } catch(...) {errors[band]=std::current_exception();}
        });
        for(auto& error:errors)if(error)std::rethrow_exception(error);
        i=end;
    }
}

template<class Work,class Transaction>
void draw_list(const Work& work,Transaction& tx) {
#ifdef LIVE_GE
    draw_pass<1>(work,tx);
#else
    auto& screen=hires::screen;
    int target=-1;
    if(screen.scale>1){
        bool hasModel=false;
        for(const auto& item:work){
            auto strip=std::get_if<Strip>(&item);
            if(!strip)continue;
            unsigned fb=strip->data(0x9c);
            if((fb!=0 && fb!=hires::page) || strip->data(0x9e)!=2*hires::page ||
               strip->data(0x9d)!=512 || strip->data(0x9f)!=512 ||
               (strip->data(0xd5)>>10)>=272 || (strip->data(0xd5)&1023)>=512 ||
               (target>=0 && target!=fb)){target=-1;break;}
            target=fb;
            hasModel|=!(strip->data(18)&0x800000);
        }
        if(!hasModel)target=-1;
        if(target>=0){
#ifdef POWEREDUP_PC_VULKAN
            if(pc_vk::render(work,tx,target,[&]{draw_pass<1>(work,tx);},[&]{draw_pass<3>(work,screen);}))return;
#endif
            try {
                screen.begin(tx.bytes(),target);
                switch(screen.scale){
                case 2:draw_pass<2>(work,screen);break;
                case 3:draw_pass<3>(work,screen);break;
                case 4:draw_pass<4>(work,screen);break;
                }
            } catch(const std::exception&){target=-1;}
        }
    }
    draw_pass<1>(work,tx);
    if(target>=0)screen.finish(tx.bytes(),target);
#endif
}
}
