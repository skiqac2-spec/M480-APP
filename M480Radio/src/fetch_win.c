/* fetch_win.c - 폰용 HTTP: M480Tube 의 BearSSL(TLS 1.2) 네트워크 코드를 그대로 사용.
 * 같은 서버로 이어지는 요청(재생목록 → 조각 → 조각...)은 연결을 재사용(keep-alive)해서
 * 느린 CPU 에서 TLS 악수를 매번 하지 않게 함 */
#include <winsock2.h>
#include "util.h"
#include "net.h"
#include "fetch.h"
#include <stdio.h>

#define UA "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36"

struct Fetch {
    NetCtl ctl;
    HStream *hs;
    volatile int abort;
    unsigned long bytes;
};

Fetch *fetch_new(void)
{
    Fetch *f = (Fetch *)calloc(1, sizeof(Fetch));
    if (!f) return NULL;
    f->ctl.ua = UA;
    f->hs = hs_new(&f->ctl);
    return f;
}

void fetch_free(Fetch *f)
{
    if (!f) return;
    if (f->hs) hs_free(f->hs);
    free(f);
}

void fetch_abort(Fetch *f)
{
    f->abort = 1;
    net_cancel(&f->ctl);
}

void fetch_reset(Fetch *f)
{
    if (!f->abort) return;
    f->abort = 0;
    /* 끊긴 연결은 버리고 새로 */
    if (f->hs) hs_free(f->hs);
    f->ctl.abort = 0;
    f->ctl.sock = 0;
    f->hs = hs_new(&f->ctl);
}

int fetch_aborted(Fetch *f) { return f->abort; }
unsigned long fetch_bytes(Fetch *f) { return f->bytes; }

static void set_err(char *err, int errlen, const char *s)
{
    if (!err || errlen <= 0) return;
    strncpy(err, s && *s ? s : "연결 실패", (size_t)errlen - 1);
    err[errlen - 1] = 0;
}

int fetch_get(Fetch *f, const char *url, RBuf *out, int maxbytes, char *err, int errlen)
{
    unsigned char tmp[4096];
    int st, n;
    if (f->abort || !f->hs) { set_err(err, errlen, "취소됨"); return 0; }
    st = hs_get(f->hs, url, 0, -1);
    if (!st) { set_err(err, errlen, hs_err(f->hs)); return 0; }
    for (;;) {
        n = hs_read(f->hs, tmp, sizeof tmp);
        if (n == 0) break;
        if (n < 0 || f->abort) { set_err(err, errlen, f->abort ? "취소됨" : "받는 중 끊김"); return 0; }
        f->bytes += (unsigned long)n;
        if (out->len + n > maxbytes) { set_err(err, errlen, "응답이 너무 큼"); return 0; }
        if (!rb_add(out, tmp, n)) { set_err(err, errlen, "메모리 부족"); return 0; }
    }
    return st;
}

int fetch_stream(Fetch *f, const char *url, int (*cb)(void *, const unsigned char *, int), void *ctx, char *err, int errlen)
{
    unsigned char tmp[4096];
    int st, n;
    if (f->abort || !f->hs) { set_err(err, errlen, "취소됨"); return 0; }
    st = hs_get(f->hs, url, 0, -1);
    if (!st) { set_err(err, errlen, hs_err(f->hs)); return 0; }
    if (st < 200 || st >= 300) return st;
    for (;;) {
        n = hs_read(f->hs, tmp, sizeof tmp);
        if (n <= 0 || f->abort) break;
        f->bytes += (unsigned long)n;
        if (!cb(ctx, tmp, n)) break;
    }
    /* 끝없는 스트림은 다시 쓸 수 없으므로 연결을 버림 */
    hs_free(f->hs);
    f->hs = hs_new(&f->ctl);
    return st;
}
