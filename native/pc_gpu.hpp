#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <unordered_map>
#include <vector>
#include <variant>
#undef small
#undef near
#undef far
#include <cstdio>
#include "shader.hpp"

namespace poweredup::pcgpu {
using Microsoft::WRL::ComPtr;
using U=unsigned;
using mesh::Point;
using mesh::Strip;
inline void ok(HRESULT result) {
    if(FAILED(result)) throw std::runtime_error("D3D11 HRESULT "+std::to_string(result));
}
struct Vertex { Point p; U state; };
struct Mode {
    U depth=1,write=0,stencil=0,ops=0,keep=255,blend=0,fixA=0,fixB=0,mask=0;
    int x=0,y=0,r=512,b=272;
    bool operator==(const Mode&)const=default;
};
struct Batch { Mode mode; U start,count; };
struct Scene {
    std::vector<Vertex> vertices;
    std::vector<U> words;
    std::vector<Batch> batches;
    std::unordered_map<const GeTexture*,U> textures;
    U target=0;
    bool touchesPadding=false;
    void reset(U offset) {
        vertices.clear();words.clear();batches.clear();textures.clear();target=offset;touchesPadding=false;
    }
    void submit(const Mode& m,U start) {
        U n=U(vertices.size())-start;
        if(!n)return;
        if(!batches.empty() && batches.back().mode==m) batches.back().count+=n;
        else batches.push_back({m,start,n});
    }
    void rect(const Mode& m,U state,float x,float y,float w,float h,float z,U color) {
        touchesPadding|=x+w>480;
        Point p{x,y,z,1,0,0};
        for(int k=0;k<4;k++)p.color[k]=float((color>>(k*8))&255);
        Point q=p,r=p,s=p;
        q.x+=w;q.u=w;r.y+=h;r.v=h;s.x+=w;s.u=w;s.y+=h;s.v=h;
        U start=U(vertices.size());
        for(auto& v:{p,q,r,r,q,s})vertices.push_back({v,state});
        submit(m,start);
    }
    void add(const GeClearJob& j) {
        if(j.left>=j.right || j.top>=j.bottom)return;
        mesh::check(j.right<=512 && j.bottom<=272 &&
            (!j.color_mask || (j.color_stride==512 && j.color_base==0x4000000+target)) &&
            (!j.clear_depth || (j.depth_stride==512 && j.depth_base==0x4110000)),"clear layout");
        Mode m;
        m.mask=(~j.color_mask)&0xffffff;
        m.write=j.clear_depth;
        m.keep=(~j.color_mask)>>24;
        if(m.keep!=255){m.stencil=1|((j.color>>24)<<8)|0xff0000;m.ops=2<<16;}
        U state=U(words.size());
        words.insert(words.end(),{0,0,0,0,1,1,0,0});
        rect(m,state,float(j.left),float(j.top),float(j.right-j.left),float(j.bottom-j.top),j.depth,j.color);
    }
    void add(const GeSpriteJob& j) {
        auto& f=j.fragments_;
        if(f.empty())return;
        auto& p=j.pipeline_;
        Mode m;
        m.depth=p.depth_function_;m.write=p.write_depth_;
        m.mask=p.preserve_mask_&0xffffff;m.blend=p.blend_?0x32:0;
        U flags=257|(!p.texture_alpha_?4:0)|(p.double_color_?8:0);
        // Fragments have already been sampled in PSP order. Group contiguous
        // rows for one draw per sprite, preserving clipped lines and flips.
        for(size_t a=0;a<f.size();) {
            U pos=(f[a].color_offset-target)/4;
            mesh::check(pos<512*272,"sprite target");
            U width=1;
            while(a+width<f.size() && width<512-pos%512 &&
                f[a+width].color_offset==f[a].color_offset+width*4)++width;
            size_t end=a+width;
            while(end+width<=f.size() && f[end].color_offset==f[end-width].color_offset+2048 &&
                  f[end+width-1].color_offset==f[end].color_offset+(width-1)*4)end+=width;
            U height=U((end-a)/width);
            mesh::check(pos/512+height<=272,"sprite extent");
            U state=U(words.size());
            words.insert(words.end(),{state+8,p.textured_?width:0,height,flags,
                p.alpha_function_|(p.alpha_reference_<<8)|(p.alpha_mask_<<16),1,0,0});
            for(size_t k=a;k<end;k++){
                if(j.depth_)mesh::check(f[k].depth_offset==0x110000+(f[k].color_offset-target)/2,"sprite depth");
                if(p.textured_)words.push_back(f[k].texel);
            }
            rect(m,state,float(pos%512),float(pos/512),float(width),float(height),j.z_,j.color_);
            a=end;
        }
    }
    void add(const Strip& s) {
        Mode m;
        auto d=[&](int op){return s.data(op);};
        m.x=d(0xd4)&1023;m.y=d(0xd4)>>10;m.r=(d(0xd5)&1023)+1;m.b=(d(0xd5)>>10)+1;
        m.depth=d(0x23)?d(0xde)&7:1;m.write=d(0x23)&&!d(0xe7);
        if(d(0x24)){m.stencil=d(0xdc)|0x1000000;m.ops=d(0xdd);m.keep=d(0xe9);}
        m.mask=d(0xe8);
        U flags=(d(0xc7)&257)|(d(0xc6)?2:0);
        if(d(0x21)){
            m.blend=d(0xdf);m.fixA=d(0xe0);m.fixB=d(0xe1);
            if((m.blend&15)==6 || ((m.blend>>4)&15)==7)flags|=16;
        }
        U w=0,h=0,base=0;
        if(d(0x1e)) {
            auto [it,first]=textures.emplace(s.tex.get(),U(words.size()));
            base=it->second;w=s.tex->width();h=s.tex->height();
            if(first){auto raw=s.tex->pixels();words.insert(words.end(),raw.begin(),raw.end());}
        }
        U state=U(words.size()),start=U(vertices.size());
        words.insert(words.end(),{base,w,h,flags,d(0x22)?d(0xdb):1,d(0x27)?d(0xd8)&3:1,d(0xd9),d(0xda)});
        for(size_t j=2;j<s.pts.size();j++){
            auto& a=s.pts[j-2+(j&1)];auto& b=s.pts[j-1-(j&1)];auto& c=s.pts[j];
            if(a.q<=0 || b.q<=0 || c.q<=0)continue;
            float area=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
            if(std::abs(area)<1e-6f || (d(0x1d)&&((area>0)!=bool(d(0x9b)))))continue;
            touchesPadding|=m.r>480 && (a.x>480 || b.x>480 || c.x>480);
            vertices.push_back({a,state});vertices.push_back({b,state});vertices.push_back({c,state});
        }
        submit(m,start);
    }
};
struct Device {
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11InputLayout> layout;
    ComPtr<ID3D11RasterizerState> raster;
    ComPtr<ID3D11Buffer> vb,atlas;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11Texture2D> color,depth,readColor,initial;
    ComPtr<ID3D11RenderTargetView> rtv;
    ComPtr<ID3D11DepthStencilView> dsv;
    std::unordered_map<std::string,ComPtr<ID3D11BlendState>> blends;
    std::unordered_map<std::string,ComPtr<ID3D11DepthStencilState>> tests;
    U scale=0,vcap=0,acap=0,fastClears=0;
    Scene scene;
    std::vector<U> packed;
    ComPtr<ID3DBlob> compile(const char* entry,const char* profile){
        ComPtr<ID3DBlob> blob,error;
        auto hr=D3DCompile(shader,sizeof(shader)-1,nullptr,nullptr,nullptr,entry,profile,
                           D3DCOMPILE_OPTIMIZATION_LEVEL3,0,&blob,&error);
        if(FAILED(hr) && error)fprintf(stderr,"%s\n",(char*)error->GetBufferPointer());
        ok(hr);return blob;
    }
    Device() {
        D3D_FEATURE_LEVEL level;
        ok(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_HARDWARE,nullptr,0,nullptr,0,
                             D3D11_SDK_VERSION,&dev,&level,&ctx));
        mesh::check(level>=D3D_FEATURE_LEVEL_11_0,"Direct3D 11 hardware required");
        auto v=compile("vs","vs_5_0"),p=compile("ps","ps_5_0");
        ok(dev->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs));
        ok(dev->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps));
        static_assert(sizeof(Vertex)==44);
        D3D11_INPUT_ELEMENT_DESC elements[]={
            {"POSITION",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,0},
            {"TEXCOORD",0,DXGI_FORMAT_R32G32_FLOAT,0,16},
            {"COLOR",0,DXGI_FORMAT_R32G32B32A32_FLOAT,0,24},
            {"STATE",0,DXGI_FORMAT_R32_UINT,0,40}};
        ok(dev->CreateInputLayout(elements,4,v->GetBufferPointer(),v->GetBufferSize(),&layout));
        D3D11_RASTERIZER_DESC rd{};
        rd.FillMode=D3D11_FILL_SOLID;rd.CullMode=D3D11_CULL_NONE;
        rd.ScissorEnable=TRUE;rd.DepthClipEnable=TRUE;
        ok(dev->CreateRasterizerState(&rd,&raster));
        ctx->RSSetState(raster.Get());ctx->IASetInputLayout(layout.Get());
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
        ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> adapter;DXGI_ADAPTER_DESC desc{};
        ok(dev.As(&dx));ok(dx->GetAdapter(&adapter));ok(adapter->GetDesc(&desc));
        initDisplay();
        fprintf(stderr,"GPU Direct3D 11: %ls\n",desc.Description);
    }
    void resize(U s) {
        if(s==scale)return;
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        D3D11_TEXTURE2D_DESC t{};
        t.Width=512*s;t.Height=272*s;t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;
        makePages(t);
        t.Format=DXGI_FORMAT_R24G8_TYPELESS;
        ok(dev->CreateTexture2D(&t,nullptr,initial.ReleaseAndGetAddressOf()));
        D3D11_DEPTH_STENCIL_VIEW_DESC ds{};
        ds.Format=DXGI_FORMAT_D24_UNORM_S8_UINT;ds.ViewDimension=D3D11_DSV_DIMENSION_TEXTURE2D;
        ok(dev->CreateDepthStencilView(depth.Get(),&ds,dsv.ReleaseAndGetAddressOf()));
        D3D11_VIEWPORT vp{0,0,float(t.Width),float(t.Height),0,1};
        ctx->RSSetViewports(1,&vp);
        packed.resize(t.Width*t.Height);scale=s;
    }
    void upload(ComPtr<ID3D11Buffer>& buffer,U& capacity,const void* bytes,size_t size,U bind){
        mesh::check(size && size<=128*1024*1024,"GPU upload size");
        if(size>capacity) {
            D3D11_BUFFER_DESC b{};b.ByteWidth=U((size+65535)&~size_t(65535));
            b.BindFlags=bind;b.Usage=D3D11_USAGE_DYNAMIC;b.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
            ok(dev->CreateBuffer(&b,nullptr,buffer.ReleaseAndGetAddressOf()));
            if(bind==D3D11_BIND_SHADER_RESOURCE){
                D3D11_SHADER_RESOURCE_VIEW_DESC desc{};
                desc.Format=DXGI_FORMAT_R32_UINT;desc.ViewDimension=D3D11_SRV_DIMENSION_BUFFER;
                desc.Buffer.NumElements=b.ByteWidth/4;
                ok(dev->CreateShaderResourceView(buffer.Get(),&desc,srv.ReleaseAndGetAddressOf()));
            }
            capacity=b.ByteWidth;
        }
        D3D11_MAPPED_SUBRESOURCE map{};
        ok(ctx->Map(buffer.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&map));
        memcpy(map.pData,bytes,size);ctx->Unmap(buffer.Get(),0);
    }
    void bind(const Mode& m){
        static const D3D11_COMPARISON_FUNC funcs[]={D3D11_COMPARISON_NEVER,D3D11_COMPARISON_ALWAYS,
            D3D11_COMPARISON_EQUAL,D3D11_COMPARISON_NOT_EQUAL,D3D11_COMPARISON_LESS,
            D3D11_COMPARISON_LESS_EQUAL,D3D11_COMPARISON_GREATER,D3D11_COMPARISON_GREATER_EQUAL};
        static const D3D11_STENCIL_OP ops[]={D3D11_STENCIL_OP_KEEP,D3D11_STENCIL_OP_ZERO,
            D3D11_STENCIL_OP_REPLACE,D3D11_STENCIL_OP_INVERT,D3D11_STENCIL_OP_INCR_SAT,D3D11_STENCIL_OP_DECR_SAT};
        D3D11_DEPTH_STENCIL_DESC ds{};
        ds.DepthEnable=TRUE;ds.DepthFunc=funcs[m.depth&7];
        ds.DepthWriteMask=m.write?D3D11_DEPTH_WRITE_MASK_ALL:D3D11_DEPTH_WRITE_MASK_ZERO;
        ds.StencilEnable=m.stencil!=0;ds.StencilReadMask=BYTE(m.stencil>>16);ds.StencilWriteMask=BYTE(~m.keep);
        auto op=[](U x){return ops[(x&255)<6?(x&255):0];};
        ds.FrontFace=ds.BackFace={op(m.ops),op(m.ops>>8),op(m.ops>>16),funcs[m.stencil&7]};
        auto& test=tests[std::string((const char*)&ds,sizeof(ds))];
        if(!test)ok(dev->CreateDepthStencilState(&ds,&test));
        ctx->OMSetDepthStencilState(test.Get(),(m.stencil>>8)&255);
        D3D11_BLEND_DESC bs{};auto& b=bs.RenderTarget[0];
        b.BlendEnable=m.blend!=0;
        b.BlendOp=(m.blend>>8)==2?D3D11_BLEND_OP_REV_SUBTRACT:D3D11_BLEND_OP_ADD;
        b.BlendOpAlpha=D3D11_BLEND_OP_ADD;b.SrcBlendAlpha=D3D11_BLEND_ONE;b.DestBlendAlpha=D3D11_BLEND_ZERO;
        float factors[4]={1,1,1,1};
        auto factor=[&](U f,U fix){
            if(f==2 || f==6)return D3D11_BLEND_SRC_ALPHA;
            if(f==3 || f==7)return D3D11_BLEND_INV_SRC_ALPHA;
            if(!fix)return D3D11_BLEND_ZERO;
            if(fix==0xffffff)return D3D11_BLEND_ONE;
            for(int i=0;i<3;i++)factors[i]=mesh::ch(fix,i)/255.f;
            return D3D11_BLEND_BLEND_FACTOR;
        };
        b.SrcBlend=factor(m.blend&15,m.fixA);b.DestBlend=factor((m.blend>>4)&15,m.fixB);
        for(int i=0;i<3;i++)if(mesh::ch(m.mask,i)!=255)b.RenderTargetWriteMask|=BYTE(1<<i);
        auto& blend=blends[std::string((const char*)&bs,sizeof(bs))];
        if(!blend)ok(dev->CreateBlendState(&bs,&blend));
        ctx->OMSetBlendState(blend.Get(),factors,~0u);
        int s=int(scale);
        D3D11_RECT scissor{m.x*s,m.y*s,m.r*s,m.b*s};
        ctx->RSSetScissorRects(1,&scissor);
    }
    struct Read {
        ID3D11DeviceContext* ctx;ID3D11Texture2D* tex;D3D11_MAPPED_SUBRESOURCE map{};
        Read(ID3D11DeviceContext* c,ID3D11Texture2D* t):ctx(c),tex(t){ok(ctx->Map(tex,0,D3D11_MAP_READ,0,&map));}
        ~Read(){ctx->Unmap(tex,0);}
        const U* row(U y)const{return (const U*)((const BYTE*)map.pData+y*map.RowPitch);}
    };
