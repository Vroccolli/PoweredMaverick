/* Through-mode rectangles, ABGR8888 framebuffer with 512 pixel pitch. */
static unsigned over_pixel(unsigned src,unsigned dst) {
    unsigned alpha=src>>24, rgb=0;
    for(unsigned shift=0;shift<24;shift+=8) {
        unsigned a=(src>>shift)&255,b=(dst>>shift)&255;
        rgb|=((a*alpha+b*(255-alpha)+127)/255)<<shift;
    }
    return rgb|(dst&0xff000000);
}
#ifdef __SWITCH__
struct Texture;
static void hd_material(const struct Texture *,int);
#endif
static int solid_rect(unsigned addr) {
    if(!psp_mem_ptr(addr,24) || ge_state[0x9d]!=512 || ge_state[0xd2]!=3 ||
       ge_state[0x9c]>0x88000 || ge_state[0x1e]) return 0;
    unsigned *fb=psp_mem_ptr(PSP_VRAM_BASE+ge_state[0x9c],512*272*4);
    int x0=(short)psp_read16(addr+4),y0=(short)psp_read16(addr+6);
    int x1=(short)psp_read16(addr+16),y1=(short)psp_read16(addr+18);
    unsigned color=psp_read32(addr+12);
    if(ge_done<20) printf("Solid rect %d,%d to %d,%d color %08X blend %X/%X\n",
            x0,y0,x1,y1,color,ge_state[0x21],ge_state[0xdf]);
    if(!rasterize) return 1;
#ifdef __SWITCH__
    hd_material(NULL,0);
    hd_quad((HdVertex){x0,y0,0,1,0,0,color,0},(HdVertex){x1,y1,0,1,0,0,color,0});
    return 1;
#endif
    for(int y=max(0,min(y0,y1));y<min(272,max(y0,y1));y++)
        for(int x=max(0,min(x0,x1));x<min(480,max(x0,x1));x++) {
            unsigned *dst=fb+y*512+x;
            *dst=ge_state[0x21]?over_pixel(color,*dst):color;
        }
    return 1;
}
static unsigned clut[256];
static unsigned rgba16(unsigned v,unsigned fmt) {
    unsigned r,g,b,a;
    if(fmt==2) {
        r=(v&15)*17; g=((v>>4)&15)*17; b=((v>>8)&15)*17; a=(v>>12)*17;
    } else {
        r=(v&31)*255/31;
        g=fmt?((v>>5)&31)*255/31:((v>>5)&63)*255/63;
        b=((v>>(fmt?10:11))&31)*255/31;
        a=(!fmt || (v&32768))?255:0;
    }
    return r|(g<<8)|(b<<16)|(a<<24);
}
// Spark Mandrill's blackout uses two 8-byte through vertices (5551, x, y, z).
// The fixed source factor darkens the destination by reverse subtraction.
static int shade_rect(unsigned addr) {
    if(!psp_mem_ptr(addr,16) || ge_state[0x1e] || ge_state[0xd3] ||
       ge_state[0x9d]!=512 || ge_state[0xd2]!=3 || ge_state[0x9c]>0x88000 ||
       !ge_state[0x21] || ge_state[0xdf]!=0x2aa || ge_state[0xe1]!=0xffffff ||
       !ge_state[0xe7] || ge_state[0xe8]) return 0;
    if(!rasterize) return 1;
    int x0=(short)psp_read16(addr+2), y0=(short)psp_read16(addr+4);
    int x1=(short)psp_read16(addr+10), y1=(short)psp_read16(addr+12);
    unsigned color=rgba16(psp_read16(addr+8),1);
#ifdef __SWITCH__
    float z=psp_read16(addr+14);
    hd_material(NULL,1);
    hd_quad((HdVertex){x0,y0,z,1,0,0,color,0},(HdVertex){x1,y1,z,1,0,0,color,0});
#else
    unsigned *fb=psp_mem_ptr(PSP_VRAM_BASE+ge_state[0x9c],512*272*4);
    for(int y=max(0,min(y0,y1));y<min(272,max(y0,y1));y++)
        for(int x=max(0,min(x0,x1));x<min(480,max(x0,x1));x++) {
            unsigned dst=fb[y*512+x], out=dst&0xff000000;
            for(unsigned shift=0;shift<24;shift+=8) {
                unsigned v=(dst>>shift)&255;
                unsigned sub=(((color>>shift)&255)*((ge_state[0xe0]>>shift)&255)+127)/255;
                if(v>sub) out|=(v-sub)<<shift;
            }
            fb[y*512+x]=out;
        }
#endif
    return 1;
}
static int load_palette(unsigned blocks) {
#ifdef __SWITCH__
    gpu.palette=0;
#endif
    unsigned base=ge_state[0xb0]|((ge_state[0xb1]<<8)&0xf000000);
    unsigned fmt=ge_state[0xc5]&3, step=fmt==3?4:2;
    unsigned n=min(256u,blocks*32/step);
    if(!psp_mem_ptr(base,n*step)) return 0;
    for(unsigned i=0;i<n;i++)
        clut[i]=step==4?psp_read32(base+i*4):rgba16(psp_read16(base+i*2),fmt);
    return 1;
}
typedef struct Texture {
    unsigned char *tex;
    unsigned *fb;
    unsigned pitch,bits,w,h,fmt,cm;
} Texture;
static int prepare_texture(Texture *t) {
    if(ge_state[0x9d]!=512 || ge_state[0xd2]!=3 || ge_state[0x9c]>0x88000 || !ge_state[0x1e]) return 0;
    unsigned *fb=psp_mem_ptr(PSP_VRAM_BASE+ge_state[0x9c],512*272*4);
    unsigned base=ge_state[0xa0]|((ge_state[0xa8]<<8)&0xf000000);
    unsigned fmt=ge_state[0xc3]&15, stride=ge_state[0xa8]&0x7ff;
    unsigned w=1u<<(ge_state[0xb8]&15),h=1u<<((ge_state[0xb8]>>8)&15);
    if(fmt>5 || !stride || w>1024 || h>1024) return 0;
    unsigned bits=fmt==4?4:fmt==5?8:fmt==3?32:16;
    unsigned pitch=stride*bits/8;
    unsigned char *tex=psp_mem_ptr(base,pitch*h);
    if(!tex || w>stride || ((ge_state[0xc2]&1) && ((pitch%16) || (h%8)))) return 0;
    unsigned cm=ge_state[0xc5];
    *t=(Texture){tex,fb,pitch,bits,w,h,fmt,cm};
    return 1;
}
static unsigned texel(const Texture *t,int u,int v,unsigned color) {
    unsigned char *tex=t->tex;
    unsigned pitch=t->pitch,bits=t->bits,fmt=t->fmt,cm=t->cm;
    u=(ge_state[0xc7]&1)?max(0,min(u,(int)t->w-1)):u&(t->w-1);
    v=(ge_state[0xc7]&256)?max(0,min(v,(int)t->h-1)):v&(t->h-1);
    unsigned bx=u*bits/8;
    unsigned off=ge_state[0xc2]&1?(v/8*pitch*8+(bx/16)*128+(v%8)*16+bx%16):v*pitch+bx;
    unsigned c;
    if(fmt>=4) {
        unsigned ix=tex[off];
        if(fmt==4) ix=(ix>>((u&1)*4))&15;
        c=clut[(((ix>>((cm>>2)&31))&((cm>>8)&255))|((cm>>12)&0xf0))&255];
    } else if(fmt==3) memcpy(&c,tex+off,4);
    else c=rgba16(tex[off]|(tex[off+1]<<8),fmt);
    if(!(ge_state[0xc9]&256)) c=(c&0xffffff)|(color&0xff000000);
    if((ge_state[0xc9]&7)==0 && color!=~0u) {
        unsigned mixed=0;
        for(int k=0;k<32;k+=8) mixed|=((((c>>k)&255)*((color>>k)&255)+127)/255)<<k;
        c=mixed;
    }
    return c;
}
static void sample_pixel(const Texture *t,int x,int y,int u,int v,unsigned color) {
    unsigned c=texel(t,u,v,color);
    unsigned *dst=t->fb+y*512+x;
    *dst=ge_state[0x21]?over_pixel(c,*dst):c;
}
typedef struct { int u,v,x,y; unsigned color; } Vertex2D;
#ifdef __SWITCH__
#include "nx_draw.h"
#endif
static Vertex2D read_vertex(unsigned a) {
    return (Vertex2D){psp_read16(a),psp_read16(a+2),(short)psp_read16(a+8),
                      (short)psp_read16(a+10),psp_read32(a+4)};
}
static int textured_rect(unsigned addr) {
    Texture t;
    if(!psp_mem_ptr(addr,32) || !prepare_texture(&t)) return 0;
    if(!rasterize) return 1;
    Vertex2D a=read_vertex(addr), b=read_vertex(addr+16);
#ifdef __SWITCH__
    hd_material(&t,0);
    a.color=b.color;
    hd_quad(hd_sprite(&t,a),hd_sprite(&t,b));
    return 1;
#endif
    for(int y=max(0,min(a.y,b.y));y<min(272,max(a.y,b.y));y++)
        for(int x=max(0,min(a.x,b.x));x<min(480,max(a.x,b.x));x++) {
            int u=(int)(a.u+(x+0.5-a.x)*(b.u-a.u)/(b.x-a.x));
            int v=(int)(a.v+(y+0.5-a.y)*(b.v-a.v)/(b.y-a.y));
            sample_pixel(&t,x,y,u,v,b.color);
        }
    return 1;
}
static float edge(Vertex2D a, Vertex2D b,float x,float y) {
    return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
}
static int inclusive(Vertex2D a, Vertex2D b) {
    return b.y<a.y || (b.y==a.y && b.x>a.x);
}
static void triangle(const Texture *t,Vertex2D a,Vertex2D b,Vertex2D c) {
    float area=edge(a,b,(float)c.x,(float)c.y);
    if(!area) return;
    if(area<0) { Vertex2D tmp=a; a=b; b=tmp; area=-area; }
    int left=max(0,min(a.x,min(b.x,c.x))), right=min(480,max(a.x,max(b.x,c.x)));
    int top=max(0,min(a.y,min(b.y,c.y))), bottom=min(272,max(a.y,max(b.y,c.y)));
    for(int y=top;y<bottom;y++) for(int x=left;x<right;x++) {
        float i=edge(b,c,x+.5f,y+.5f),j=edge(c,a,x+.5f,y+.5f),k=edge(a,b,x+.5f,y+.5f);
        if(i<0 || j<0 || k<0 || (!i && !inclusive(b,c)) ||
           (!j && !inclusive(c,a)) || (!k && !inclusive(a,b))) continue;
        int u=(int)((i*a.u+j*b.u+k*c.u)/area);
        int v=(int)((i*a.v+j*b.v+k*c.v)/area);
        unsigned color=c.color;
        if(a.color!=c.color || b.color!=c.color) {
            color=0;
            for(int bit=0;bit<32;bit+=8) {
                unsigned ch=(unsigned)((i*((a.color>>bit)&255)+j*((b.color>>bit)&255)+k*((c.color>>bit)&255))/area+.5f);
                color|=ch<<bit;
            }
        }
        sample_pixel(t,x,y,u,v,color);
    }
}
static int textured_strip(unsigned addr,unsigned count) {
    Texture t;
    if(count<3 || !psp_mem_ptr(addr,count*16) || !prepare_texture(&t)) return 0;
    if(!rasterize) return 1;
    Vertex2D a=read_vertex(addr),b=read_vertex(addr+16);
#ifdef __SWITCH__
    // Dialogue keeps the silent speaker's portrait in the list. Only
    // skip fully transparent 2D strips with standard source-alpha blending.
    if(gpu.gameplay && t.w==256 && t.h==512 && t.fmt==5 &&
       ge_state[0x21] && !((a.color|b.color)>>24)) {
        unsigned i=2;
        while(i<count && !(psp_read32(addr+16*i+4)>>24)) i++;
        if(i==count) {
            gpu.skipped+=count-2;
            return 1;
        }
    }
    hd_material(&t,0);
#endif
    for(unsigned i=2;i<count;i++) {
        Vertex2D c=read_vertex(addr+16*i);
#ifdef __SWITCH__
        hd_triangle(hd_sprite(&t,a),hd_sprite(&t,b),hd_sprite(&t,c));
#else
        triangle(&t,a,b,c);
#endif
        a=b; b=c;
    }
    return 1;
}
static void capture_frame(unsigned offset) {
#ifndef __SWITCH__
    const unsigned *fb=psp_mem_ptr(PSP_VRAM_BASE+offset,512*272*4);
    BITMAPFILEHEADER f={0x4d42,54+480*272*4,0,0,54};
    BITMAPINFOHEADER b={40,480,-272,1,32,BI_RGB};
    wchar_t path[MAX_PATH];
    DWORD len=GetModuleFileNameW(NULL,path,MAX_PATH);
    if(!len || len>=MAX_PATH) return;
    wchar_t *leaf=wcsrchr(path,L'\\');
    if(!leaf || MAX_PATH-(leaf-path)<32) return;
    swprintf(leaf+1,31,L"frame-%04u.bmp",ge_done);
    FILE *out=_wfopen(path,L"wb");
    if(!out) return;
    fwrite(&f,1,sizeof f,out); fwrite(&b,1,sizeof b,out);
    for(unsigned y=0;y<272;y++) {
        unsigned row[480];
        for(unsigned x=0;x<480;x++) {
            unsigned c=fb[y*512+x];
            row[x]=0xff000000|((c&255)<<16)|(c&0xff00)|((c>>16)&255);
        }
        fwrite(row,4,480,out);
    }
    fclose(out);
#endif
}
