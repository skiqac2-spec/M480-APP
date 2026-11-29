#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
typedef unsigned int DWORD; typedef FILE* HANDLE; typedef long LONG; typedef int BOOL;
#define INVALID_HANDLE_VALUE ((FILE*)-1)
#define GENERIC_READ 0
#define FILE_SHARE_READ 0
#define OPEN_EXISTING 0
#define FILE_ATTRIBUTE_NORMAL 0
#define FILE_BEGIN 0
static HANDLE CreateFileW(const wchar_t*p,int a,int b,void*c,int d,int e,void*f){char n[256];wcstombs(n,p,256);FILE*x=fopen(n,"rb");return x?x:INVALID_HANDLE_VALUE;}
static DWORD GetFileSize(HANDLE h,void*x){long c=ftell(h);fseek(h,0,SEEK_END);long s=ftell(h);fseek(h,c,SEEK_SET);return s;}
static DWORD SetFilePointer(HANDLE h,LONG o,void*x,int m){fseek(h,o,SEEK_SET);return o;}
static BOOL ReadFile(HANDLE h,void*b,DWORD n,DWORD*g,void*x){*g=fread(b,1,n,h);return 1;}
static void CloseHandle(HANDLE h){fclose(h);}
typedef struct { DWORD off, len; } Ent;
typedef struct {
    HANDLE fh;
    int w, h;
    DWORD rate, scale;        /* 초당 장면 = rate/scale */
    Ent *vid; int nvid;
    Ent *aud; int naud;
    int arate, ach;
    DWORD abytes;
    unsigned char *fbuf; DWORD fcap;
} Vid;
static Vid V;
static DWORD rd32(const unsigned char *p) { return p[0] | (p[1] << 8) | (p[2] << 16) | ((DWORD)p[3] << 24); }

static int fread_at(HANDLE h, DWORD off, void *buf, DWORD len)
{
    DWORD got = 0;
    if (SetFilePointer(h, (LONG)off, NULL, FILE_BEGIN) == 0xFFFFFFFF) return 0;
    return ReadFile(h, buf, len, &got, NULL) && got == len;
}

static void vid_close(void)
{
    if (V.fh && V.fh != INVALID_HANDLE_VALUE) CloseHandle(V.fh);
    free(V.vid); free(V.aud); free(V.fbuf);
    memset(&V, 0, sizeof(V));
}

