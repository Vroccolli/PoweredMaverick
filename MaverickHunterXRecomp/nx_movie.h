#include "movie.h"

static u64 movie_start;
static int movie_skip(void) {
    nx_poll();
    u64 pressed=padGetButtonsDown(&controller)&(HidNpadButton_Plus|HidNpadButton_A);
    if(pressed) movie_blocked|=pressed;
    return pressed!=0;
}

static int movie_present(unsigned i,const uint8_t *picture,const int16_t *audio,unsigned samples,int full) {
    if(!i) movie_start=armGetSystemTick();
    u64 target=(u64)i*1001000000ULL/30;
    for(;;) {
        if(movie_skip()) return 1;
        u64 elapsed=armTicksToNs(armGetSystemTick()-movie_start);
        if(elapsed>=target) {
            // Recover from a slow read without sending a burst to audout.
            if(elapsed-target>50000000) movie_start+=armNsToTicks(elapsed-target);
            break;
        }
        svcSleepThread(min(target-elapsed,5000000ULL));
    }
    for(unsigned j=0;j<samples*2;j++) {
        pending_pcm[used_pcm++]=audio[j]/2;
        if(used_pcm==2048) { audio_submit(); used_pcm=0; }
    }
    hd_reset(65535);
    unsigned mat[10]={hd_copy(picture,480*272*3/2),full};
    gpu.material=hd_copy(mat,sizeof mat);
    gpu.runs[gpu.nruns++]=(HdRun){{.fast=5},0};
    hd_quad((HdVertex){0,0,0,1,0,0,~0u,0},(HdVertex){480,272,0,1,1,1,~0u,0});
    hd_submit(0);
    return 0;
}

static void nx_movie(unsigned id) {
    nx_poll();
    movie_active=1;
    unsigned before=dropped;
    int result=movie_play(disc,id,movie_present);
    if(used_pcm && result==0) {
        memset(pending_pcm+used_pcm,0,sizeof pending_pcm-used_pcm*sizeof *pending_pcm);
        audio_submit();
    }
    used_pcm=0;
    movie_active=0;
    hd_reset(65535);
    fprintf(stderr,"Movie %u exit %d audio drops %u\n",id,result,dropped-before);
}
