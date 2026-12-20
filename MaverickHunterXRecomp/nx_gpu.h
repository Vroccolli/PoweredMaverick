/* 720p handheld path. The game still sees PSP coordinates and VRAM pitches. */
#include <deko3d.h>
#include "build/nx/shaders.inc"

enum { SELECT_IMAGES=16, SELECT_PIXELS=512*256, SELECT_BYTES=SELECT_IMAGES*SELECT_PIXELS*4, HD_W=1280, HD_H=720, HD_CMD=8<<20, HD_DATA=32<<20, HD_VERTS=196608 };
typedef struct { float x,y,z,q,u,v; unsigned color,material; } HdVertex;
_Static_assert(sizeof(HdVertex)==32,"vertex storage layout");
typedef struct { unsigned blend,src,dst,depth,stencil,ops,mask,keep,fast; } HdState;
typedef struct { HdState state; unsigned first; } HdRun;
typedef struct { const void *ptr; unsigned size,start; } HdBlob;
static struct {
    DkDevice device;
    DkQueue queue;
    DkSwapchain swap;
    DkCmdBuf cmd[2];
    DkFence fence[2];
    unsigned pending[2],slot;
    DkMemBlock mem[17];
    unsigned gameplay,ready_seen,warning_lists,select_enabled,select_fast,select_used,select_hits,select_decoded,skipped,fx_triangles;
    DkImage image[3];
    DkImageView view[3];
    DkShader shaders[7];
    HdRun runs[8192];
    HdBlob blobs[2048];
    HdVertex *verts;
    unsigned *data;
    unsigned count,used,nruns,nblobs,material,palette,clearZ;
} gpu;

