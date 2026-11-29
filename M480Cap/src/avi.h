#ifndef M480CAP_AVI_H
#define M480CAP_AVI_H
#include <stdio.h>
#define AVI_HDR_LEN 512
typedef struct {
    FILE *f;
    int w, h, fps_num, fps_den, arate, ach;
    unsigned int pos, movi_size, frames, abytes, maxchunk;
    unsigned int *idx, idx_n, idx_cap;
    int err;
} AviW;
int avi_open(AviW *a, FILE *f, int w, int h, int fps_num, int fps_den, int arate, int ach);
int avi_video(AviW *a, const void *jpg, unsigned int len);   /* len 0 = 앞 장면 그대로 */
int avi_audio(AviW *a, const void *pcm, unsigned int len);
int avi_close(AviW *a);
#endif
