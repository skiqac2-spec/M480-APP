/*
 * AVI 쓰기 (MJPEG 영상 + 선택: PCM 마이크 소리)
 *  - 제때 못 찍은 칸은 빈 영상 조각(크기 0)으로 채움 → 재생기가 앞 장면을 유지해
 *    시간이 정확히 맞음 (VirtualDub/ffmpeg/VLC/WMP 모두 지원)
 *  - 끝낼 때 머리말의 장면 수·길이를 고쳐 씀
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "avi.h"

#define OFF_RIFFSIZE   4
#define HDRL_START     12

static void w32(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}
static void w16(unsigned char *p, unsigned int v)
{
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8);
}
static void fcc(unsigned char *p, const char *s) { memcpy(p, s, 4); }

static void fput32(AviW *a, unsigned int v)
{
    unsigned char b[4];
    w32(b, v);
    fwrite(b, 1, 4, a->f);
}

/* 머리말 전체를 만들어 씀 (열 때와 닫을 때 같은 함수) */
static int build_header(AviW *a, unsigned char *h)
{
    int p = 0, strl0, hdrl0, n;
    unsigned int usf = a->fps_den ? (unsigned)(1000000.0 * a->fps_den / a->fps_num + 0.5) : 100000;
    memset(h, 0, 512);
    fcc(h + p, "RIFF"); p += 4; p += 4; fcc(h + p, "AVI "); p += 4;
    fcc(h + p, "LIST"); p += 4; hdrl0 = p; p += 4; fcc(h + p, "hdrl"); p += 4;
    /* avih */
    fcc(h + p, "avih"); p += 4; w32(h + p, 56); p += 4;
    w32(h + p, usf);
    w32(h + p + 4, 0);
    w32(h + p + 8, 0);
    w32(h + p + 12, 0x10 | 0x100);             /* HASINDEX | ISINTERLEAVED */
    w32(h + p + 16, a->frames);
    w32(h + p + 20, 0);
    w32(h + p + 24, a->arate ? 2 : 1);
    w32(h + p + 28, a->maxchunk ? a->maxchunk : 65536);
    w32(h + p + 32, (unsigned)a->w);
    w32(h + p + 36, (unsigned)a->h);
    p += 56;
    /* 영상 strl */
    fcc(h + p, "LIST"); p += 4; strl0 = p; p += 4; fcc(h + p, "strl"); p += 4;
    fcc(h + p, "strh"); p += 4; w32(h + p, 56); p += 4;
    fcc(h + p, "vids"); fcc(h + p + 4, "MJPG");
    w32(h + p + 20, (unsigned)a->fps_den);      /* scale */
    w32(h + p + 24, (unsigned)a->fps_num);      /* rate */
    w32(h + p + 32, a->frames);                 /* length */
    w32(h + p + 36, a->maxchunk ? a->maxchunk : 65536);
    w32(h + p + 40, 0xFFFFFFFFu);
    w16(h + p + 52, (unsigned)a->w); w16(h + p + 54, (unsigned)a->h);
    p += 56;
    fcc(h + p, "strf"); p += 4; w32(h + p, 40); p += 4;
    w32(h + p, 40); w32(h + p + 4, (unsigned)a->w); w32(h + p + 8, (unsigned)a->h);
    w16(h + p + 12, 1); w16(h + p + 14, 24); fcc(h + p + 16, "MJPG");
    w32(h + p + 20, (unsigned)(a->w * a->h * 3));
    p += 40;
    w32(h + strl0, (unsigned)(p - strl0 - 4));
    if (a->arate) {
        unsigned ba = 2 * (unsigned)a->ach;
        fcc(h + p, "LIST"); p += 4; strl0 = p; p += 4; fcc(h + p, "strl"); p += 4;
        fcc(h + p, "strh"); p += 4; w32(h + p, 56); p += 4;
        fcc(h + p, "auds");
        w32(h + p + 20, ba);                        /* scale = 한 묶음 바이트 */
        w32(h + p + 24, (unsigned)a->arate * ba);   /* rate = 초당 바이트 */
        w32(h + p + 32, a->abytes / ba);            /* length (묶음 수) */
        w32(h + p + 36, (unsigned)a->arate * ba / 4);
        w32(h + p + 40, 0xFFFFFFFFu);
        w32(h + p + 44, ba);                        /* sampleSize */
        p += 56;
        fcc(h + p, "strf"); p += 4; w32(h + p, 18); p += 4;
        w16(h + p, 1); w16(h + p + 2, (unsigned)a->ach);
        w32(h + p + 4, (unsigned)a->arate); w32(h + p + 8, (unsigned)a->arate * ba);
        w16(h + p + 12, ba); w16(h + p + 14, 16); w16(h + p + 16, 0);
        p += 18;
        w32(h + strl0, (unsigned)(p - strl0 - 4));
    }
    w32(h + hdrl0, (unsigned)(p - hdrl0 - 4));
    /* JUNK 로 고정 길이 맞춤 */
    n = AVI_HDR_LEN - p - 12 - 8;
    fcc(h + p, "JUNK"); p += 4; w32(h + p, (unsigned)n); p += 4; p += n;
    fcc(h + p, "LIST"); p += 4;
    w32(h + p, a->movi_size + 4); p += 4;
    fcc(h + p, "movi"); p += 4;
    return p;
}

