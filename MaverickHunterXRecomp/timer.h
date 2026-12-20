/* One virtual timer, using microseconds relative to StartVTimer. */
static struct {
    unsigned handler, argument;
    int allocated, running;
    uint64_t deadline, origin;
} sound_timer;

static uint64_t elapsed_us(void) {
    if(use_virtual_clock) return ++virtual_us;
#ifdef __SWITCH__
    return armTicksToNs(armGetSystemTick())/1000;
#else
    LARGE_INTEGER ticks,hz;
    QueryPerformanceCounter(&ticks);
    QueryPerformanceFrequency(&hz);
    return ticks.QuadPart/hz.QuadPart*1000000ull +
           ticks.QuadPart%hz.QuadPart*1000000ull/hz.QuadPart;
#endif
}
static void run_sound_timer(void);
static int timer_service(unsigned nid) {
    enum { timer_id=0x600 };
    if(nid==0x20fff560 && !sound_timer.allocated &&
       (!r_a1 || (psp_mem_ptr(r_a1,4) && !psp_read32(r_a1)))) {
        sound_timer.allocated=1;
        r_v0=timer_id; return 1;
    }
    if(!sound_timer.allocated || r_a0!=timer_id) return 0;
    if(nid==0x53b00e9a && r_t0 && psp_lookup(r_t0)) {
        sound_timer.handler=r_t0;
        sound_timer.argument=r_t1;
        sound_timer.deadline=((uint64_t)r_a3<<32)|r_a2;
        printf("Sound timer handler %08X deadline %llu us\n",r_t0,sound_timer.deadline);
        r_v0=0; return 1;
    }
    if(nid==0xc68d9437) {
        r_v0=sound_timer.running;
        if(!sound_timer.running) sound_timer.origin=elapsed_us();
        sound_timer.running=1;
        run_sound_timer();
        return 1;
    }
    return 0;
}
static unsigned interrupts_enabled=1;
static void run_sound_timer(void) {
    if(!sound_timer.running || !sound_timer.handler || !interrupts_enabled) return;
    uint64_t now=elapsed_us()-sound_timer.origin;
    if(now<sound_timer.deadline) return;
    psp_cpu_state saved=psp_cpu;
    interrupts_enabled=0;
    memset(&psp_cpu,0,sizeof psp_cpu);
    r_sp=0x09d00000-128;
    r_a0=0x600;
    r_a1=(unsigned)sound_timer.deadline;
    r_a2=(unsigned)now;
    r_a3=sound_timer.argument;
    psp_lookup(sound_timer.handler)();
    if(r_v0) sound_timer.deadline+=r_v0;
    else sound_timer.handler=0;
    psp_cpu=saved;
    interrupts_enabled=1;
}


