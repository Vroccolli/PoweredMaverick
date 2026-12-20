#include "switch_state.hpp"
#ifdef CASTLE_NEON
#include <arm_neon.h>
#include "switch_profile.hpp"
#endif
#include <algorithm>
#include "list_textures.hpp"
#ifdef POWEREDUP_PC_VULKAN
#include "switch_live_textures.hpp"
#endif
#include "texture_filter.hpp"
#include "ge_engine.hpp"
#include "ge_texture.hpp"
#ifdef SWITCH_RELEASE
#include "switch_geometry.hpp"
#if (defined(__aarch64__) && defined(__ARM_NEON)) || defined(TEST_SWITCH_VERTEX_MATH)
#include "switch_vertex_math.hpp"
#define POWEREDUP_VECTOR_VERTICES
#endif
#endif
#include <bit>
#include <cmath>
#include <memory>
#include <cstring>
#include <stdexcept>
#ifdef LIVE_GE
#include <memory_resource>
#include "switch_live_textures.hpp"
#endif
namespace poweredup {
namespace mesh {
using U=unsigned;
using V=std::array<float,3>;
using M=std::array<U,256>;
inline float fl(U x){return std::bit_cast<float>(x);}
inline void check(bool b,const char* s){if(!b)throw std::runtime_error(s);}
inline V transform(const U* m,V v,float w=1){
    V r{};
    for(int k=0;k<3;k++)r[k]=v[0]*fl(m[k])+v[1]*fl(m[k+3])+v[2]*fl(m[k+6])+w*fl(m[k+9]);
    return r;
}
inline V unit(V a){
    float l=std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]);
    if(l>0)for(auto& x:a)x/=l;
    return a;
}
inline int ch(U x,int i){return (x>>(8*i))&255;}
struct Point {float x,y,z,q,u,v;std::array<float,4> color;};
struct Strip {
#ifdef SWITCH_RELEASE
    switch_geometry::Mask mask;
#ifdef LIVE_RASTER
    switch_state::Plan planned;
#endif
    // The batch owns immutable model state through the end of draw_list.
    // Standalone strips (including stencil rectangles) own a private copy.
    std::unique_ptr<M> owned;
    const M* commands;
    const M& registers()const{return *commands;}
#else
    M c;
    const M& registers()const{return c;}
#endif
#ifdef LIVE_GE
#ifdef SWITCH_RELEASE
    // Deferred strips borrow disjoint slices of the batch arena through draw
    // and replay. Retired jobs never dereference or free borrowed points.
    struct Points {
        std::unique_ptr<Point[]> owned;
        Point* ptr=nullptr;
        unsigned length=0,limit=0;
        void bind(Point* p,unsigned n){ptr=p;limit=n;length=0;}
        void reserve(unsigned n){
            if(!n)return;
            owned=std::make_unique_for_overwrite<Point[]>(n);
            bind(owned.get(),n);
        }
        unsigned size()const{return length;}
        unsigned capacity()const{return limit;}
        bool empty()const{return !length;}
        Point* data(){return ptr;}
        const Point* data()const{return ptr;}
        Point& operator[](size_t i){return ptr[i];}
        const Point& operator[](size_t i)const{return ptr[i];}
        void push_back(const Point& p){
            check(length<limit,"GE point overflow");
            ptr[length++]=p;
        }
        void assign(const Point* first,const Point* last){
            check(size_t(last-first)<=limit,"GE point copy overflow");
            length=unsigned(last-first);
            std::memcpy(ptr,first,length*sizeof(Point));
        }
        Points& operator=(std::initializer_list<Point> values){
            assign(values.begin(),values.end());return *this;
        }
    } pts;
#else
    // Only the planning thread allocates and frees vertices. Workers finish
    // reading before WorkList releases the strips. Pool the common small
    // buffers, leaving oversized submissions to the upstream allocator.
    static std::pmr::memory_resource* pointPool(){
        static thread_local std::pmr::unsynchronized_pool_resource pool(
            std::pmr::pool_options{64,4096});
        return &pool;
    }
    std::pmr::vector<Point> pts{pointPool()};
#endif
#else
    std::vector<Point> pts;
#endif
    float minY=1e30f,maxY=-1e30f;
    void append(const Point& p){
        minY=std::min(minY,p.y);
        maxY=std::max(maxY,p.y);
        pts.push_back(p);
    }
    std::shared_ptr<const GeTexture> tex;
    U data(int i)const{return registers()[i]&0xffffff;}
    float f(int i)const{return fl(registers()[i]<<8);}
    bool overlaps(U addr,U size)const{
        auto hit=[&](U base,U stride,U bytes){
            uint64_t start=0x4000000u+base;
            return addr<start+uint64_t(stride)*((data(0xd5)>>10)+1)*bytes && start<uint64_t(addr)+size;
        };
        return hit(data(0x9c),data(0x9d)&2047,4)||hit(data(0x9e),data(0x9f)&2047,2);
    }
    static bool ownedBy(const auto& ranges,U addr,U bytes){
        return std::any_of(ranges.begin(),ranges.end(),[&](const auto& r){
            return addr>=r.first && uint64_t(addr)+bytes<=r.second;
        });
    }
    Strip(SamplerCache& cache,GeEngine& g,U n,const psprecomp::GuestMemory& mem,const std::vector<std::pair<U,U>>& ranges
#ifdef SWITCH_RELEASE
          ,bool deferModel=false,const M* snapshot=nullptr,unsigned* samplerReuses=nullptr,
          const SamplerCache::Texture* repeated=nullptr
    ):owned(snapshot?nullptr:std::make_unique<M>(g.commands)),commands(snapshot?snapshot:owned.get()){
#else
    ):c(g.commands){
#endif
        U type=data(18);
        bool skinned=type==0x1c3c2;
        bool spriteUV=type==0x80011e && data(0x1e);
        bool through=spriteUV || (type==0x80011c && !data(0x1e));
        bool effect=type==0x19f;
        check(effect||through||skinned||type==0x1da,"GE unhandled mesh layout");
        U stride=spriteUV?16:through?12:skinned?32:24;
        U addr=g.vertex_address;
        // The game can place a model and its strips together in upper VRAM.
        // Only snapshot that region when both render targets lie below it.
        auto source=[&](U base,uint64_t size){
            return base>=0x08000000 ||
                (base>=0x04154000 && uint64_t(base)+size<=0x04200000 &&
                 data(0x9c)<=0x88000 && data(0x9d)==512 &&
                 data(0x9e)==0x110000 && data(0x9f)==512 && (data(0xd5)>>10)<272);
        };
        // A deferred strip only reads its vertices inside VertexBatch::finish.
        // Check the storage extent now, then validate ownership on that worker.
        check(n<=16384 && source(addr,n*stride) && mem.contains(addr,n*stride),"GE mesh vertices outside RAM");
#ifdef SWITCH_RELEASE
        if(!deferModel || through || !n)
#endif
            check(ownedBy(ranges,addr,n*stride),"GE mesh vertices outside RAM");
#ifdef SWITCH_RELEASE
        if(!deferModel || through || !n)
#endif
            check(data(0xd2)==3 && !data(0x20)&&!data(0x28),"GE mesh pixel format");
        if(data(0x1e)){
            check(!data(0xc6)||data(0xc6)==0x101,"GE mesh filter");
#ifdef POWEREDUP_PC_VULKAN
            tex=liveImages.capture(mem,ranges,registers(),g.palette,true);
#elif defined(SWITCH_RELEASE) && defined(LIVE_GE)
            if(repeated)tex=*repeated;
            else tex=liveImages.capture(mem,ranges,registers(),g.palette,true,samplerReuses);
#else
            auto t=registers();
            t[0xc6]=0xc6000000;
#ifdef LIVE_GE
            tex=liveImages.capture(mem,ranges,t,g.palette);
#else
            tex=cache.capture(mem,ranges,t,g.palette);
#endif
#endif
            check(source(tex->address(),1) && data(0xc9)==0x100,"GE mesh texture mode");
        }
#ifdef SWITCH_RELEASE
        // Matrix state can change at the next command. The release list
        // snapshots it for deferred models. Rectangles need both points now.
        if(!through&&deferModel){
            g.vertex_address=addr+n*stride;
            return;
        }
#endif
        pts.reserve(n==2?4:n);
        buildPoints(g,n,mem,addr);
        g.vertex_address=addr+n*stride;
    }
    template<class State>
    void buildPoints(const State& g,U n,const psprecomp::GuestMemory& mem,U addr){
        const U type=data(18);
        const bool skinned=type==0x1c3c2,effect=type==0x19f;
        const bool spriteUV=type==0x80011e && data(0x1e);
        const bool through=spriteUV || (type==0x80011c && !data(0x1e));
        const U stride=spriteUV?16:through?12:skinned?32:24;
        auto light=unit({f(0x63),f(0x64),f(0x65)});
#ifdef LIVE_GE
        // The entire vertex stream was range checked above. A contiguous
        // mapping avoids repeating address translation for every attribute.
        struct Stream {
            const psprecomp::GuestMemory& memory;
            const uint8_t* src;
            U base;
            U aot_load8(U p)const{return src?src[p-base]:memory.aot_load8(p);}
            U aot_load16(U p)const{
                if(!src)return memory.aot_load16(p);
                uint16_t x;memcpy(&x,src+(p-base),2);return x;
            }
            U aot_load32(U p)const{
                if(!src)return memory.aot_load32(p);
                U x;memcpy(&x,src+(p-base),4);return x;
            }
        };
        Stream stream{mem,mem.raw_pointer(addr,n*stride),addr};
#else
        auto& stream=mem;
#endif
        for(U i=0;i<n;i++,addr+=stride){
            if(through){
                U base=addr+(spriteUV?4:0);
                U color=stream.aot_load32(base);
                Point p{};
                if(spriteUV){p.u=stream.aot_load16(addr);p.v=stream.aot_load16(addr+2);}
                p.x=float(int16_t(stream.aot_load16(base+4)));
                p.y=float(int16_t(stream.aot_load16(base+6)));
                p.z=float(stream.aot_load16(base+8));p.q=1;
                for(int k=0;k<4;k++)p.color[k]=float(ch(color,k));
                append(p);
                continue;
            }
            U a=addr+(skinned?8:0);
            auto s16=[&](U p){return (short)stream.aot_load16(p);};
            V normal{},pos{};
            for(int j=0;j<3;j++){
                normal[j]=effect?0.f:s16(a+(skinned?4:6)+j*2)/32768.f;
                pos[j]=fl(stream.aot_load32(a+12+4*j));
            }
            float clip[4]{};
#ifdef POWEREDUP_VECTOR_VERTICES
#ifdef TEST_SWITCH_VERTEX_MATH
            if constexpr(!std::is_same_v<State,GeEngine>)
#endif
            {
                switch_vertex_math::transform(g,pos,normal,stream,addr,skinned,clip);
                normal=unit(normal);
            }
#ifdef TEST_SWITCH_VERTEX_MATH
            else
#endif
#endif
#if !defined(POWEREDUP_VECTOR_VERTICES) || defined(TEST_SWITCH_VERTEX_MATH)
            {
            if(skinned){
                V p{},r{};
                for(int j=0;j<8;j++){
                    float w=stream.aot_load8(addr+j)/128.f;
                    if(!w)continue;
                    auto b=g.bone.data()+12*j;
                    V wp=transform(b,pos),wn=transform(b,normal,0);
                    for(int k=0;k<3;k++){p[k]+=wp[k]*w;r[k]+=wn[k]*w;}
                }
                pos=p;normal=r;
            }
            pos=transform(g.view.data(),transform(g.world.data(),pos));
            normal=unit(transform(g.world.data(),normal,0));
            for(int j=0;j<4;j++){
                auto m=g.projection.data()+j;
                clip[j]=fl(m[0])*pos[0]+fl(m[4])*pos[1]+fl(m[8])*pos[2]+fl(m[12]);
            }
            }
#endif
            float q=clip[3]?1/clip[3]:0;
            Point p{};
            p.x=clip[0]*q*f(0x42)+f(0x45)-data(0x4c)/16.f;
            p.y=clip[1]*q*f(0x43)+f(0x46)-data(0x4d)/16.f;
            p.z=clip[2]*q*f(0x44)+f(0x47);
            p.q=q;
            p.u=((effect?fl(stream.aot_load32(a)):stream.aot_load16(a)/32768.f)*f(0x48)+f(0x4a))*(tex?tex->width():1);
            p.v=((effect?fl(stream.aot_load32(a+4)):stream.aot_load16(a+2)/32768.f)*f(0x49)+f(0x4b))*(tex?tex->height():1);
            U color=skinned?0xffff:stream.aot_load16(a+4);
            for(int j=0;j<4;j++)p.color[j]=float(((color>>(4*j))&15)*17);
            if(effect)for(int j=0;j<4;j++)p.color[j]=float(ch(stream.aot_load32(a+8),j));
            if(data(0x17)){
                float dot=std::max(0.f,normal[0]*light[0]+normal[1]*light[1]+normal[2]*light[2]);
                for(int k=0;k<3;k++){
                    float amb=!skinned&&(data(0x53)&1)?p.color[k]:ch(data(0x55),k);
                    float dif=!skinned&&(data(0x53)&2)?p.color[k]:ch(data(0x56),k);
                    float val=ch(data(0x54),k)+amb*ch(data(0x5c),k)/255.f;
                    if(data(0x18))val+=(amb*ch(data(0x8f),k)+dif*dot*ch(data(0x90),k))/255.f;
                    p.color[k]=std::min(val,255.f);
                }
                if(skinned||!(data(0x53)&1))p.color[3]=float(data(0x58)&255);
                p.color[3]*=(data(0x5d)&255)/255.f;
            }
            check(std::isfinite(p.x+p.y+p.z+p.u+p.v+q),"GE invalid vertex");
            append(p);
        }
    }
    void rectangle(){
        check(pts.size()==2 && (data(0x12)==0x80011c||data(0x12)==0x80011e),"GE stencil rectangle layout");
        const auto first=pts[0],last=pts[1];
        Point start=last,x=last,y=last;
        start.x=first.x;start.y=first.y;
        x.y=first.y;y.x=first.x;
        start.u=y.u=first.u;start.v=x.v=first.v;
        pts={start,x,y,last};
#ifdef SWITCH_RELEASE
        if(!owned){owned=std::make_unique<M>(*commands);commands=owned.get();}
        (*owned)[0x1d]=0x1d000000;
#else
        c[0x1d]=0x1d000000;
#endif
    }
#ifdef SWITCH_DRAW_WORKERS
    __attribute__((always_inline))
#endif
    U sample(float u,float v)const{
        if(!data(0x1e))return 0xffffffff;
        const bool linear=data(0xc6)!=0;
        if(linear){u-=0.5f;v-=0.5f;}
        int x=int(floorf(u)),y=int(floorf(v));
        // GE mip dimensions are powers of two, including when wrapping negative coordinates.
        auto index=[](int value,U size,bool clamp){
            return clamp?U(std::clamp(value,0,int(size)-1)):U(value)&(size-1);
        };
        auto w=tex->width(),h=tex->height();
        U x0=index(x,w,data(0xc7)&1),y0=index(y,h,data(0xc7)&256)*w;
        auto raw=tex->pixels();
        if(!linear)return raw[y0+x0];
        U x1=index(x+1,w,data(0xc7)&1),y1=index(y+1,h,data(0xc7)&256)*w;
        U a=raw[y0+x0],b=raw[y0+x1],c0=raw[y1+x0],d=raw[y1+x1];
        if(a==b && a==c0 && a==d)return a;
        return filter::sample(a,b,c0,d,u-x,v-y);
    }
    static bool compare(U func,int a,int b){
        switch(func&7){case 0:return false;case 1:return true;case 2:return a==b;case 3:return a!=b;
            case 4:return a<b;case 5:return a<=b;case 6:return a>b;default:return a>=b;}
    }
    template<int S=1>
    void apply(std::span<uint8_t> ram,int startRow=0,int endRow=1024)const {
        int left=data(0xd4)&1023,top=data(0xd4)>>10,right=data(0xd5)&1023,bottom=data(0xd5)>>10;
        U fb=data(0x9c),zb=data(0x9e),fs=data(0x9d)&2047,zs=data(0x9f)&2047;
        left*=S; top*=S; right=(right+1)*S-1; bottom=(bottom+1)*S-1;
        fb*=S*S; zb*=S*S; fs*=S; zs*=S;
        check(bottom<1024*S && fs>right && zs>right && fb+4*(bottom*fs+right+1)<=ram.size() &&
           zb+2*(bottom*zs+right+1)<=ram.size(),"GE mesh surface bounds");
        check(left<=right && top<=bottom,"GE invalid mesh scissor");
        // The parallel workers own disjoint rows. Rectangles assembled from
        // two endpoints have the same vertical extent as those endpoints.
        if(maxY<startRow || minY>=endRow)return;
        const bool straightAlpha=data(0x21) && data(0xdf)==0x32;
        const bool simpleRGB=!data(0xe8) && (!data(0x21)||straightAlpha);
        for(size_t j=2;j<pts.size();j++){
            if((pts[j-2].y<startRow && pts[j-1].y<startRow && pts[j].y<startRow) ||
               (pts[j-2].y>=endRow && pts[j-1].y>=endRow && pts[j].y>=endRow))continue;
            auto a=pts[j-2],b=pts[j-1],d=pts[j];
            if constexpr(S!=1){
                a.x*=S; a.y*=S; b.x*=S; b.y*=S; d.x*=S; d.y*=S;
            }
            if(j&1)std::swap(a,b);
            if(a.q<=0||b.q<=0||d.q<=0)continue;
            auto edge=[](const Point& a,const Point& b,float x,float y){return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);};
            float area=edge(a,b,d.x,d.y);
            if(std::abs(area)<1e-6f || (data(0x1d)&&((area>0)!=bool(data(0x9b)))))continue;
            if(area<0){std::swap(a,b);area=-area;}
            auto lo=[](float v,int l,int h){return int(std::clamp(floorf(v),float(l),float(h+1)));};
            int x0=lo(std::min({a.x,b.x,d.x}),left,right),y0=lo(std::min({a.y,b.y,d.y}),top,bottom);
            int x1=lo(std::max({a.x,b.x,d.x}),left,right),y1=lo(std::max({a.y,b.y,d.y}),top,bottom);
            auto inside=[](float e,const Point& s,const Point& t){return e>0||(e==0&&(s.y>t.y||(s.y==t.y&&s.x<t.x)));};
            for(int y=std::max(y0,startRow*S);y<=std::min({bottom,y1,endRow*S-1});y++)for(int x=x0;x<=std::min(right,x1);x++){
                float l=edge(b,d,x+.5f,y+.5f),m=edge(d,a,x+.5f,y+.5f),n=edge(a,b,x+.5f,y+.5f);
                if(!inside(l,b,d)||!inside(m,d,a)||!inside(n,a,b))continue;
#ifdef SWITCH_DRAW_WORKERS
                auto weights=vdivq_f32(float32x4_t{l,m,n,0.f},vdupq_n_f32(area));
                l=weights[0];m=weights[1];n=weights[2];
#else
                l/=area;m/=area;n/=area;
#endif
                float z=l*a.z+m*b.z+n*d.z;
                if(z<0||z>65535)continue;
                auto depth=ram.data()+zb+2*(y*zs+x);
                auto pixel=ram.data()+fb+4*(y*fs+x);
                uint16_t oldZ;std::memcpy(&oldZ,depth,2);
                bool pass=!data(0x23)||compare(data(0xde),int(z),oldZ);
                if(!pass && (!data(0x24) || !(data(0xdd)&65535)))continue;
#ifdef SWITCH_DRAW_WORKERS
                // A failed stencil with KEEP cannot affect color, depth or stencil.
                if(data(0x24) && !(data(0xdd)&255) &&
                   !compare(data(0xdc),ch(data(0xdc),1)&ch(data(0xdc),2),pixel[3]&ch(data(0xdc),2)))continue;
#endif
                float r=l*a.q,s=m*b.q,t=n*d.q,iq=1/(r+s+t);
                U texel=sample((r*a.u+s*b.u+t*d.u)*iq,(r*a.v+s*b.v+t*d.v)*iq);
                alignas(16) int src[4];
#if defined(_MSC_VER) && defined(_M_X64)
                // Match the scalar order and truncation in four RGBA lanes.
                const auto term=[](float w,const Point& p){
                    return _mm_mul_ps(_mm_set1_ps(w),_mm_loadu_ps(p.color.data()));
                };
                auto rgba=_mm_add_ps(_mm_add_ps(term(l,a),term(m,b)),term(n,d));
                if(data(0x1e)){
                    const auto zero=_mm_setzero_si128();
                    auto bytes=_mm_unpacklo_epi8(_mm_cvtsi32_si128(texel),zero);
                    auto channels=_mm_cvtepi32_ps(_mm_unpacklo_epi16(bytes,zero));
                    rgba=_mm_mul_ps(_mm_mul_ps(_mm_add_ps(rgba,_mm_set1_ps(1)),channels),_mm_set1_ps(1.f/256));
                }else rgba=_mm_add_ps(rgba,_mm_set1_ps(.5f));
                rgba=_mm_max_ps(_mm_setzero_ps(),_mm_min_ps(rgba,_mm_set1_ps(255)));
                _mm_store_si128(reinterpret_cast<__m128i*>(src),_mm_cvttps_epi32(rgba));
#else
#ifdef CASTLE_NEON
                if(castle_profile::useNeon){
                    // Keep the scalar evaluation order and truncate after modulation.
                    auto rgba=vaddq_f32(vaddq_f32(vmulq_n_f32(vld1q_f32(a.color.data()),l),
                                                 vmulq_n_f32(vld1q_f32(b.color.data()),m)),
                                        vmulq_n_f32(vld1q_f32(d.color.data()),n));
                    if(data(0x1e)){
                        auto bytes=vreinterpret_u8_u32(vdup_n_u32(texel));
                        auto channels=vcvtq_f32_u32(vmovl_u16(vget_low_u16(vmovl_u8(bytes))));
                        rgba=vmulq_n_f32(vmulq_f32(vaddq_f32(rgba,vdupq_n_f32(1.f)),channels),1.f/256);
                    }else rgba=vaddq_f32(rgba,vdupq_n_f32(.5f));
                    auto color=vcvtq_s32_f32(rgba);
                    vst1q_s32(src,vmaxq_s32(vdupq_n_s32(0),vminq_s32(color,vdupq_n_s32(255))));
                }else
#endif
                for(int k=0;k<4;k++){
                    float col=l*a.color[k]+m*b.color[k]+n*d.color[k];
                    src[k]=std::clamp(data(0x1e)?int((col+1)*ch(texel,k)/256):int(col+.5f),0,255);
                }
#endif
                if(data(0x22)&&!compare(data(0xdb),src[3]&ch(data(0xdb),2),ch(data(0xdb),1)&ch(data(0xdb),2)))continue;
                if(data(0x27)){
                    U rgb=src[0]|(src[1]<<8)|(src[2]<<16);
                    if(!compare(data(0xd8)&3,rgb&data(0xda),data(0xd9)&data(0xda)))continue;
                }
                bool stencil=!data(0x24)||compare(data(0xdc),ch(data(0xdc),1)&ch(data(0xdc),2),pixel[3]&ch(data(0xdc),2));
                if(data(0x24)){
                    int op=ch(data(0xdd),!stencil?0:!pass?1:2);
                    int st=pixel[3];
                    if(op==1)st=0;
                    else if(op==2)st=ch(data(0xdc),1);
                    else if(op==3)st^=255;
                    else if(op==4)st=std::min(255,st+1);
                    else if(op==5)st=std::max(0,st-1);
                    pixel[3]=(pixel[3]&data(0xe9))|(st&~data(0xe9));
                }
                if(!pass||!stencil)continue;
                if(data(0x23)&&!data(0xe7)){uint16_t out=uint16_t(z);std::memcpy(depth,&out,2);}
                // Alpha and stencil tests, plus any depth write, still run
                // for transparent pixels. Only the RGB calculation is shorter.
                if(simpleRGB){
                    const int a=straightAlpha?src[3]:255;
                    if(a==255){
                        pixel[0]=src[0];pixel[1]=src[1];pixel[2]=src[2];
                    }else if(a!=0){
                        for(int k=0;k<3;++k)pixel[k]=(src[k]*a+pixel[k]*(255-a))/255;
                    }
                    continue;
                }
                for(int k=0;k<3;k++){
                    int value=src[k],old=pixel[k],mask=ch(data(0xe8),k);
                    if(data(0x21)){
                        auto factor=[&](int f,int fix){
                            if(f==2)return src[3];
                            if(f==3)return 255-src[3];
                            if(f==6)return 2*src[3];
                            if(f==7)return std::max(0,255-2*src[3]);
                            check(f==10,"GE mesh blend factor");
                            return ch(data(fix),k);
                        };
                        U blend=data(0xdf);
                        int A=value*factor(blend&15,0xe0),B=old*factor((blend>>4)&15,0xe1);
                        value=std::clamp(((blend>>8)==2?B-A:A+B)/255,0,255);
                    }
                    pixel[k]=(value&~mask)|(old&mask);
                }
            }
        }
    }
};
}
}
