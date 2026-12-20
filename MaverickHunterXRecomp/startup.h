static uint64_t virtual_us;
static uint64_t elapsed_us(void);
#ifdef __SWITCH__
// The swapchain provides real pacing. Do not sleep again for the guest VBlank.
#define use_virtual_clock 1
#else
#define use_virtual_clock (probe && !game_window)
#endif
#include "worker.h"
#include "timer.h"
#include "sound.h"
#include "ge.h"

static unsigned sampling_mode, sampling_cycle, used;
static struct { unsigned count, maximum; } semas[128];
static int startup_service(unsigned nid) {
    // US system profile, English and Cross to confirm.
    if(nid==0xa5da2406 && (r_a0==8 || r_a0==9) && r_a1 && psp_mem_ptr(r_a1,4)) {
        psp_write32(r_a1,1); r_v0=0; return 1;
    }
    static unsigned dispatch_enabled=1;
    if(nid==0x3ad58b8c) { r_v0=dispatch_enabled; dispatch_enabled=0; return 1; }
    if(nid==0x27e22ec2 && r_a0<=1) { dispatch_enabled=r_a0; r_v0=0; return 1; }
    if(nid==0x092968f4) { r_v0=interrupts_enabled; interrupts_enabled=0; return 1; }
    if(nid==0x5f10d406 && r_a0<=1) { interrupts_enabled=r_a0; r_v0=0; return 1; }
    if((nid==0xceadeb47 || (nid==0x68da9e36 && active && !active->registered)) && active) {
        active->wake_at=elapsed_us()+r_a0;
        suspend_worker(0);
        r_v0=0; return 1;
    }
    if(ge_done && (nid==0x984c27e7 || nid==0x9c6eaad7)) {
#ifdef __SWITCH__
        ++blank_count;
#endif
        static uint64_t next;
        uint64_t now=elapsed_us();
        if(!next) next=now;
        if(next<=now) next+=((now-next)/16667+1)*16667;
        while(elapsed_us()<next) {
            if(dispatch_enabled) {
                run_sound_timer();
                for(unsigned j=0;j<worker_count;j++) {
                    Worker *w=&workers[j];
                    if(w->wake_at && elapsed_us()>=w->wake_at) {
                        w->wake_at=0;
                        resume_worker(w);
                    }
                }
            }
            if(use_virtual_clock) virtual_us=min(next,virtual_us+1000);
            else Sleep(1);
        }
        r_v0=0; return 1;
    }
    // The analog stick stays centred.
    if(nid==0x1f803938 && r_a1==1 && r_a0 && psp_mem_ptr(r_a0,16)) {
        psp_write32(r_a0,(unsigned)(GetTickCount64()*1000));
        if(limit && ge_done>=limit) {
            printf("Reached list %u. Guest memory faults: %llu\n",ge_done,(unsigned long long)psp_mem_bad_access);
            exit(psp_mem_bad_access?1:0);
        }
        psp_write32(r_a0+4,read_pad(ge_done));
        psp_write32(r_a0+8,0x8080);
        psp_write32(r_a0+12,0);
        r_v0=1; return 1;
    }
    if(audio_service(nid) || timer_service(nid) || worker_service(nid)) return 1;
    if(nid==0x9ace131e && active && active->ready && semas[0].count) {
        yield_worker(); r_v0=0; return 1;
    }
    if(nid==0x293b45b8) { r_v0=active?active->id:uid; return 1; }
    if(nid==0x79d1c3fa) { MemoryBarrier(); r_v0=0; return 1; }
    if(nid==0xb287bd61 && ge_done && r_a0<=1) { r_v0=0; return 1; }
    if(nid==0xab49e76a && !ge_done && r_a0==0x1b1cb0 && !r_a1 && r_a2==~0u && !r_a3) {
        for(unsigned i=0;i<221;i++) {
            unsigned word=psp_read32(r_a0+i*4), op=word>>24;
            if(i==219) require(word==0x0f000000,"GE FINISH");
            else if(i==220) require(word==0x0c000000,"GE END");
            else {
                require(op<4 || op>=16,"unexpected draw or control command");
                ge_state[op]=word&0xffffff;
            }
        }
        ge_done=1;
        puts("Recorded initial GE state, FINISH and END. No draws.");
        r_v0=1; return 1;
    }
    if(nid==0xab49e76a && r_a0==0x1b1c08 && ge_done==1 && !r_a1 && r_a2==~0u && !r_a3) {
        for(unsigned i=0;i<38;i++) {
            unsigned word=psp_read32(r_a0+i*4), op=word>>24;
            require(op<4 || op>=16,"clear list control");
            ge_state[op]=word&0xffffff;
        }
        require(ge_state[0x9c]==0 && ge_state[0x9d]==512 && ge_state[0x9e]==0x110000 &&
                ge_state[0x9f]==512 && ge_state[0xd2]==3 && ge_state[0xd3]==0x701 &&
                ge_state[0x12]==0x80011c && ge_state[1]==0x1b1bf0 && !ge_state[16] &&
                psp_read32(r_a0+152)==0x04060002 && psp_read32(r_a0+156)==0xd3000000 &&
                psp_read32(r_a0+160)==0x0f000000 && psp_read32(r_a0+164)==0x0c000000,"clear layout");
        uint32_t v=ge_state[1];
        require(psp_read32(v+4)==0 && psp_read32(v+16)==0x011001e0,"clear bounds");
        uint32_t color=psp_read32(v+12);
        uint16_t depth=psp_read16(v+20);
        uint32_t *fb=psp_mem_ptr(PSP_VRAM_BASE,512*272*4);
        uint16_t *zb=psp_mem_ptr(PSP_VRAM_BASE+0x110000,512*272*2);
        for(unsigned y=0;y<272;y++) for(unsigned x=0;x<480;x++) {
            fb[y*512+x]=color;
            zb[y*512+x]=depth;
        }
        printf("Cleared 480 x 272, color %08X depth %04X\n",color,depth);
        ge_state[0xd3]=0;
        r_v0=++ge_done; return 1;
    }
    if(nid==0xab49e76a && ge_done>=2 && (r_a0==0x227454 || r_a0==0x227404) && !r_a1 && r_a2==~0u && !r_a3) {
        return ge_list(r_a0);
    }
    if(nid==0xb77905ea && !r_a0) { r_v0=0; return 1; }
    if(nid==0x0e20f177 && !r_a0 && r_a1==480 && r_a2==272) {
        stage=6; puts("Display mode 480 x 272"); r_v0=0; return 1;
    }
    if(nid==0x289d82fe && r_a1==512 && r_a2<=3 && r_a3<=1 &&
       r_a0>=PSP_VRAM_BASE && r_a0<PSP_VRAM_BASE+PSP_VRAM_SIZE &&
       psp_mem_ptr(r_a0,512*272*(r_a2==3?4:2))) {
        if(r_a2==3) present(psp_mem_ptr(r_a0,512*272*4));
        printf("Framebuffer %08X, pitch %u, format %u, sync %u\n",r_a0,r_a1,r_a2,r_a3);
        r_v0=0; return 1;
    }
    if(nid==0x0e20f177 && !r_a0 && r_a1==480 && r_a2==272) {
        puts("Display mode 480 x 272"); r_v0=0; return 1;
    }
    if(nid==0x6a2774f3 && !r_a0) { r_v0=sampling_cycle; sampling_cycle=r_a0; return 1; }
    if(nid==0x1f4011e6 && r_a0<=1) { r_v0=sampling_mode; sampling_mode=r_a0; return 1; }
    if(nid==0xda6b76a1 && r_a0 && psp_mem_ptr(r_a0,4)) {
        psp_write32(r_a0,sampling_mode); r_v0=0; return 1;
    }
    // Only uncontended semaphore operations on the startup thread.
    if(nid==0xd6da4ba1 && used<128 && (r_a1==0 || r_a1==0x100) && r_a2<=r_a3 &&
       r_a3 && r_a3<=0x7fffffff && !r_t0) {
        semas[used].count=r_a2;
        semas[used].maximum=r_a3;
        r_v0=uid+1+used++;
        return 1;
    }
    if(!r_a0 && (nid==0x4e3a1105 || nid==0x3f53e640)) {
        r_v0=0x80020199; return 1; // unknown semaphore
    }
    if(r_a0>uid && r_a0<=uid+used) {
        unsigned i=r_a0-uid-1;
        if(!semas[i].maximum) return 0;
        if(nid==0x58b1f937 && r_a1) {
            if(r_a1>semas[i].count) r_v0=0x800201ad;
            else { semas[i].count-=r_a1; r_v0=0; }
            return 1;
        }
        if(nid==0x28b6489c) { semas[i].maximum=0; r_v0=0; return 1; }
        if(nid==0x4e3a1105 && !r_a2 && r_a1==1 && active && !semas[i].count) {
            printf("Worker %u waiting for semaphore %u\n",active->id,r_a0);
            suspend_worker(r_a0);
        }
        if(nid==0x4e3a1105 && !r_a2 && r_a1 && r_a1<=semas[i].count) {
            semas[i].count-=r_a1; r_v0=0; return 1;
        }
        if(nid==0x3f53e640 && r_a1) {
            if(r_a1>semas[i].maximum-semas[i].count) { r_v0=0x800201ae; return 1; }
            semas[i].count+=r_a1; r_v0=0;
            // A replacement entry is pending. The scheduler retires the old fiber
            // before its next sleep would reset the status byte to "waiting".
            if(active && r_a0==uid+1 && r_ra==0x11e698) yield_worker();
            for(unsigned j=0;j<worker_count && semas[i].count;j++)
                if(workers[j].waiting==r_a0) resume_worker(&workers[j]);

            return 1;
        }
    }
    return 0;
}

















