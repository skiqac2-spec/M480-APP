/* engine.h - 라디오 수신 엔진: 주소 받기 → HLS 조각 받기 → AAC 디코딩 → 출력 형식 변환 → 소리 고리버퍼 */
#ifndef M480R_ENGINE_H
#define M480R_ENGINE_H

#include "chan.h"

enum { EN_IDLE, EN_CONNECT, EN_BUFFER, EN_PLAY, EN_RETRY, EN_ERROR };

typedef struct {
    int outRate, outCh;   /* 출력 형식 */
    int levelPct;         /* 출력 레벨 % */
    int hpfHz;            /* 저음 컷 (0=끔) */
    int prebufMs;         /* 재생 시작 전 모을 양 */
    long maxBw;           /* 고를 음질 상한 (bps) */
} EnCfg;

typedef struct {
    int state;
    char msg[160];        /* 상태/오류 설명 (UTF-8) */
    int bufMs;            /* 쌓여 있는 소리 */
    int srcRate, srcCh, kbps;
    int underruns;        /* 끊김 횟수 */
    int retries;          /* 다시 연결한 횟수 */
    int loadPct;          /* 디코딩에 쓴 CPU (재생 시간 대비 %) */
    unsigned long bytes;  /* 받은 데이터 */
    unsigned long playedMs;
    unsigned long limiterHits;
    unsigned long frames, badFrames;
} EnStatus;

typedef struct Engine Engine;

Engine *en_new(void);
void en_free(Engine *e);
void en_play(Engine *e, const Channel *c, const EnCfg *cfg);
void en_stop(Engine *e);
/* 소리 꺼내기 (소리 스레드). 버퍼링 중이면 0 */
int  en_read(Engine *e, short *out, int frames);
void en_status(Engine *e, EnStatus *st);
int  en_playing(Engine *e);   /* 재생(또는 연결 시도) 중 */

#endif
