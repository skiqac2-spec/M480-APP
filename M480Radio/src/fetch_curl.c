/* fetch_curl.c - 리눅스 시험용 HTTP (libcurl) */
#include <curl/curl.h>
#include <stdio.h>
#include "fetch.h"

struct Fetch {
    CURL *c;
    volatile int abort;
    unsigned long bytes;
};

typedef struct { Fetch *f; RBuf *out; int max; int (*cb)(void *, const unsigned char *, int); void *ctx; int over; } Sink;

static size_t on_data(char *p, size_t sz, size_t n, void *u)
{
    Sink *s = (Sink *)u;
    size_t len = sz * n;
    if (s->f->abort) return 0;
    s->f->bytes += (unsigned long)len;
    if (s->cb) return s->cb(s->ctx, (const unsigned char *)p, (int)len) ? len : 0;
    if (s->out->len + (int)len > s->max) { s->over = 1; return 0; }
    rb_add(s->out, p, (int)len);
    return len;
}

static int on_progress(void *u, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
    (void)a; (void)b; (void)c; (void)d;
    return ((Fetch *)u)->abort ? 1 : 0;
}

Fetch *fetch_new(void)
{
    Fetch *f = (Fetch *)calloc(1, sizeof(Fetch));
    static int inited;
    if (!inited) { curl_global_init(CURL_GLOBAL_DEFAULT); inited = 1; }
    f->c = curl_easy_init();
    return f;
}

void fetch_free(Fetch *f) { if (!f) return; curl_easy_cleanup(f->c); free(f); }
void fetch_abort(Fetch *f) { f->abort = 1; }
void fetch_reset(Fetch *f) { f->abort = 0; }
int fetch_aborted(Fetch *f) { return f->abort; }
unsigned long fetch_bytes(Fetch *f) { return f->bytes; }

static int run(Fetch *f, const char *url, Sink *s, char *err, int errlen)
{
    long code = 0;
    CURLcode r;
    if (f->abort) { snprintf(err, errlen, "취소됨"); return 0; }
    curl_easy_reset(f->c);
    curl_easy_setopt(f->c, CURLOPT_URL, url);
    curl_easy_setopt(f->c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(f->c, CURLOPT_USERAGENT, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0 Safari/537.36");
    curl_easy_setopt(f->c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(f->c, CURLOPT_WRITEDATA, s);
    curl_easy_setopt(f->c, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(f->c, CURLOPT_XFERINFOFUNCTION, on_progress);
    curl_easy_setopt(f->c, CURLOPT_XFERINFODATA, f);
    curl_easy_setopt(f->c, CURLOPT_CONNECTTIMEOUT, 15L);
    if (!s->cb) curl_easy_setopt(f->c, CURLOPT_TIMEOUT, 30L);
    r = curl_easy_perform(f->c);
    curl_easy_getinfo(f->c, CURLINFO_RESPONSE_CODE, &code);
    if (r != CURLE_OK && !(s->cb && code)) {
        snprintf(err, errlen, "%s", s->over ? "응답이 너무 큼" : curl_easy_strerror(r));
        return 0;
    }
    return (int)code;
}

int fetch_get(Fetch *f, const char *url, RBuf *out, int maxbytes, char *err, int errlen)
{
    Sink s;
    memset(&s, 0, sizeof s);
    s.f = f; s.out = out; s.max = maxbytes;
    return run(f, url, &s, err, errlen);
}

int fetch_stream(Fetch *f, const char *url, int (*cb)(void *, const unsigned char *, int), void *ctx, char *err, int errlen)
{
    Sink s;
    memset(&s, 0, sizeof s);
    s.f = f; s.cb = cb; s.ctx = ctx;
    return run(f, url, &s, err, errlen);
}
