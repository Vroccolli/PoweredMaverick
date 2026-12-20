/* Each in-flight draw buffer owns its decoded images. Never replace an entry
   referenced by another sprite in this list. Source comparisons use CPU RAM. */
typedef struct {
    const unsigned char *source;
    unsigned w,h,fmt;
    unsigned palette[256];
    unsigned char bytes[SELECT_PIXELS];
} SelectImage;
static SelectImage select_images[2][SELECT_IMAGES];

static unsigned select_image(const Texture *t) {
    if((t->fmt!=4 && t->fmt!=5) || t->cm!=0xff03 || t->w*t->h>SELECT_PIXELS ||
       t->pitch*8!=t->w*t->bits || !(ge_state[0xc2]&1) ||
       (gpu.select_enabled==1 && (ge_state[0xc7]&257)) || ge_state[0xc9]!=0x100) return 0;
    SelectImage *images=select_images[gpu.slot];
    unsigned bytes=t->pitch*t->h;
    size_t colors=t->fmt==4?16*4:256*4;
    int victim=-1;
    for(int i=0;i<SELECT_IMAGES;i++) {
        SelectImage *s=images+i;
        unsigned bit=1u<<i;
        if(!(gpu.select_used&bit) && (victim<0 || !s->source)) victim=i;
        if(s->source!=t->tex || s->w!=t->w || s->h!=t->h || s->fmt!=t->fmt ||
           memcmp(s->palette,clut,colors)) continue;
        // The normal texture path also snapshots a texture once per list.
        if(!(gpu.select_used&bit) && memcmp(s->bytes,t->tex,bytes)) continue;
        gpu.select_used|=bit;
        gpu.select_hits++;
        return HD_DATA/4+i*SELECT_PIXELS;
    }
    if(victim<0) return 0;
    SelectImage *s=images+victim;
    s->source=t->tex; s->w=t->w; s->h=t->h; s->fmt=t->fmt;
    memcpy(s->bytes,t->tex,bytes);
    memcpy(s->palette,clut,colors);
    unsigned base=HD_DATA/4+victim*SELECT_PIXELS;
    unsigned *out=gpu.data+base;
    // PSP swizzled textures store 16-byte by 8-row tiles.
    for(unsigned y=0;y<t->h;y++) {
        const unsigned char *row=s->bytes+(y/8)*t->pitch*8+(y%8)*16;
        for(unsigned x=0;x<t->pitch;x+=16) {
            const unsigned char *tile=row+x*8;
            if(t->fmt==5) {
                for(unsigned j=0;j<16;j++) *out++=clut[tile[j]];
            } else {
                for(unsigned j=0;j<16;j++) {
                    *out++=clut[tile[j]&15];
                    *out++=clut[tile[j]>>4];
                }
            }
        }
    }
    gpu.select_used|=1u<<victim;
    gpu.select_decoded+=t->w*t->h;
    return base;
}