/* 우리 AVI (그리고 보통 MJPEG AVI) 열기 */
static int vid_open(const wchar_t *path)
{
    unsigned char hd[12], *buf = NULL;
    DWORD fsize, pos = 12, movi = 0, i;
    int vstream = -1, astream = -1, sidx = 0;
    vid_close();
    V.fh = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (V.fh == INVALID_HANDLE_VALUE) { V.fh = NULL; return 0; }
    fsize = GetFileSize(V.fh, NULL);
    if (!fread_at(V.fh, 0, hd, 12) || memcmp(hd, "RIFF", 4) || memcmp(hd + 8, "AVI ", 4)) return 0;
    while (pos + 8 <= fsize) {
        DWORD sz;
        if (!fread_at(V.fh, pos, hd, 12)) break;
        sz = rd32(hd + 4);
        if (!memcmp(hd, "LIST", 4) && !memcmp(hd + 8, "hdrl", 4) && sz < 65536) {
            DWORD p = 4, q;
            buf = (unsigned char *)malloc(sz);
            if (!buf || !fread_at(V.fh, pos + 8, buf, sz)) { free(buf); return 0; }
            /* strl 들 */
            while (p + 8 <= sz) {
                DWORD csz = rd32(buf + p + 4);
                if (!memcmp(buf + p, "LIST", 4) && !memcmp(buf + p + 8, "strl", 4)) {
                    q = p + 12;
                    while (q + 8 <= p + 8 + csz && q + 8 <= sz) {
                        DWORD ssz = rd32(buf + q + 4);
                        if (!memcmp(buf + q, "strh", 4) && ssz >= 48) {
                            if (!memcmp(buf + q + 8, "vids", 4) && vstream < 0) {
                                vstream = sidx;
                                V.scale = rd32(buf + q + 8 + 20);
                                V.rate = rd32(buf + q + 8 + 24);
                            } else if (!memcmp(buf + q + 8, "auds", 4) && astream < 0) astream = sidx;
                        } else if (!memcmp(buf + q, "strf", 4)) {
                            if (sidx == vstream && ssz >= 12) {
                                V.w = (int)rd32(buf + q + 12);
                                V.h = (int)rd32(buf + q + 16);
                                if (V.h < 0) V.h = -V.h;
                            } else if (sidx == astream && ssz >= 16) {
                                if ((buf[q + 8] | (buf[q + 9] << 8)) == 1 && (buf[q + 22] | (buf[q + 23] << 8)) == 16) {
                                    V.ach = buf[q + 10] | (buf[q + 11] << 8);
                                    V.arate = (int)rd32(buf + q + 12);
                                } else astream = -2;   /* PCM 아니면 소리 없이 */
                            }
                        }
                        q += 8 + ((ssz + 1) & ~1u);
                    }
                    sidx++;
                }
                p += 8 + ((csz + 1) & ~1u);
            }
            free(buf); buf = NULL;
        } else if (!memcmp(hd, "LIST", 4) && !memcmp(hd + 8, "movi", 4)) {
            movi = pos + 8;   /* 'movi' 글자 위치 */
        } else if (!memcmp(hd, "idx1", 4) && sz < 64 * 1024 * 1024) {
            DWORD n = sz / 16, base = 0;
            char vid_id[2], aud_id[2];
            buf = (unsigned char *)malloc(sz);
            if (!buf || !fread_at(V.fh, pos + 8, buf, sz)) { free(buf); return 0; }
            V.vid = (Ent *)malloc(sizeof(Ent) * (n + 1));
            V.aud = (Ent *)malloc(sizeof(Ent) * (n + 1));
            if (!V.vid || !V.aud) { free(buf); return 0; }
            vid_id[0] = (char)('0' + vstream / 10); vid_id[1] = (char)('0' + vstream % 10);
            aud_id[0] = (char)('0' + astream / 10); aud_id[1] = (char)('0' + astream % 10);
            if (n && rd32(buf + 8) < movi) base = movi;   /* 'movi' 기준 상대 위치 */
            for (i = 0; i < n; i++) {
                const unsigned char *e = buf + i * 16;
                DWORD off = rd32(e + 8) + base + 8, len = rd32(e + 12);
                if (vstream >= 0 && e[0] == vid_id[0] && e[1] == vid_id[1] && (e[2] == 'd')) {
                    V.vid[V.nvid].off = off; V.vid[V.nvid].len = len; V.nvid++;
                    if (len > V.fcap) V.fcap = len;
                } else if (astream >= 0 && e[0] == aud_id[0] && e[1] == aud_id[1] && e[2] == 'w') {
                    V.aud[V.naud].off = off; V.aud[V.naud].len = len; V.naud++;
                    V.abytes += len;
                }
            }
            free(buf); buf = NULL;
        }
        pos += 8 + ((sz + 1) & ~1u);
    }
    if (vstream < 0 || V.nvid == 0 || V.w <= 0 || V.h <= 0) return 0;
    if (!V.rate || !V.scale) { V.rate = 10; V.scale = 1; }
    if (astream < 0 || !V.arate) V.naud = 0;
    V.fbuf = (unsigned char *)malloc(V.fcap + 16);
    return V.fbuf != NULL;
}


int main(int c,char**v){wchar_t p[256];mbstowcs(p,v[1],256);int ok=vid_open(p);
printf("ok=%d %dx%d rate=%u/%u nvid=%d naud=%d arate=%d ach=%d abytes=%u fcap=%u\n",ok,V.w,V.h,V.rate,V.scale,V.nvid,V.naud,V.arate,V.ach,V.abytes,V.fcap);
int empty=0;for(int i=0;i<V.nvid;i++)if(!V.vid[i].len)empty++;else{unsigned char b[2];fseek(V.fh,V.vid[i].off,0);fread(b,1,2,V.fh);if(b[0]!=0xFF||b[1]!=0xD8){printf("bad jpeg at %d\n",i);return 1;}}
printf("empty=%d all jpeg SOI ok\n",empty);}
