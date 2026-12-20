/* VAG blocks use 28 low-nibble-first samples and two prediction histories. */
typedef struct {
    unsigned addr,size,pos,loop,repeat,phase,pitch,index,flags,on;
    int left,right,h1,h2,sample[28];
} SasVoice;
static SasVoice voices[32];
static unsigned sas_paused;
static int sas_block(SasVoice *v) {
    static const int pred[][2]={{0,0},{60,0},{115,-52},{98,-55},{122,-60}};
    if(v->flags&1) {
        if(!(v->repeat && (v->flags&2))) return 0;
        v->pos=v->loop;
    }
    if(v->size<16 || v->pos>v->size-16) return 0;
    const unsigned char *p=psp_mem_ptr(v->addr+v->pos,16);
    if(!p || p[1]==7) return 0;
    v->flags=p[1];
    if(v->flags&4) v->loop=v->pos;
    v->pos+=16;
    int filter=p[0]>>4,shift=p[0]&15;
    if(filter>4) filter=0;
    for(int i=0;i<28;i++) {
        int nibble=(p[2+i/2]>>((i&1)*4))&15;
        if(nibble>=8) nibble-=16;
        int s=((nibble*4096)>>shift)+((v->h1*pred[filter][0]+v->h2*pred[filter][1]+32)>>6);
        v->h2=v->h1;
        v->sample[i]=v->h1=clamp16(s);
    }
    return 1;
}
static int sas_service(unsigned nid) {
    if(nid==0x68a46b95) {
        r_v0=0;
        for(unsigned i=0;i<32;i++) if(!voices[i].on) r_v0|=1u<<i;
        return 1;
    }
    if(nid==0x787d04d5) {
        sas_paused=r_a2?sas_paused|r_a1:sas_paused&~r_a1;
        r_v0=0; return 1;
    }
    if(nid==0xa3589d81 || nid==0x50a14dfc) {
        int16_t *dst=psp_mem_ptr(r_a1,4*sas_grain);
        if(!dst) return 0;
        static int mix[2048][2];
        memset(mix,0,sizeof mix);
        for(unsigned i=0;i<32;i++) {
            SasVoice *v=voices+i;
            if(!v->on || (sas_paused&(1u<<i))) continue;
            for(unsigned j=0;j<sas_grain;j++) {
                while(v->index>=28) {
                    if(!sas_block(v)){ v->on=0; break; }
                    v->index-=28;
                }
                if(!v->on) break;
                int s=v->sample[v->index];
                mix[j][0]+=s*v->left/4096; mix[j][1]+=s*v->right/4096;
                v->phase+=v->pitch; v->index+=v->phase>>12; v->phase&=4095;
            }
        }
        for(unsigned j=0;j<sas_grain*2;j++)
            dst[j]=clamp16(mix[j/2][j&1]+(nid==0x50a14dfc?dst[j]:0));
        r_v0=0; return 1;
    }
    if(r_a1>=32) return 0;
    SasVoice *v=&voices[r_a1];
    switch(nid) {
    case 0x99944089:
        v->addr=r_a2; v->size=r_a3; v->repeat=r_t0;
        v->on=0;
        if(!v->pitch) v->pitch=4096;
        break;
    case 0x440ca7d8:v->left=(int16_t)r_a2; v->right=(int16_t)r_a3; break;
    case 0xad84d37f:v->pitch=min(r_a2,16384u); break;
    case 0x76f01aca:
        v->pos=v->phase=v->flags=v->loop=v->h1=v->h2=0;
        v->index=28; v->on=v->addr && v->size>=16;
        break;
    case 0xa0cf2fa4:v->on=0; break;
    case 0x74ae582a:r_v0=v->on?0x40000000:0; return 1;
    default:return 0;
    }
    r_v0=0; return 1;
}
