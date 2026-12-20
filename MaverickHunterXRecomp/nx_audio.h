/* 44.1 kHz PSP stereo queues, drained at one guest video tick per frame. */
int atrac_service(unsigned nid);
void atrac_finish(void);
static int16_t pcm[6][2048] __attribute__((aligned(4096)));
static AudioOutBuffer audio_out[6];
static int16_t pending_pcm[2048];
static unsigned busy[6],audio_up,audio_running,queued,dropped,used_pcm,audible,peak;
typedef struct { int16_t lr[16384][2]; unsigned r,w,started,shortages; } SoundRing;
static SoundRing rings[8];
static int16_t clamp16(int x) { return x>32767?32767:x< -32768?-32768:x; }
static FILE *recording;
static void audio_init(void) {
    if(self_test) recording=fopen(NX_ROOT "/test.pcm","wb");
    Result rc=audoutInitialize();
    audio_up=R_SUCCEEDED(rc);
    if(audio_up && audoutGetSampleRate()==48000 && audoutGetChannelCount()==2 &&
       audoutGetPcmFormat()==PcmFormat_Int16) {
        rc=audoutStartAudioOut();
        audio_running=R_SUCCEEDED(rc);
    }
    fprintf(stderr,"Audio started %u rc %08X\n",audio_running,rc);
}
static void audio_close(void) {
    if(recording) fclose(recording);
    if(audio_running) audoutStopAudioOut();
    if(audio_up) audoutExit();
    fprintf(stderr,"Audio queued %u dropped %u audible %u peak %u\n",queued,dropped,audible,peak);
    for(unsigned i=0;i<8;i++) if(rings[i].w)
        fprintf(stderr,"Audio ch %u samples %u short ticks %u pending %u\n",i,rings[i].w,rings[i].shortages,rings[i].w-rings[i].r);
    atrac_finish();
}
static void audio_queue(unsigned ch,unsigned buf,unsigned n,int left,int right) {
    const int16_t *src=psp_mem_ptr(buf,n*4);
    SoundRing *q=rings+ch;
    if(!src || n>16384) return;
    if(q->w-q->r+n>16384) { q->r=q->w; q->started=0; }
    if(!q->started) q->started=presented+2;
    for(unsigned i=0;i<n;i++) {
        int16_t *p=q->lr[q->w++&16383];
        p[0]=clamp16((int64_t)src[i*2]*left/32768);
        p[1]=clamp16((int64_t)src[i*2+1]*right/32768);
    }
}
static void audio_submit(void) {
    if(recording) fwrite(pending_pcm,1,sizeof pending_pcm,recording);
    if(!audio_running) return;
    for(unsigned i=0;i<6;i++) {
        AudioOutBuffer *done=NULL;
        u32 count=0;
        if(R_FAILED(audoutGetReleasedAudioOutBuffer(&done,&count)) || !count) break;
        for(unsigned j=0;j<6;j++) if(done==&audio_out[j]) busy[j]=0;
    }
    unsigned slot=0;
    while(slot<6 && busy[slot]) slot++;
    if(slot==6) { dropped++; return; }
    memcpy(pcm[slot],pending_pcm,sizeof pending_pcm);
    AudioOutBuffer *b=audio_out+slot;
    b->buffer=pcm[slot]; b->buffer_size=b->data_size=sizeof pending_pcm;
    if(R_FAILED(audoutAppendAudioOutBuffer(b))) { dropped++; return; }
    busy[slot]=1; queued++;
}
static void audio_tick(void) {
    int mix[735][2]={0};
    for(unsigned ch=0;ch<8;ch++) {
        SoundRing *q=rings+ch;
        if(!q->started || presented<q->started) continue;
        if(q->w-q->r<735) { q->shortages++; q->started=0; }
        for(unsigned i=0;i<735 && q->r!=q->w;i++) {
            int16_t *p=q->lr[q->r++&16383];
            mix[i][0]+=p[0]; mix[i][1]+=p[1];
        }
    }
    static int prev[2];
    for(unsigned i=0;i<800;i++) {
        // Keep weights signed. An unsigned product turns negative PCM into full-scale noise.
        int j=i*735/800,frac=i*735%800;
        for(int c=0;c<2;c++) {
            int before=j?mix[j-1][c]:prev[c];
            int sample=clamp16((before*(800-frac)+mix[j][c]*frac)/1600);
            if(abs(sample)>peak) peak=abs(sample);
            if(abs(sample)>32) audible++;
            pending_pcm[used_pcm++]=sample;
        }
        if(used_pcm==2048) { audio_submit(); used_pcm=0; }
    }
    memcpy(prev,mix[734],sizeof prev);
    if(presented%600==0)
        fprintf(stderr,"Audio queued %u dropped %u audible %u peak %u\n",queued,dropped,audible,peak);
}
