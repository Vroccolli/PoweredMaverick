#include "movie.h"
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/intreadwrite.h>
#include <libswresample/swresample.h>

/* ULUS10068 PSMF. Independent buffered cursors avoid assuming any fixed
   distance between the video and private-stream audio packs. */
typedef struct {
    FILE *iso;
    unsigned offset,left,at,end;
    uint8_t buf[262144+AV_INPUT_BUFFER_PADDING_SIZE];
} Reader;

static int payload(Reader *r,int stream,uint8_t **out) {
    for(;;) {
        if(r->at==r->end) {
            if(!r->left) return 0;
            r->end=r->left>262144?262144:r->left;
            if(fseek(r->iso,r->offset,SEEK_SET) || fread(r->buf,1,r->end,r->iso)!=r->end) return -1;
            r->left-=r->end; r->offset+=r->end; r->at=0;
        }
        unsigned limit=(r->at&~2047u)+2048;
        if(limit>r->end) return -1;
        if(!(r->at&2047)) {
            if(AV_RB32(r->buf+r->at)!=0x1ba) return -1;
            r->at+=14+(r->buf[r->at+13]&7);
        }
        if(limit-r->at<6) { r->at=limit; continue; }
        uint8_t *p=r->buf+r->at;
        unsigned len=6+AV_RB16(p+4);
        if(AV_RB24(p)!=1 || len>limit-r->at) return -1;
        r->at+=len;
        if(p[3]!=stream) continue;
        if(len<9) return -1;
        unsigned start=9+p[8]+(stream==0xbd?4:0);
        if(start>=len) return -1;
        *out=p+start;
        return len-start;
    }
}

typedef struct {
    Reader video,audio;
    AVCodecContext *vc,*ac;
    AVCodecParserContext *parser;
    AVFrame *vf,*af;
    AVPacket *pkt;
    SwrContext *swr;
    uint8_t *ap;
    int avail,used,count;
    int16_t pcm[4096*2],interval[1602*2];
    uint8_t picture[480*272*3/2],input[2048+AV_INPUT_BUFFER_PADDING_SIZE];
    unsigned frames;
    MovieSink sink;
} Movie;

static int sound(Movie *m) {
    uint8_t block[752];
    for(int i=0;i<752;) {
        if(!m->avail) {
            int n=payload(&m->audio,0xbd,&m->ap);
            if(n<=0) return n;
            m->avail=n;
        }
        int take=752-i<m->avail?752-i:m->avail;
        memcpy(block+i,m->ap,take);
        i+=take; m->avail-=take; m->ap+=take;
    }
    if(AV_RB32(block)!=0x0fd0285c || av_new_packet(m->pkt,744)<0) return -1;
    memcpy(m->pkt->data,block+8,744);
    int rc=avcodec_send_packet(m->ac,m->pkt);
    av_packet_unref(m->pkt);
    if(rc<0 || avcodec_receive_frame(m->ac,m->af)<0) return -1;
    uint8_t *dst=(uint8_t*)m->pcm;
    m->used=0;
    return swr_convert(m->swr,&dst,4096,(const uint8_t**)m->af->extended_data,m->af->nb_samples);
}

static int show(Movie *m) {
    AVFrame *v=m->vf;
    if(v->width!=480 || v->height!=272 || (v->format!=AV_PIX_FMT_YUV420P && v->format!=AV_PIX_FMT_YUVJ420P)) return -1;
    uint8_t *p=m->picture;
    for(int j=0;j<3;j++) {
        int w=j?240:480;
        for(int y=0;y<(j?136:272);y++,p+=w) memcpy(p,v->data[j]+y*v->linesize[j],w);
    }
    /* 30000/1001 fps, exactly 8008 stereo samples per five frames. */
    unsigned phase=m->frames%5;
    int n=(phase+1)*8008/5-phase*8008/5;
    for(int i=0;i<n;) {
        if(m->used==m->count) {
            m->count=sound(m);
            if(m->count<0) return -1;
            if(!m->count) { memset(m->interval+2*i,0,4*(n-i)); m->used=0; break; }
        }
        int take=m->count-m->used;
        if(take>n-i) take=n-i;
        memcpy(m->interval+2*i,m->pcm+2*m->used,4*take);
        m->used+=take; i+=take;
    }
    return m->sink(m->frames++,m->picture,m->interval,n,v->color_range==AVCOL_RANGE_JPEG || v->format==AV_PIX_FMT_YUVJ420P)?1:0;
}

