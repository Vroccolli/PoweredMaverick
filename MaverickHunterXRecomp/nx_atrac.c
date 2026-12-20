/* Decode complete RIFF buffers supplied by the game's own archive reader. */
#include <libavcodec/avcodec.h>
#include <libavutil/intreadwrite.h>
#include <libavutil/mem.h>
#include <libavutil/samplefmt.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "psprecomp/mem.h"
#include "psprecomp/cpu.h"

typedef struct {
    AVCodecContext *ctx;
    AVPacket *packet;
    AVFrame *frame;
    const unsigned char *data;
    unsigned bytes,offset,block,rate,channels,total,pos,skip,loop,end;
    int loops;
} Track;
static Track tracks[6];
static unsigned decoded,errors,nonzero;
static void release(Track *t) {
    av_frame_free(&t->frame);
    av_packet_free(&t->packet);
    avcodec_free_context(&t->ctx);
    *t=(Track){0};
}
void atrac_finish(void) {
    fprintf(stderr,"ATRAC blocks %u audible %u errors %u\n",decoded,nonzero,errors);
    for(unsigned i=0;i<6;i++) release(&tracks[i]);
}
static int open_track(const uint8_t *p,unsigned n) {
    if(!p || n<44 || memcmp(p,"RIFF",4) || memcmp(p+8,"WAVE",4)) return -1;
    unsigned id=0;
    while(id<6 && tracks[id].ctx) id++;
    if(id==6) return -1;
    Track *t=&tracks[id];
    *t=(Track){0};
    const uint8_t *fmt=NULL;
    unsigned fmtlen=0;
    for(unsigned at=12;at<=n-8;) {
        const uint8_t *chunk=p+at,*d=chunk+8;
        unsigned len=AV_RL32(chunk+4);
        if(len>n-at-8) return -1;
        if(!memcmp(chunk,"fmt ",4)) { fmt=d; fmtlen=len; }
        if(!memcmp(chunk,"fact",4)&&len>=8) { t->total=AV_RL32(d); t->skip=AV_RL32(d+4); }
        if(!memcmp(chunk,"smpl",4)&&len>=60&&AV_RL32(d+28)) {
            t->loop=AV_RL32(d+44); t->end=AV_RL32(d+48);
        }
        if(!memcmp(chunk,"data",4)) { t->data=d; t->bytes=len; break; }
        at+=8+len+(len&1);
    }
    if(!fmt || fmtlen<18 || !t->data || AV_RL32(fmt+4)!=44100) return -1;
    t->block=AV_RL16(fmt+12); t->channels=AV_RL16(fmt+2);
    t->rate=(AV_RL32(fmt+8)*8+500)/1000;
    unsigned tag=AV_RL16(fmt);
    if((tag!=0x270 && tag!=0xfffe) || !t->block || t->block>t->bytes ||
        !t->channels || t->channels>2 || !t->total || t->skip>4096) return -1;
    const AVCodec *codec=avcodec_find_decoder(tag==0x270?AV_CODEC_ID_ATRAC3:AV_CODEC_ID_ATRAC3P);
    if(!codec) return -1;
    t->ctx=avcodec_alloc_context3(codec);
    t->packet=av_packet_alloc();
    t->frame=av_frame_alloc();
    if(!t->ctx || !t->packet || !t->frame) goto fail;
    av_channel_layout_default(&t->ctx->ch_layout,t->channels);
    t->ctx->sample_rate=44100;
    t->ctx->block_align=t->block;
    if(tag==0x270) {
        if(fmtlen!=32) goto fail;
        t->ctx->extradata_size=14;
        t->ctx->extradata=av_mallocz(14+AV_INPUT_BUFFER_PADDING_SIZE);
        if(!t->ctx->extradata) goto fail;
        memcpy(t->ctx->extradata,fmt+18,14);
    }
    if(avcodec_open2(t->ctx,codec,NULL)<0 || av_new_packet(t->packet,t->block)<0) goto fail;
    if(decoded<2000) fprintf(stderr,"ATRAC id %u tag %x channels %u samples %u rate %u\n",id,tag,t->channels,t->total,t->rate);
    return id;
fail:
    release(t);
    return -1;
}
static unsigned decode(Track *t,int16_t *out) {
    while(t->offset<=t->bytes-t->block && t->pos<t->total) {
        memcpy(t->packet->data,t->data+t->offset,t->block);
        t->offset+=t->block;
        AVFrame *f=t->frame;
        if(avcodec_send_packet(t->ctx,t->packet)<0 || avcodec_receive_frame(t->ctx,f)<0 ||
           f->format!=AV_SAMPLE_FMT_FLTP || f->nb_samples>2048 || f->nb_samples<=0) {
            errors++;
            if(errors<4) fprintf(stderr,"ATRAC decode failed at %u\n",t->offset);
            return 0;
        }
        unsigned skip=t->skip<(unsigned)f->nb_samples?t->skip:(unsigned)f->nb_samples;
        t->skip-=skip;
        unsigned count=f->nb_samples-skip;
        if(!count) continue;
        if(count>t->total-t->pos) count=t->total-t->pos;
        unsigned loud=0;
        for(unsigned j=0;j<count;j++) for(unsigned c=0;c<2;c++) {
            float x=((float*)f->data[c%t->channels])[skip+j]*32768.f;
            int v=x>32767?32767:x< -32768?-32768:(int)x;
            out[2*j+c]=v;
            if(v>32 || v< -32) loud=1;
        }
        decoded++; nonzero+=loud;
        t->pos+=count;
        return count;
    }
    return 0;
}
static void put(unsigned p,unsigned v) {
    if(p && psp_mem_ptr(p,4)) psp_write32(p,v);
}
int atrac_service(unsigned nid) {
    unsigned id=psp_cpu.r[4],a=psp_cpu.r[5],b=psp_cpu.r[6],c=psp_cpu.r[7],d=psp_cpu.r[8];
    if(nid==0x7a20e7af) {
        int result=open_track(psp_mem_ptr(id,a),a);
        if(result<0) fprintf(stderr,"ATRAC unsupported data %08X size %u\n",id,a);
        psp_cpu.r[2]=result;
        return 1;
    }
    if(id>=6 || !tracks[id].ctx) return 0;
    Track *t=&tracks[id];
    switch(nid) {
    case 0x61eb33f5:
        if(t->channels==1) fprintf(stderr,"Voice decoded %u/%u samples\n",t->pos,t->total);
        release(t); break;
    case 0x9ae849a7: put(a,~0u); break;
    case 0xa2bba8be: put(a,t->total-1); put(b,t->end?t->loop:~0u); put(c,t->end?t->end:~0u); break;
    case 0x31668baa: put(a,t->channels); break;
    case 0xa554a158: put(a,t->rate); break;
    case 0xfaa4f89b: put(a,t->loops); put(b,t->end!=0); break;
    case 0x868120b5: t->loops=(int)a; break;
    case 0xe23e3a35: put(a,t->pos); break;
    case 0x5d268707: put(a,0); put(b,0); put(c,0); break;
    case 0x83e85ea0: put(a,0); put(b,0); break;
    case 0x7db31251: case 0x83bf7afd: break;
    case 0x6a8c3cd5: {
        int16_t *dst=psp_mem_ptr(a,8192);
        if(!dst) return 0;
        unsigned count=decode(t,dst);
        int done=!count || t->pos>=t->total || t->offset>t->bytes-t->block;
        if(done && count && t->loops && t->end) {
            if(t->loops>0) t->loops--;
            unsigned grain=t->ctx->codec_id==AV_CODEC_ID_ATRAC3?1024:2048;
            t->offset=t->loop/grain*t->block; t->skip=t->loop%grain;
            t->pos=t->loop;
            avcodec_flush_buffers(t->ctx);
            done=0;
        }
        put(b,count); put(c,done); put(d,~0u);
        if(!count) { psp_cpu.r[2]=0x80630024; return 1; }
        break;
    }
    default:return 0;
    }
    psp_cpu.r[2]=0;
    return 1;
}
