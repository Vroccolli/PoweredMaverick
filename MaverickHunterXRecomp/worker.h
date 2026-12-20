/* Cooperative startup workers, each with its own native and guest stack. */
typedef struct Worker {
    struct Worker *caller;
    unsigned waiting;
    uint64_t wake_at;
    void *fiber;
    psp_cpu_state cpu;
    unsigned id,entry,low,high,callback;
    int registered,ready;
} Worker;
static Worker workers[24], *active, *pending;
static unsigned worker_count, ceiling=stack_base;
static void *main_fiber;
static psp_cpu_state parent;
static VOID WINAPI run_worker(void *argp) {
    Worker *w=argp;
    if(w->entry==0x1d9a0) {
        printf("Stage entry %u, character %u\n",psp_read8(0x22384c),psp_read8(0x223851));
    }
    psp_lookup(w->entry)();
    require(0,"unexpected worker return");
}
static void resume_worker(Worker *w) {
    Worker *caller=active;
    w->caller=caller;
    if(caller) caller->cpu=psp_cpu;
    else parent=psp_cpu;
    active=w;
    psp_cpu=w->cpu;
    SwitchToFiber(w->fiber);
    require(active==caller,"worker caller");
}
static void suspend_worker(unsigned waiting) {
    Worker *w=active;
    w->waiting=waiting;
    w->cpu=psp_cpu;
    active=w->caller;
    psp_cpu=active?active->cpu:parent;
    SwitchToFiber(active?active->fiber:main_fiber);
    w->waiting=0;
}
static int worker_service(uint32_t nid) {
    if(nid==0x383f7bcc && r_a0>0x200 && r_a0<=0x200+worker_count) {
        Worker *w=&workers[r_a0-0x201];
        if(!w->fiber || w==active || w==pending) return 0;
        printf("Retiring worker %u entry %08X\n",w->id,w->entry);
        DeleteFiber(w->fiber);
        w->fiber=NULL; w->wake_at=0; w->waiting=w->ready=0;
        r_v0=0; return 1;
    }
    if(nid==0x446d8de6 && !pending && !r_t1 &&
       r_a3>=512 && r_a3<=0x40000 && r_a1 && psp_lookup(r_a1)) {
        unsigned i=0, size=(r_a3+255)&~255u;
        while(i<worker_count && (workers[i].fiber || workers[i].high-workers[i].low<size)) i++;
        if(i==24) return 0;
        Worker *w=&workers[i];
        if(i==worker_count) {
            if(ceiling-size<0x09d00000) return 0;
            worker_count++;
            w->high=ceiling;
            w->low=ceiling-=size;
        }
        unsigned hi=w->high,lo=w->low;
        memset(w,0,sizeof *w);
        w->high=hi; w->low=lo;
        w->id=0x201+i;
        w->entry=r_a1;
        printf("Worker %u entry %08X priority %u stack %u\n",w->id,r_a1,r_a2,r_a3);
        if(!main_fiber) main_fiber=ConvertThreadToFiberEx(NULL,FIBER_FLAG_FLOAT_SWITCH);
        w->fiber=CreateFiberEx(0,0x400000,FIBER_FLAG_FLOAT_SWITCH,run_worker,w);
        require(main_fiber && w->fiber,"fiber creation");
        pending=w;
        r_v0=w->id; return 1;
    }
    if(nid==0xf475845d && pending && !pending->ready && r_a0==pending->id && r_a1<=256 &&
       (!r_a1 || (r_a2 && psp_mem_ptr(r_a2,r_a1)))) {
        Worker *w=pending;
        pending=NULL;
        unsigned top=w->high-256, data=top-((r_a1+15)&~15u);
        require(data>=w->low+128,"worker stack");
        memset(psp_mem_ptr(w->low,w->high-w->low),255,w->high-w->low);
        memset(psp_mem_ptr(top,256),0,256);
        psp_write32(w->low,w->id);
        psp_write32(top+0xc0,w->id);
        psp_write32(top+0xc8,w->low);
        psp_write32(top+0xf8,~0u); psp_write32(top+0xfc,~0u);
        if(r_a1) memcpy(psp_mem_ptr(data,r_a1),psp_mem_ptr(r_a2,r_a1),r_a1);
        w->cpu.r[4]=r_a1; w->cpu.r[5]=r_a1?data:0;
        w->cpu.r[26]=top;
        w->cpu.r[30]=w->cpu.r[31]=w->cpu.r[29]=data-64;
        if(active) resume_worker(w);
        else { pending=w; w->ready=1; }
        r_v0=0; return 1;
    }
    if(!active && nid==0xd59ead2f && r_a0>0x200 && r_a0<=0x200+worker_count) {
        Worker *w=&workers[r_a0-0x201];
        if(!w->ready || w->waiting || w->wake_at) return 0;
        pending=w; r_v0=0; return 1;
    }
    if(!active && pending && pending->ready && nid==0x4e3a1105 && r_a0==uid+1) {
        Worker *w=pending;
        pending=NULL;
        resume_worker(w);
        while(w->wake_at) {
            uint64_t now=elapsed_us();
            if(use_virtual_clock) virtual_us=max(virtual_us,w->wake_at);
            else if(w->wake_at>now) Sleep((DWORD)((w->wake_at-now+999)/1000));
            w->wake_at=0;
            resume_worker(w);
        }
    }
    if(!active) return 0;
    if(nid==0xe81caf8f && !active->callback && !r_a2 && r_a1 && psp_lookup(r_a1)) {
        active->callback=r_a1; r_v0=active->id+0x100; return 1;
    }
    if(((nid==0x4ac57943 && active->entry==0x11d994) ||
        (nid==0xaee7404d && active->entry==0x11e918)) &&
        r_a0==active->id+0x100 && active->callback) {
        active->registered=1; r_v0=0; return 1;
    }
    if(nid==0x349d6d6c && active->registered) { r_v0=0; return 1; }
    return 0;
}
static void yield_worker(void) {
    // Diagnostic stage selection after New Game initializes the profile.
    // State 2 is the next stage load (table 0x1a76ac, routine 0x1dd30).
    if(stage_test && active->entry==0x1d9a0 && psp_read8(0x22eeb0)==2) {
        printf("Stage diagnostic override %u\n",stage_test);
        psp_write8(0x22384c,stage_test);
        stage_test=0;
    }
    printf("Worker %u signalled the main thread.\n",active->id);
    suspend_worker(0);
}







