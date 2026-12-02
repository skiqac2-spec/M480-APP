/* fetch.h - HTTP(S) 받기 (폰: M480Web/M480Tube 네트워크 코드, 리눅스 시험: libcurl) */
#ifndef M480R_FETCH_H
#define M480R_FETCH_H

#include "os.h"

typedef struct Fetch Fetch;

Fetch *fetch_new(void);
void   fetch_free(Fetch *f);
/* 다른 스레드에서 호출: 지금 받는 중인 요청을 끊음. fetch_reset 전까지 모든 요청 실패 */
void   fetch_abort(Fetch *f);
void   fetch_reset(Fetch *f);
int    fetch_aborted(Fetch *f);

/* GET. 응답 본문을 out 에 덧붙임 (maxbytes 넘으면 실패).
 * 반환: HTTP 상태 코드, 0 = 네트워크 실패 (err 에 이유).
 * final_url 이 있으면 리디렉션 후 최종 주소를 넣음 (호출자가 free) */
int    fetch_get(Fetch *f, const char *url, RBuf *out, int maxbytes, char *err, int errlen);

/* 끝없는 스트림(아이스캐스트 등)용: 받는 대로 cb 호출. cb 가 0 을 돌려주면 멈춤.
 * 반환: HTTP 상태 코드 (0 = 실패) */
int    fetch_stream(Fetch *f, const char *url, int (*cb)(void *ctx, const unsigned char *d, int n),
                    void *ctx, char *err, int errlen);

/* 지금까지 받은 바이트 수 (데이터 사용량 표시용) */
unsigned long fetch_bytes(Fetch *f);

#endif
