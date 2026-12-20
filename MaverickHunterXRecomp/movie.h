#pragma once
#include <stdio.h>
#include <stdint.h>
/* One packed 480x272 YUV420P picture and its 48 kHz stereo interval.
   The receiver returns nonzero to skip. Movie playback preserves the disc cursor. */
typedef int (*MovieSink)(unsigned index,const uint8_t *picture,const int16_t *audio,unsigned samples,int full);
int movie_play(FILE *iso,unsigned id,MovieSink sink);
