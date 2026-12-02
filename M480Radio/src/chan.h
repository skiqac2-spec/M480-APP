/* chan.h - 채널 목록과 방송사별 주소 알아내기 */
#ifndef M480R_CHAN_H
#define M480R_CHAN_H

#include "fetch.h"

enum { CK_M3U8, CK_KBS, CK_MBC, CK_SBS, CK_ADTS };
enum { CT_RADIO, CT_TV };

typedef struct {
    char group[24];    /* 방송사 (UTF-8) */
    char name[64];     /* 채널 이름 */
    char sub[64];      /* 부제 (장르 등) */
    int kind;          /* CK_* */
    int type;          /* CT_RADIO / CT_TV */
    char arg[600];     /* 종류별 값 (주소, 채널 코드 등) */
} Channel;

#define MAX_CHAN 160

typedef struct {
    int ver;
    int n;
    Channel ch[MAX_CHAN];
} ChanList;

/* 텍스트(UTF-8) 목록 읽기. 형식: 그룹|이름|부제|종류|값  (# 주석, "#ver N" 판 번호) */
int  chan_parse(const char *text, ChanList *out);
/* 내장 기본 목록 */
const char *chan_builtin(void);

/* 채널의 실제 재생 주소(m3u8 또는 스트림)를 알아냄. 성공하면 malloc 된 주소 */
char *chan_resolve(Fetch *f, const Channel *c, char *err, int errlen);

#endif
