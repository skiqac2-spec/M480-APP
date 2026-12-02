/* hls.h - HLS(m3u8) 재생목록 읽기 */
#ifndef M480R_HLS_H
#define M480R_HLS_H

#define HLS_MAXVAR 16
#define HLS_MAXSEG 96

typedef struct {
    char *uri;        /* 절대 주소 */
    long bw;          /* BANDWIDTH */
    int video;        /* CODECS 에 영상(avc1/hvc1) 포함 */
    int width, height;
} HlsVar;

typedef struct {
    char *uri;        /* 절대 주소 */
    int durMs;
} HlsSeg;

typedef struct {
    int master;               /* 1 = 화질 목록(마스터), 0 = 조각 목록 */
    int nvar;
    HlsVar var[HLS_MAXVAR];
    char *audioUri;           /* EXT-X-MEDIA TYPE=AUDIO 의 별도 소리 목록 (없으면 NULL) */
    long seq;                 /* EXT-X-MEDIA-SEQUENCE */
    int nseg;
    HlsSeg seg[HLS_MAXSEG];
    int targetMs;
    int endlist;
    int encrypted;            /* EXT-X-KEY (암호화) - 지원 안 함 */
} HlsList;

/* text 는 NUL 로 끝나야 함. base 는 상대 주소를 풀 때 쓰는 이 목록의 주소 */
int  hls_parse(const char *text, const char *base, HlsList *out);
void hls_free(HlsList *l);
/* 소리만 들을 때 고를 화질: 영상 없는 것 우선, 그중 maxbw 이하에서 가장 좋은 것 */
int  hls_pick_audio(const HlsList *l, long maxbw);
/* 영상 볼 때 고를 화질: maxh 이하 높이 중 가장 좋은 것 (없으면 가장 낮은 것) */
int  hls_pick_video(const HlsList *l, int maxh, long maxbw);

/* 주소 합치기 (malloc) */
char *url_join(const char *base, const char *ref);

#endif
