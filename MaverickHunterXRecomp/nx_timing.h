/* Keep the last ~18 minutes at 60 Hz. No SD writes during gameplay. */
typedef struct {
    unsigned frame,triangles,runs,kib,blanks;
    uint64_t game,acquire,record,present,fence;
    unsigned fast,hits,decoded,skipped,fx_triangles;
} FrameTiming;
static FrameTiming timing[65536];
static unsigned blank_count, last_blank;
static uint64_t prior_end;
static void timing_dump(void) {
    if(!presented) return;
    FILE *out=fopen(NX_ROOT "/timing.csv","w");
    if(!out) return;
    fputs("frame,triangles,runs,upload_KiB,guest_vblanks,game_audio_us,acquire_us,record_us,present_us,fence_us,select_fast,cache_hits,decoded_pixels,transparent_skipped,fx_triangles\n",out);
    for(unsigned i=presented>65536?presented-65536:0;i<presented;i++) {
        const FrameTiming *t=&timing[i&65535];
        fprintf(out,"%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u\n",t->frame,t->triangles,t->runs,t->kib,t->blanks,
            (unsigned)(armTicksToNs(t->game)/1000),(unsigned)(armTicksToNs(t->acquire)/1000),
            (unsigned)(armTicksToNs(t->record)/1000),(unsigned)(armTicksToNs(t->present)/1000),
            (unsigned)(armTicksToNs(t->fence)/1000),t->fast,t->hits,t->decoded,t->skipped,t->fx_triangles);
    }
    fclose(out);
}