int avi_open(AviW *a, FILE *f, int w, int h, int fps_num, int fps_den, int arate, int ach)
{
    unsigned char hb[512];
    memset(a, 0, sizeof(*a));
    a->f = f; a->w = w; a->h = h;
    a->fps_num = fps_num; a->fps_den = fps_den ? fps_den : 1;
    a->arate = arate; a->ach = ach ? ach : 1;
    a->idx_cap = 4096;
    a->idx = (unsigned int *)malloc(a->idx_cap * 16);
    if (!a->idx) return 0;
    build_header(a, hb);
    if (fwrite(hb, 1, AVI_HDR_LEN, f) != AVI_HDR_LEN) return 0;
    a->pos = AVI_HDR_LEN;
    return 1;
}

static int add_chunk(AviW *a, const char *id, const void *data, unsigned int len, int key)
{
    unsigned char hd[8];
    unsigned int *e;
    if (a->err) return 0;
    if (a->idx_n >= a->idx_cap) {
        unsigned int *ni = (unsigned int *)realloc(a->idx, a->idx_cap * 2 * 16);
        if (!ni) { a->err = 1; return 0; }
        a->idx = ni; a->idx_cap *= 2;
    }
    e = a->idx + a->idx_n * 4;
    memcpy(&e[0], id, 4);
    e[1] = key ? 0x10 : 0;
    e[2] = a->pos - (AVI_HDR_LEN - 4);          /* 'movi' 글자 위치 기준 */
    e[3] = len;
    fcc(hd, id); w32(hd + 4, len);
    if (fwrite(hd, 1, 8, a->f) != 8) { a->err = 1; return 0; }
    if (len && fwrite(data, 1, len, a->f) != len) { a->err = 1; return 0; }
    if (len & 1) { fputc(0, a->f); }
    a->pos += 8 + len + (len & 1);
    a->movi_size += 8 + len + (len & 1);
    a->idx_n++;
    if (len > a->maxchunk) a->maxchunk = len;
    return 1;
}

int avi_video(AviW *a, const void *jpg, unsigned int len)
{
    if (!add_chunk(a, "00dc", jpg, len, len != 0)) return 0;
    a->frames++;
    return 1;
}

int avi_audio(AviW *a, const void *pcm, unsigned int len)
{
    if (!a->arate || !len) return 1;
    if (!add_chunk(a, "01wb", pcm, len, 1)) return 0;
    a->abytes += len;
    return 1;
}

int avi_close(AviW *a)
{
    unsigned char hb[512];
    unsigned char *buf;
    unsigned int i, n = a->idx_n * 16;
    int ok = !a->err;
    /* idx1 */
    buf = (unsigned char *)malloc(n + 8);
    if (buf) {
        fcc(buf, "idx1"); w32(buf + 4, n);
        for (i = 0; i < a->idx_n; i++) {
            unsigned int *e = a->idx + i * 4;
            memcpy(buf + 8 + i * 16, &e[0], 4);
            w32(buf + 8 + i * 16 + 4, e[1]);
            w32(buf + 8 + i * 16 + 8, e[2]);
            w32(buf + 8 + i * 16 + 12, e[3]);
        }
        if (fwrite(buf, 1, n + 8, a->f) != n + 8) ok = 0;
        free(buf);
    } else ok = 0;
    a->pos += n + 8;
    /* 머리말 다시 씀 */
    build_header(a, hb);
    w32(hb + OFF_RIFFSIZE, a->pos - 8);
    fseek(a->f, 0, SEEK_SET);
    if (fwrite(hb, 1, AVI_HDR_LEN, a->f) != AVI_HDR_LEN) ok = 0;
    free(a->idx);
    a->idx = NULL;
    return ok;
}
