#include <switch.h>
#include <malloc.h>
#include <strings.h>
#include <sys/stat.h>
#include <switch/crypto/sha256.h>

#define NX_ROOT "sdmc:/switch/MaverickHunterX"
#define _stricmp strcasecmp
#define VOID void
#define WINAPI
#define DWORD unsigned
#define MemoryBarrier() __atomic_thread_fence(__ATOMIC_SEQ_CST)
#define Sleep(ms) svcSleepThread((uint64_t)(ms)*1000000)
#define GetTickCount64() (armTicksToNs(armGetSystemTick())/1000000)
#ifndef min
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#endif

typedef struct NxFiber {
    uint64_t sp, regs[12], fp[8], control, status;
    void *stack, *arg;
    void (*start)(void *);
} NxFiber;
_Static_assert(offsetof(NxFiber,stack)==184,"context layout");
static NxFiber initial, *running=&initial;
extern void mhx_swap(NxFiber *,NxFiber *);
static _Noreturn void nx_enter(NxFiber *f) {
    f->start(f->arg);
    abort();
}
static NxFiber *nx_create(size_t size,void (*start)(void *),void *arg) {
    NxFiber *f=calloc(1,sizeof *f);
    if(!f) return NULL;
    f->stack=memalign(16,size);
    if(!f->stack) { free(f); return NULL; }
    f->sp=(uintptr_t)f->stack+size;
    f->regs[11]=(uintptr_t)nx_enter;
    f->start=start;
    f->arg=arg;
    __asm__ volatile("mrs %0,fpcr":"=r"(f->control));
    return f;
}
#define ConvertThreadToFiberEx(a,b) (&initial)
#define CreateFiberEx(a,size,c,start,arg) nx_create(size,start,arg)
static void SwitchToFiber(NxFiber *next) {
    NxFiber *from=running;
    running=next;
    mhx_swap(from,next);
}
static void DeleteFiber(NxFiber *f) {
    free(f->stack);
    free(f);
}

static PadState controller;
static int game_window;
static u64 movie_blocked;
static unsigned limit, last_pad;
static const char *replay;
static unsigned presented;
static int self_test,picker_test;
#include "nx_storage.h"
#include "nx_audio.h"
#include "nx_gpu.h"
#include "nx_fps.h"
#include "nx_timing.h"
#include "nx_picker.h"
#include "nx_submit.h"
static void nx_finish(void) {
    audio_close();
    hd_close();
    timing_dump();
    fprintf(stderr,"Exit after %u presents, guest faults %llu\n",presented,(unsigned long long)psp_mem_bad_access);
    fflush(stderr);
}
static void nx_poll(void) {
    if(!appletMainLoop()) exit(0);
    padUpdate(&controller);
    if(padGetButtonsDown(&controller)&HidNpadButton_StickR) fps_visible=!fps_visible;
    const u64 quit=HidNpadButton_Plus|HidNpadButton_Minus;
    if((padGetButtons(&controller)&quit)==quit) exit(0);
}
static void open_display(void) {
    hd_init();
    audio_init();
    game_window=1;
}
static void present(const unsigned *fb) {
    (void)fb;
    nx_poll();
}
// The stage dispatcher remains in state 3 during pause. The player update
// flag goes low while the equipment menu owns the buttons.
static unsigned face_buttons(u64 buttons) {
    static int previous=-1;
    static u64 blocked;
    int playing=psp_read8(0x22eeb0)==3 && psp_read8(0x22e3e3)!=0;
    u64 ab=buttons&(HidNpadButton_A|HidNpadButton_B);
    if(previous!=-1 && previous!=playing) blocked=ab;
    previous=playing;
    blocked&=ab;
    ab&=~blocked;
    return ((ab&HidNpadButton_A)?(playing?0x2000:0x4000):0) |
           ((ab&HidNpadButton_B)?(playing?0x4000:0x2000):0);
}
static unsigned read_pad(unsigned frame) {
    nx_poll();
    if(self_test) {
        u64 test_button=0;
        if(frame>=540 && frame<=545) test_button=HidNpadButton_A;
        if(!picker_test && frame>=625 && frame<=630) test_button=HidNpadButton_A;
        if(picker_test==2 && frame>=1370 && frame<1376) test_button=HidNpadButton_A;
        if(!picker_test && ((frame>=1730 && frame<=1750) || (frame>=2190 && frame<=2195) ||
                            (frame>=2250 && frame<2274))) test_button=HidNpadButton_B;
        unsigned mapped=face_buttons(test_button);
        if(test_button) require(mapped==((frame>=2190 && frame<=2195)?0x2000:0x4000),"A/B mapping");
        if(frame>=370 && frame<=375) return 8;
        if(picker_test==4) {
            if(frame>=1020 && frame<1026) return 32;
            if((frame>=1150 && frame<1156)||(frame>=1510 && frame<1516)) return face_buttons(HidNpadButton_A);
            if(frame>=2535 && frame<2630) return 0x8000;
            if(frame>=2835 && frame<2930) return 0x1000;
            if(frame>=3135 && frame<3230) return face_buttons(HidNpadButton_A);
        }
        if(picker_test==3 && frame>=1020 && frame<1026) return 32;
        if(picker_test==3 && frame>=1150 && frame<1156) return 0x4000;
        if(picker_test==2) {
            if(frame>=1150 && frame<1156) return 1;
            if(frame>=1300 && frame<1306) return 16;
            if(frame>=1370 && frame<1376) return mapped;
        }
        if(picker_test) return mapped;
        if(frame>=505 && frame<=508) return 16;
        if((frame>=540 && frame<=545)||(frame>=625 && frame<=630)) return mapped;
        if(frame<1650) return 0;
        if(frame>=1930 && frame<=1935) return 8;
        if(frame>=1930 && frame<2250) return mapped;
        if(frame>=2250) return 32 | mapped | (frame%40<12?0x8000:0);
        return 32 | mapped
                  | ((frame>=1820 && frame<=1830)?0x8000:0);
    }
    u64 b=padGetButtons(&controller);
    movie_blocked&=b;
    b&=~movie_blocked;
    HidAnalogStickState s=padGetStickPos(&controller,0);
    unsigned p=0;
    if(b&HidNpadButton_Minus) p|=1;
    if(b&HidNpadButton_Plus) p|=8;
    if((b&HidNpadButton_Up)||s.y>15000) p|=16;
    if((b&HidNpadButton_Right)||s.x>15000) p|=32;
    if((b&HidNpadButton_Down)||s.y< -15000) p|=64;
    if((b&HidNpadButton_Left)||s.x< -15000) p|=128;
    if(b&HidNpadButton_L) p|=0x100;
    if(b&HidNpadButton_R) p|=0x200;
    if(b&HidNpadButton_X) p|=0x1000;
    p|=face_buttons(b);
    if(b&HidNpadButton_Y) p|=0x8000;
    return p;
}
// Keep high-frequency diagnostics off the SD card. Errors use stderr.
#define printf(...) ((void)0)
#define puts(...) ((void)0)
