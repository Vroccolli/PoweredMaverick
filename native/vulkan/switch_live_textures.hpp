#pragma once
#include <cstring>
#include <memory>
namespace poweredup::mesh {
// Keep immutable decoded images across lists only while the original indexed
// bytes, sampler state, palette and ownership still match the new request.
struct LiveImages {
    struct Slot {
        SamplerCache::Entry entry;
        std::vector<uint8_t> bytes;
    };
    Slot slots[48];
    unsigned cursor=0;
    unsigned recent=0;
    size_t used=0;
    SamplerCache::Texture capture(const psprecomp::GuestMemory& mem,const SamplerCache::Ranges& ranges,
                                  const SamplerCache::Words& cmd,const GePalette& palette,
                                  bool meshFilter=false,unsigned* hits=nullptr){
        const std::array<unsigned,8> key{cmd[0xa0],cmd[0xa8],cmd[0xb8],cmd[0xc2],cmd[0xc3],cmd[0xc5],cmd[0xc7],
                                         meshFilter?0xc6000000u:cmd[0xc6]};
        auto matches=[&](const SamplerCache::Entry& e){
            return e.texture && e.key==key && e.palette.valid_bytes==palette.valid_bytes &&
                   e.palette.bytes==palette.bytes;
        };
        auto active=SamplerCache::active;
        if(active){
            // Keep only an index. The current list must still match every
            // sampler field and the complete palette, even after eviction.
            if(matches(active->entries[recent])){
                if(hits)++*hits;
                return active->entries[recent].texture;
            }
            for(unsigned i=0;i<active->entries.size();i++)if(i!=recent && matches(active->entries[i])){
                recent=i;
                return active->entries[i].texture;
            }
        }
        for(auto& slot:slots){
            if(!matches(slot.entry))continue;
            auto addr=slot.entry.texture->address();
            auto n=slot.bytes.size();
            if(!std::any_of(ranges.begin(),ranges.end(),[&](auto r){return r.first<=addr && uint64_t(addr)+n<=r.second;}))break;
            auto src=mem.raw_pointer(addr,n);
            if(!src || std::memcmp(src,slot.bytes.data(),n))continue;
            if(active){
                recent=active->next++%active->entries.size();
                active->entries[recent]=slot.entry;
            }
            return slot.entry.texture;
        }
        // The mesh renderer applies filtering during sampling. Only a
        // cache miss needs a separate unfiltered command array for decode.
        auto tex=[&]{
            if(!meshFilter)return SamplerCache::capture(mem,ranges,cmd,palette);
            auto normalized=cmd;
            normalized[0xc6]=0xc6000000u;
            return SamplerCache::capture(mem,ranges,normalized,palette);
        }();
        if(active)recent=(active->next-1)%active->entries.size();
        auto format=cmd[0xc3]&0xffffff;
        if(format<4||format>7)return tex;
        auto n=tex->stride()*tex->height()*(4u<<(format-4))/8;
        auto src=mem.raw_pointer(tex->address(),n);
        if(src && n && n<=512*1024){
            size_t cost=n+tex->pixels().size_bytes();
            auto& slot=slots[cursor%48];
            if(slot.entry.texture)used-=slot.bytes.size()+slot.entry.texture->pixels().size_bytes();
            slot={};
            if(used+cost<=16*1024*1024){
                slot.bytes.assign(src,src+n);
                slot.entry={tex,key,palette};
                used+=cost;
            }
            cursor++;
        }
        return tex;
    }
};
inline thread_local LiveImages liveImages;
}
