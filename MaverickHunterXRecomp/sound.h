/* Silent timing model. Each channel holds one stereo buffer. */
static struct { unsigned samples; uint64_t until; } audio_channels[8];
static unsigned sas_core, sas_grain;
#ifdef __SWITCH__
#include "nx_sas.h"
#endif
static int audio_service(unsigned nid) {
    // The sound loop and timer toggle this utility after each tick.
    if(nid==0x6ad345d7 && r_a0<=255) { r_v0=0; return 1; }
    if(nid==0x5ec81c55 && !r_a2 && r_a1>=64 && r_a1<=65472 && !(r_a1%64)) {
        for(int i=7;i>=0;i--) if((r_a0==~0u || r_a0==(unsigned)i) && !audio_channels[i].samples) {
            audio_channels[i].samples=r_a1;
            r_v0=i; return 1;
        }
        return 0;
    }
    if(r_a0<8 && audio_channels[r_a0].samples) {
        unsigned ch=r_a0, n=audio_channels[ch].samples;
        if(nid==0xb011922f) {
            uint64_t now=elapsed_us(), end=audio_channels[ch].until;
            r_v0=end>now?(unsigned)(((end-now)*44100+999999)/1000000):0;
            if(r_v0>n) r_v0=n;
            return 1;
        }
        if(nid==0xcb2e439e && r_a1>=64 && r_a1<=65472 && !(r_a1%64)) {
            audio_channels[ch].samples=r_a1; r_v0=0; return 1;
        }
        if(nid==0x95fd0c2d && !r_a1) { r_v0=0; return 1; }
        if(nid==0xb7e1d8e7 && r_a1<=0x10000 && r_a2<=0x10000) { r_v0=0; return 1; }
        if(nid==0x6fc46853) {
#ifdef __SWITCH__
            rings[ch].r=rings[ch].w; rings[ch].started=0;
#endif
            audio_channels[ch].samples=0; audio_channels[ch].until=0;
            r_v0=0; return 1;
        }
        if(nid==0x136caf51 || nid==0x13f592bc || nid==0xe2d56b2d) {
            unsigned buf=nid==0x136caf51?r_a2:r_a3;
            if(!psp_mem_ptr(buf,4*n)) return 0;
            uint64_t now=elapsed_us();
            if(nid==0xe2d56b2d && now<audio_channels[ch].until) {
                r_v0=0x80260002; return 1;
            }
            if(active && now<audio_channels[ch].until) {
                active->wake_at=audio_channels[ch].until;
                suspend_worker(0);
            }
#ifdef __SWITCH__
            audio_queue(ch,buf,n,r_a1,nid==0x136caf51?r_a1:r_a2);
            // Preserve the sample clock across the scheduler's millisecond wakeup granularity.
            uint64_t base=audio_channels[ch].until, current=elapsed_us();
            if(!base || current>base+2000) base=current;
            audio_channels[ch].until=base+(n*1000000ull+22050)/44100;
#else
            audio_channels[ch].until=elapsed_us()+n*1000000ull/44100;
#endif
            r_v0=n; return 1;
        }
    }
    if(nid==0x42778a9f && r_a0 && !(r_a0&63) && r_a1 && r_a1<=2048 &&
       r_a2<=32 && !r_a3 && r_t0==44100) {
        sas_core=r_a0; sas_grain=r_a1;
        printf("Silent SAS grain %u voices %u\n",r_a1,r_a2);
        r_v0=0; return 1;
    }
    if(sas_core && r_a0==sas_core) {
#ifdef __SWITCH__
        if(sas_service(nid)) return 1;
#endif
        switch(nid) {
        case 0xa3589d81:
            if(!r_a1 || !psp_mem_ptr(r_a1,4*sas_grain)) return 0;
            memset(psp_mem_ptr(r_a1,4*sas_grain),0,4*sas_grain);
            r_v0=0; return 1;
        case 0x99944089: case 0x440ca7d8: case 0xad84d37f: case 0x019b25eb:
        case 0x9ec3676a: case 0xcbcd4f79: case 0x76f01aca: case 0xa0cf2fa4:
        case 0x74ae582a: case 0xb7660a23: case 0x5f9529f6:
            if(r_a1>=32) return 0;
            r_v0=0; return 1;
        case 0x68a46b95: r_v0=~0u; return 1;
        case 0x33d4ab37: case 0x267a6dd2: case 0xf983b186: case 0xd5a229c9:
        case 0x787d04d5: case 0x50a14dfc:
            r_v0=0; return 1;
        }
    }
    return 0;
}





