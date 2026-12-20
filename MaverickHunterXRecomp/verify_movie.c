/* Link with movie.c, avcodec, swresample and avutil. Pass the US disc path. */
#include "movie.h"
#include <libavutil/sha.h>
#include <libavutil/mem.h>
#include <stdlib.h>
#include <string.h>

static struct AVSHA *frame_hash,*sequence;
static unsigned frames,samples,audible;

static int accept(unsigned index,const uint8_t *pixels,const int16_t *pcm,unsigned n,int full) {
    if(index!=frames || (n!=1601 && n!=1602)) return 1;
    uint8_t digest[32];
    av_sha_init(frame_hash,256);
    av_sha_update(frame_hash,pixels,195840);
    av_sha_final(frame_hash,digest);
    av_sha_update(sequence,digest,32);
    for(unsigned i=0;i<n*2;i++) if(abs(pcm[i])>32) audible++;
    samples+=n;
    frames++;
    return 0;
}
static int skip(unsigned i,const uint8_t *p,const int16_t *a,unsigned n,int full) {
    return i==4;
}
int main(int argc,char **argv) {
    FILE *f=argc==2?fopen(argv[1],"rb"):NULL;
    frame_hash=av_sha_alloc();
    sequence=av_sha_alloc();
    if(!f || !frame_hash || !sequence || fseek(f,98765,SEEK_SET)) return 2;
    av_sha_init(sequence,256);
    if(movie_play(f,8,skip)!=1 || ftell(f)!=98765 ||
       movie_play(f,66,accept)!=0 || ftell(f)!=98765) return 1;
    uint8_t result[32];
    char hex[65];
    av_sha_final(sequence,result);
    for(unsigned i=0;i<32;i++) sprintf(hex+2*i,"%02x",result[i]);
    printf("%u frames, %u stereo samples, %u audible values, SHA256 %s\n",frames,samples,audible,hex);
    av_free(sequence); av_free(frame_hash); fclose(f);
    /* SHA256 of concatenated binary SHA256 values from FFmpeg framehash. */
    return frames!=3942 || samples!=6313507 || !audible ||
        strcmp(hex,"bca32e972ef5103f747ef46384095785de503db382e5230185fbd453aa07919f")!=0;
}
