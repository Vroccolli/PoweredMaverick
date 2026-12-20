#include "nx_select.h"
/* Texture bytes and palette snapshots stay immutable until the GPU fence. */
static void hd_material(const Texture *t,int mesh) {
    unsigned record[10]={0};
    record[1]=mesh && ge_state[0x22]?ge_state[0xdb]:1;
    // Both speakers remain in the sprite list between lines. The portrait
    // tiles use affine UVs and wrapping, like the stage selector.
    unsigned portrait=gpu.gameplay && !mesh && t && t->tex && t->w==256 && t->h==512 &&
        t->fmt==5 && !(ge_state[0xc7]&257);
    unsigned fast=gpu.select_enabled==2?2:gpu.select_enabled && !mesh;
    // In-stage READY and warning panels and flash use the reveal's clamped alpha shader.
    // Keep the full path for any other depth, blend, test or texture layout.
    unsigned panel=gpu.gameplay && mesh && t && t->tex && t->fmt==4 &&
        ((t->w==128 && t->h==512) || (t->w==32 && t->h==32)) &&
        record[1]==0xff0006 && (ge_state[0xc7]&257)==257 &&
        ge_state[0x21] && ge_state[0xdf]==0x32 && ge_state[0x23] &&
        (ge_state[0xde]&7)==7 && ge_state[0xe7] && !ge_state[0x24] && !ge_state[0xe8];
    // Stage entry shares this state. Identify the two US swizzled banner
    // atlases by interior texels. The flash precedes the panels in each list,
    // so allow it only if the previous list also contained a banner.
    if(panel && t->w==128) {
        unsigned warning=t->pitch==64 && (!memcmp(t->tex+422*4,"\x00\x00\xe7\xbf",4) ||
                                 !memcmp(t->tex+607*4,"\x00\x00\x51\xc8",4));
        if(warning) gpu.warning_lists=2;
        // US READY draws two borders and the lettering before its flash.
        // Match their indexed texels only in this list, including the fade.
        unsigned ready=t->pitch==64 && (ge_state[0xc2]&1) && t->cm==0xff03 &&
            ge_state[0xc9]==0x100 && (
                !memcmp(t->tex,"\x00\x00\x00\xe0\xff\xff\x0e\x00",8) ||
                !memcmp(t->tex+4,"\x00\x00\x00\xfe\xef\x00\x00\x00",8) ||
                !memcmp(t->tex+104,"\x00\x00\x00\xb0\x0f\x50\x02\x00",8));
        gpu.ready_seen|=ready;
        panel=warning || ready;
    } else if(panel) panel=gpu.warning_lists || gpu.ready_seen;
    // Death particles use source alpha plus the unscaled destination.
    // The intervening 0x7a blend needs real alpha discard, so leave it alone.
    unsigned burst=gpu.gameplay && mesh && t && t->tex && t->fmt==4 &&
        t->w==128 && t->h==128 && record[1]==0xff0006 && (ge_state[0xc7]&257)==257 &&
        ge_state[0x21] && ge_state[0xdf]==0xa2 && ge_state[0xe1]==0xffffff &&
        ge_state[0x23] && (ge_state[0xde]&7)==7 && ge_state[0xe7] &&
        !ge_state[0x24] && !ge_state[0xe8] && psp_read16(0x22ecb4)==0;
    if(panel || burst) fast=2;
    if(portrait) fast=1;
    unsigned expanded=fast && t && t->tex ? select_image(t) : 0;
    if(expanded) {
        record[0]=expanded;
        record[2]=t->w;
        record[3]=t->h;
        record[4]=ge_state[0xc7]&257;
        record[5]=t->w*4;
        record[6]=3;
        record[9]=0x100;
    } else if(t && t->tex) {
        fast=0;
        record[0]=hd_texture(t->tex,t->pitch*t->h);
        record[2]=t->w;
        record[3]=t->h;
        record[4]=(ge_state[0xc7]&257)|((ge_state[0xc2]&1)<<1);
        record[5]=t->pitch;
        record[6]=t->fmt;
        record[7]=t->cm;
        if(t->fmt>=4 && !gpu.palette) gpu.palette=hd_copy(clut,sizeof clut);
        record[8]=gpu.palette;
        record[9]=ge_state[0xc9];
    }
    gpu.material=hd_copy(record,sizeof record);
    HdState s={.fast=fast};
    if(!panel && !burst && !portrait) gpu.select_fast|=fast;
    if(ge_state[0x21]) {
        s.blend=0x1000000|(mesh?ge_state[0xdf]:0x32);
        s.src=ge_state[0xe0];
        s.dst=ge_state[0xe1];
    }
    if(mesh){
        s.depth=(ge_state[0x23]?16|(ge_state[0xde]&7):1)|(!ge_state[0xe7]?8:0);
        s.mask=ge_state[0xe8];
        if(ge_state[0x24]){
            s.stencil=0x1000000|ge_state[0xdc];
            s.ops=ge_state[0xdd];
            s.keep=ge_state[0xe9];
        }
    }
    // Specialise only the two recurring effects in the reveal. Keep model draws
    // and any unexpected material on the full intro path.
    if(fast==2 && expanded) {
        if(record[1]==1 && record[4]==0 && s.blend==0x10000a2)
            s.fast=3;
        if(burst || (record[1]==0xff0006 && record[4]==257 && !(s.depth&8) && !s.stencil &&
           (s.blend==0x1000032 || (s.blend==0x10000a6 && s.dst==0xffffff))))
            s.fast=4;
    }
    if(!gpu.nruns || memcmp(&gpu.runs[gpu.nruns-1].state,&s,sizeof s)) {
        require(gpu.nruns<8192,"deko3d draw capacity");
        gpu.runs[gpu.nruns++]=(HdRun){s,gpu.count};
    }
}
static HdVertex hd_sprite(const Texture *t,Vertex2D v) {
    return (HdVertex){v.x,v.y,0,1,(float)v.u/t->w,(float)v.v/t->h,v.color,0};
}