#include "pc_present.inc"
    void render(std::span<const uint8_t> ram,U target,const GeClearJob* first){
        auto& display=hires::display;
        resize(display.scale);
        U page=target/hires::page;
        color=pages[page];rtv=pageTarget[page];
        upload(vb,vcap,scene.vertices.data(),scene.vertices.size()*sizeof(Vertex),D3D11_BIND_VERTEX_BUFFER);
        upload(atlas,acap,scene.words.data(),scene.words.size()*4,D3D11_BIND_SHADER_RESOURCE);
        U stride=sizeof(Vertex),offset=0;
        ctx->IASetVertexBuffers(0,1,vb.GetAddressOf(),&stride,&offset);
        ctx->PSSetShaderResources(0,1,srv.GetAddressOf());
        // A full clear replaces the old image. Do not expand and upload pages
        // which will be overwritten before their first read.
        // The extra 32 pitch columns stay untouched in guest memory when no
        // draw covers them. Only omit the upload after a full color/depth clear.
        const U writtenWidth=scene.touchesPadding?512:480;
        const bool clears=first && !first->left && !first->top && first->right>=writtenWidth &&
            first->bottom==272 && first->color_mask==~0u && first->clear_depth;
        display.reference[target/hires::page].clear();
        display.ram.resize(0x154000*scale*scale);
        auto pixels=(U*)(display.ram.data()+target*scale*scale);
        if(clears){
            // Clear the entire allocation in hardware. Unsampled padding
            // remains untouched in guest memory when writtenWidth is 480.
            float rgba[4]{};
            for(int i=0;i<3;i++)rgba[i]=mesh::ch(first->color,i)/255.f;
            ctx->ClearRenderTargetView(rtv.Get(),rgba);
            ctx->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH|D3D11_CLEAR_STENCIL,
                                       first->depth/65535.f,BYTE(first->color>>24));
            if(!fastClears++)fprintf(stderr,"GPU skipped initial upload, visible columns %u\n",writtenWidth);
        } else {
            // Pack depth and stencil while expanding the row, then replicate rows
            // with memcpy. Avoid a separate pass over the HD depth buffer.
            auto rgba=(const U*)(ram.data()+target);
            auto z=(const uint16_t*)(ram.data()+0x110000);
            auto expand=[&]<unsigned S>(){
                for(U y=0;y<272;y++){
                    U* rgb=pixels+y*512*S*S;
                    U* ds=packed.data()+y*512*S*S;
                    for(U x=0;x<512;x++){
                        U i=y*512+x;
                        U value=(rgba[i]&0xff000000)|(U(z[i])<<8)|(z[i]>>8);
                        for(U dx=0;dx<S;dx++){
                            rgb[x*S+dx]=rgba[i];
                            ds[x*S+dx]=value;
                        }
                    }
                    for(U dy=1;dy<S;dy++){
                        memcpy(rgb+dy*512*S,rgb,512*S*4);
                        memcpy(ds+dy*512*S,ds,512*S*4);
                    }
                }
            };
            switch(scale){
            case 1:expand.operator()<1>();break;
            case 2:expand.operator()<2>();break;
            case 3:expand.operator()<3>();break;
            case 4:expand.operator()<4>();break;
            }
            ctx->UpdateSubresource(color.Get(),0,nullptr,pixels,512*scale*4,0);
            ctx->UpdateSubresource(initial.Get(),0,nullptr,packed.data(),512*scale*4,0);
            ctx->CopyResource(depth.Get(),initial.Get());
        }
        ctx->OMSetRenderTargets(1,rtv.GetAddressOf(),dsv.Get());
        for(auto& batch:scene.batches){
            // A clear is six vertices and can share a batch with later draws.
            U skip=clears && !batch.start?6:0;
            if(batch.count==skip)continue;
            bind(batch.mode);
            ctx->Draw(batch.count-skip,batch.start+skip);
        }
        ctx->OMSetRenderTargets(0,nullptr,nullptr);
        snapshotPage(page);
        Read data(ctx.Get(),download.Get());
        auto guest=(U*)(const_cast<BYTE*>(ram.data())+target);
        auto depth16=(uint16_t*)(const_cast<BYTE*>(ram.data())+0x110000);
        for(U y=0;y<272;y++){
            auto in=data.row(y);
            for(U x=0;x<writtenWidth;x++){
                guest[y*512+x]=in[2*x];
                depth16[y*512+x]=uint16_t(in[2*x+1]);
            }
        }
        if(!direct && scale>1)capture(page,pixels,512*scale,false);
        retained[page]=direct;
    }
};
static Device* active=nullptr;
// Called only after the scanout matches the saved native page byte-for-byte.
int pageFor(U address){
    U p=(address-0x04000000)/hires::page;
    return active && p<2 && active->direct && active->retained[p] &&
           active->scale==hires::display.scale?int(p):-1;
}
void capturePage(int page,U* target){
    active->capture(page,target,480*active->scale,true);
}
bool showPage(HWND window,int page,U w,U h,float fps,bool show,U* pixels){
    if(!active || !active->direct)return false;
    try{
        active->displayPage(window,page,w,h,fps,show);
        return true;
    } catch(const std::exception& e){
        fprintf(stderr,"GPU display fallback: %s\n",e.what());
        active->direct=false;
        active->back.Reset();active->chain.Reset();
        try{
            capturePage(page,pixels);
            for(U i=0;i<2;i++)if(active->retained[i]){
                U s=active->scale;
                active->capture(i,(U*)(hires::display.ram.data()+i*hires::page*s*s),512*s,false);
            }
        } catch(...){
            for(auto& ref:hires::display.reference)ref.clear();
        }
        return false;
    }
}
inline void resolve_cpu(std::span<const uint8_t> ram,U target){
    auto& screen=hires::display;
    U s=screen.scale;
    auto color=(const U*)(screen.ram.data()+target*s*s);
    auto depth=(const uint16_t*)(screen.ram.data()+0x110000*s*s);
    auto guest=(U*)(const_cast<BYTE*>(ram.data())+target);
    auto depth16=(uint16_t*)(const_cast<BYTE*>(ram.data())+0x110000);
    for(U y=0;y<272;y++)for(U x=0;x<512;x++){
        U at=(y*s+s/2)*512*s+x*s+s/2;
        guest[y*512+x]=color[at];
        depth16[y*512+x]=depth[at];
    }
}
template<class Work>
bool draw(const Work& work,std::span<const uint8_t> ram,U target){
    static bool disabled=std::getenv("POWEREDUP_CPU_ONLY")!=nullptr;
    static unsigned count=0;
    if(disabled)return false;
    try{
        static Device gpu;
        active=&gpu;
        gpu.retained[target/hires::page]=false;
        gpu.scene.reset(target);
        for(auto& job:work)std::visit([&](auto& value){gpu.scene.add(value);},job);
        if(gpu.scene.vertices.empty())return false;
        gpu.render(ram,target,std::get_if<GeClearJob>(&work.front()));
        if(!count){
            if(auto c=std::get_if<GeClearJob>(&work.front()))
                fprintf(stderr,"Initial GPU clear %u x %u mask %08x depth %d\n",c->right,c->bottom,c->color_mask,c->clear_depth);
        }
        if(++count==1 || count%300==0)
            fprintf(stderr,"GPU draw %u: %ux%u, %zu batches, %u uploads skipped\n",count,480*gpu.scale,272*gpu.scale,gpu.scene.batches.size(),gpu.fastClears);
        return true;
    } catch(const std::exception& e){
        fprintf(stderr,"GPU fallback: %s\n",e.what());disabled=true;active=nullptr;for(auto& ref:hires::display.reference)ref.clear();return false;
    }
}
}