static DkMemBlock hd_alloc(int slot,unsigned size,unsigned flags) {
    DkMemBlockMaker m;
    dkMemBlockMakerDefaults(&m,gpu.device,(size+4095u)&~4095u);
    m.flags|=flags;
    gpu.mem[slot]=dkMemBlockCreate(&m);
    require(gpu.mem[slot]!=NULL,"deko3d memory");
    return gpu.mem[slot];
}
static void hd_init(void) {
    DkDeviceMaker dm; dkDeviceMakerDefaults(&dm);
    gpu.device=dkDeviceCreate(&dm);
    require(gpu.device!=NULL,"deko3d device");
    DkQueueMaker qm; dkQueueMakerDefaults(&qm,gpu.device);
    gpu.queue=dkQueueCreate(&qm);
    require(gpu.queue!=NULL,"deko3d queue");
    for(unsigned i=0;i<3;i++) {
        DkImageLayoutMaker m; dkImageLayoutMakerDefaults(&m,gpu.device);
        m.format=i==2?DkImageFormat_Z24S8:DkImageFormat_RGBA8_Unorm;
        m.flags=DkImageFlags_UsageRender|(i==2?0:DkImageFlags_UsagePresent|DkImageFlags_Usage2DEngine);
        m.dimensions[0]=HD_W; m.dimensions[1]=HD_H;
        DkImageLayout l; dkImageLayoutInitialize(&l,&m);
        DkMemBlock block=hd_alloc(i,dkImageLayoutGetSize(&l),DkMemBlockFlags_Image);
        dkImageInitialize(&gpu.image[i],&l,block,0);
        dkImageViewDefaults(&gpu.view[i],&gpu.image[i]);
    }
    const DkImage *pages[]={&gpu.image[0],&gpu.image[1]};
    DkSwapchainMaker sw; dkSwapchainMakerDefaults(&sw,gpu.device,nwindowGetDefault(),pages,2);
    gpu.swap=dkSwapchainCreate(&sw);
    require(gpu.swap!=NULL,"deko3d swapchain");
    dkSwapchainSetSwapInterval(gpu.swap,1);
    const unsigned char *code[]={mhx_vert,mhx_frag,mhx_select,mhx_intro,mhx_rays,mhx_glow,mhx_movie};
    const unsigned sizes[]={sizeof mhx_vert,sizeof mhx_frag,sizeof mhx_select,sizeof mhx_intro,sizeof mhx_rays,sizeof mhx_glow,sizeof mhx_movie};
    for(unsigned i=0;i<7;i++) {
        unsigned size=sizes[i];
        DkMemBlock block=hd_alloc(i>=2?10+i:i+3,size+DK_SHADER_CODE_UNUSABLE_SIZE,DkMemBlockFlags_Code);
        memcpy(dkMemBlockGetCpuAddr(block),code[i],size);
        DkShaderMaker sm; dkShaderMakerDefaults(&sm,block,0);
        dkShaderInitialize(&gpu.shaders[i],&sm);
        require(dkShaderIsValid(&gpu.shaders[i]),"deko3d shader");
    }
    DkCmdBufMaker cm; dkCmdBufMakerDefaults(&cm,gpu.device);
    for(unsigned i=0;i<2;i++) {
        gpu.cmd[i]=dkCmdBufCreate(&cm);
        require(gpu.cmd[i]!=NULL,"deko3d commands");
        hd_alloc(5+4*i,HD_CMD,0);
        hd_alloc(6+4*i,HD_VERTS*sizeof(HdVertex),0);
        hd_alloc(7+4*i,HD_DATA+SELECT_BYTES,0);
    }
    gpu.verts=dkMemBlockGetCpuAddr(gpu.mem[6]);
    gpu.data=dkMemBlockGetCpuAddr(gpu.mem[7]);
    if(self_test) hd_alloc(8,HD_W*HD_H*4,0);
    fprintf(stderr,"deko3d 1280x720, 1270x720 viewport\n");
}
static void hd_close(void) {
    if(gpu.queue) dkQueueWaitIdle(gpu.queue);
    if(gpu.swap) dkSwapchainDestroy(gpu.swap);
    for(unsigned i=0;i<2;i++) if(gpu.cmd[i]) dkCmdBufDestroy(gpu.cmd[i]);
    if(gpu.queue) dkQueueDestroy(gpu.queue);
    for(unsigned i=0;i<17;i++) if(gpu.mem[i]) dkMemBlockDestroy(gpu.mem[i]);
    if(gpu.device) dkDeviceDestroy(gpu.device);
}
static void hd_reset(unsigned depth) {
    unsigned scene=psp_read8(0x22eeb0);
    gpu.gameplay=scene==3;
    gpu.ready_seen=0;
    if(!gpu.gameplay) gpu.warning_lists=0;
    gpu.select_enabled=scene==1?1:scene==2?2:0;
    gpu.skipped=gpu.fx_triangles=gpu.select_fast=0;
    gpu.select_used=gpu.select_hits=gpu.select_decoded=0;
    gpu.used=1;
    gpu.count=gpu.nruns=gpu.nblobs=gpu.palette=0;
    gpu.clearZ=depth;
}
static unsigned hd_copy(const void *src,unsigned bytes) {
    unsigned at=gpu.used;
    require(bytes<=HD_DATA && at<=(HD_DATA-bytes)/4,"deko3d texture capacity");
    memcpy(gpu.data+at,src,bytes);
    gpu.used+=(bytes+3)/4;
    return at;
}
static unsigned hd_texture(const void *ptr,unsigned bytes) {
    for(unsigned i=gpu.nblobs;i>0;i--) {
        HdBlob b=gpu.blobs[i-1];
        if(b.ptr==ptr && b.size==bytes) return b.start;
    }
    unsigned at=hd_copy(ptr,bytes);
    if(gpu.nblobs<2048) gpu.blobs[gpu.nblobs++]=(HdBlob){ptr,bytes,at};
    return at;
}
static void hd_triangle(HdVertex a,HdVertex b,HdVertex c) {
    if(gpu.nruns && gpu.runs[gpu.nruns-1].state.fast>=2) {
        const HdState *s=&gpu.runs[gpu.nruns-1].state;
        // RGB-only target. Source alpha zero leaves the destination unchanged
        // for the standard fade and additive glow. Preserve all depth/stencil writes.
        if(s->fast>=2 && !((a.color|b.color|c.color)>>24) && !(s->depth&8) && !s->stencil &&
           (s->blend==0x1000032 || ((s->blend==0x10000a6 || (gpu.gameplay && s->fast==4 && s->blend==0x10000a2)) && s->dst==0xffffff))) {
            gpu.skipped++;
            return;
        }
        if(s->fast>=3) gpu.fx_triangles++;
    }
    require(gpu.count+3<=HD_VERTS,"deko3d vertex capacity");
    a.material=b.material=c.material=gpu.material;
    gpu.verts[gpu.count++]=a;
    gpu.verts[gpu.count++]=b;
    gpu.verts[gpu.count++]=c;
}
static void hd_quad(HdVertex a,HdVertex b) {
    HdVertex r=a,l=b;
    r.x=b.x; r.u=b.u;
    l.x=a.x; l.u=a.u;
    hd_triangle(a,r,l);
    hd_triangle(l,r,b);
}
static unsigned hd_factor(unsigned code,int dst,unsigned fixed) {
    static const unsigned map[]={0,0,DkBlendFactor_SrcAlpha,DkBlendFactor_InvSrcAlpha,
        DkBlendFactor_DstAlpha,DkBlendFactor_InvDstAlpha,DkBlendFactor_SrcAlpha,
        DkBlendFactor_InvSrcAlpha,DkBlendFactor_DstAlpha,DkBlendFactor_InvDstAlpha};
    if(code<2) return (dst?DkBlendFactor_SrcColor:DkBlendFactor_DstColor)+code;
    if(code<10) return map[code];
    return !fixed?DkBlendFactor_Zero:fixed==0xffffff?DkBlendFactor_One:DkBlendFactor_ConstColor;
}
static void hd_state(DkCmdBuf cmd,HdState s) {
    static const unsigned cmp[]={DkCompareOp_Never,DkCompareOp_Always,DkCompareOp_Equal,
        DkCompareOp_NotEqual,DkCompareOp_Less,DkCompareOp_Lequal,DkCompareOp_Greater,DkCompareOp_Gequal};
    static const unsigned op[]={DkStencilOp_Keep,DkStencilOp_Zero,DkStencilOp_Replace,
        DkStencilOp_Invert,DkStencilOp_Incr,DkStencilOp_Decr,DkStencilOp_Keep,DkStencilOp_Keep};
    DkDepthStencilState d; dkDepthStencilStateDefaults(&d);
    d.depthTestEnable=(s.depth&16)!=0;
    d.depthWriteEnable=(s.depth&8)!=0;
    d.depthCompareOp=cmp[s.depth&7];
    d.stencilTestEnable=(s.stencil>>24)!=0;
    d.stencilFrontCompareOp=d.stencilBackCompareOp=cmp[s.stencil&7];
    d.stencilFrontFailOp=d.stencilBackFailOp=op[s.ops&7];
    d.stencilFrontDepthFailOp=d.stencilBackDepthFailOp=op[(s.ops>>8)&7];
    d.stencilFrontPassOp=d.stencilBackPassOp=op[(s.ops>>16)&7];
    dkCmdBufBindDepthStencilState(cmd,&d);
    dkCmdBufSetStencil(cmd,DkFace_FrontAndBack,~s.keep,s.stencil>>8,s.stencil>>16);
    DkColorWriteState cw; dkColorWriteStateDefaults(&cw);
    unsigned mask=0;
    for(unsigned i=0;i<3;i++) if(((s.mask>>(8*i))&255)!=255) mask|=1u<<i;
    dkColorWriteStateSetMask(&cw,0,mask);
    dkCmdBufBindColorWriteState(cmd,&cw);
    DkColorState color; dkColorStateDefaults(&color);
    dkColorStateSetBlendEnable(&color,0,s.blend!=0);
    dkCmdBufBindColorState(cmd,&color);
    if(s.blend) {
        DkBlendState b; dkBlendStateDefaults(&b);
        b.srcColorBlendFactor=hd_factor(s.blend&15,0,s.src);
        b.dstColorBlendFactor=hd_factor((s.blend>>4)&15,1,s.dst);
        unsigned mode=(s.blend>>8)&7;
        if(mode<=4) b.colorBlendOp=DkBlendOp_Add+mode;
        unsigned fixed=b.srcColorBlendFactor==DkBlendFactor_ConstColor?s.src:s.dst;
        dkCmdBufSetBlendConst(cmd,(fixed&255)/255.f,((fixed>>8)&255)/255.f,(fixed>>16)/255.f,1);
        dkCmdBufBindBlendState(cmd,0,&b);
    }
}