static int video_packet(Movie *m,uint8_t *data,int size) {
    if(size) {
        if(av_new_packet(m->pkt,size)<0) return -1;
        memcpy(m->pkt->data,data,size);
    }
    int rc=avcodec_send_packet(m->vc,size?m->pkt:NULL);
    av_packet_unref(m->pkt);
    if(rc<0) return -1;
    while((rc=avcodec_receive_frame(m->vc,m->vf))==0) {
        int result=show(m);
        if(result) return result;
    }
    return rc==AVERROR(EAGAIN) || rc==AVERROR_EOF?0:-1;
}

static int decode(Movie *m) {
    for(;;) {
        uint8_t *src=NULL;
        int n=payload(&m->video,0xe0,&src);
        if(n<0) return -1;
        if(n) memcpy(m->input,src,n);
        memset(m->input+n,0,AV_INPUT_BUFFER_PADDING_SIZE);
        int at=0;
        do {
            uint8_t *data;
            int size;
            int used=av_parser_parse2(m->parser,m->vc,&data,&size,m->input+at,n-at,
                                      AV_NOPTS_VALUE,AV_NOPTS_VALUE,-1);
            if(used<0 || (n && !used && !size)) return -1;
            at+=used;
            if(size) {
                int rc=video_packet(m,data,size);
                if(rc) return rc;
            }
        } while(at<n);
        if(!n) return video_packet(m,NULL,0);
    }
}

int movie_play(FILE *iso,unsigned id,MovieSink sink) {
    if(!iso || !sink || !(id==8 || id==10 || id==15 || id==16 || (id>=66 && id<=68))) return -1;
    long saved=ftell(iso);
    if(saved<0) return -1;
    int rc=-1;
    Movie *m=calloc(1,sizeof *m);
    if(!m) return -1;
    uint8_t h[16];
    if(fseek(iso,29696*2048+id*8,SEEK_SET) || fread(h,1,8,iso)!=8) goto done;
    unsigned pos=29712*2048+AV_RL32(h),bytes=AV_RL32(h+4);
    if(fseek(iso,pos,SEEK_SET) || fread(h,1,16,iso)!=16 || memcmp(h,"PSMF",4) ||
       AV_RB32(h+8)<2048 || AV_RB32(h+8)>bytes || AV_RB32(h+12)>bytes-AV_RB32(h+8)) goto done;
    m->video.iso=iso; m->video.offset=pos+AV_RB32(h+8); m->video.left=AV_RB32(h+12);
    m->audio=m->video; m->sink=sink;
    const AVCodec *v=avcodec_find_decoder(AV_CODEC_ID_H264);
    const AVCodec *a=avcodec_find_decoder(AV_CODEC_ID_ATRAC3P);
    if(!a || !v) goto done;
    m->vc=avcodec_alloc_context3(v); m->ac=avcodec_alloc_context3(a);
    m->parser=av_parser_init(AV_CODEC_ID_H264);
    m->vf=av_frame_alloc(); m->af=av_frame_alloc(); m->pkt=av_packet_alloc();
    if(!m->vc || !m->ac || !m->parser || !m->vf || !m->af || !m->pkt) goto done;
    m->vc->thread_count=1;
    av_channel_layout_default(&m->ac->ch_layout,2);
    m->ac->sample_rate=44100; m->ac->block_align=744;
    if(avcodec_open2(m->vc,v,NULL)<0 || avcodec_open2(m->ac,a,NULL)<0 ||
       swr_alloc_set_opts2(&m->swr,&m->ac->ch_layout,AV_SAMPLE_FMT_S16,48000,
                           &m->ac->ch_layout,m->ac->sample_fmt,44100,0,NULL)<0 ||
       swr_init(m->swr)<0) goto done;
    rc=decode(m);
    if(!m->frames) rc=-1;
done:
    fprintf(stderr,"Movie %u frames %u result %d\n",id,m->frames,rc);
    av_packet_free(&m->pkt);
    av_frame_free(&m->vf); av_frame_free(&m->af);
    if(m->parser) av_parser_close(m->parser);
    avcodec_free_context(&m->vc); avcodec_free_context(&m->ac);
    swr_free(&m->swr); free(m);
    return fseek(iso,saved,SEEK_SET)?-1:rc;
}
