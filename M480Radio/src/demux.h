/* demux.h - HLS 조각(MPEG-TS / ADTS AAC / ID3)에서 AAC 프레임 꺼내기 */
#ifndef M480R_DEMUX_H
#define M480R_DEMUX_H

typedef void (*DmxFrameCb)(void *ctx, const unsigned char *frame, int len);

typedef struct {
    unsigned char acc[16384];   /* ADTS 바이트 모음 (조각 경계를 넘어 이어짐) */
    int alen;
    long skip;                  /* 건너뛸 바이트 (ID3 태그) */
    int pmtPid, aPid, aType;    /* TS: PMT PID, 소리 PID, 소리 스트림 형식 */
    unsigned char pes[64];      /* PES 머리말 모으기 */
    int pesLen, pesNeed, inPes;
    int unsupported;            /* 지원 안 하는 소리 형식 (LATM 등) */
    unsigned long frames, junk;
} Demux;

void dmx_reset(Demux *d);
/* segment=1: HLS 조각 하나 전체 (TS 인지 자동 판단), 0: 끝없는 ADTS 스트림의 일부 */
void dmx_feed(Demux *d, const unsigned char *p, int n, int segment, DmxFrameCb cb, void *ctx);
/* 조각 사이 끊김(다른 조각으로 건너뜀) - 반쯤 남은 프레임 버림 */
void dmx_discont(Demux *d);

#endif
