/* engine.c - 라디오 수신 엔진
 *
 *  [받기 스레드]  방송사에서 주소 받기 → m3u8 목록 → 조각(.aac/.ts) 받기
 *                → AAC 프레임 꺼내기 → 디코딩 → 22kHz 등으로 변환·레벨/리미터(dsp)
 *                → 고리버퍼
 *  [소리 스레드]  en_read 로 고리버퍼에서 꺼내 waveOut 으로 (main.c)
 *
 *  - 생방송 목록의 끝에서 3조각 앞부터 시작 (바로 소리가 나도록 여유 확보)
 *  - 주소 인증값이 만료되면(403 등) 방송사에서 새 주소를 받아 이어서 재생
 *  - 인터넷이 잠깐 끊기면 쌓아 둔 소리로 버티면서 다시 연결
 */
#include "os.h"
#include "engine.h"
#include "hls.h"
#include "demux.h"
#include "dec.h"
#include "dsp.h"

#define RING_SEC   24
#define START_BACK 3          /* 생방송 끝에서 몇 조각 앞부터 */

struct Engine {
    os_mutex m;
    os_thread th;
    volatile int quit;
    volatile int running;
    Fetch *f;
    Channel ch;
    EnCfg cfg;

    short *ring;
    long cap;                 /* 프레임 */
    long w, r;                /* 누적 프레임 위치 */
    int gate;                 /* 1 = 소리 내보내는 중 */
    int everPlayed;
    EnStatus st;

    Dsp dsp;
    int dspRate, dspCh;
    Dec *dec;
    Demux dmx;
    short tmp[4096];
    unsigned long busyMs, audioMs;
    int goodSince;            /* 마지막 실패 이후 성공한 조각 수 */
};

/* ---------------------------------------------------------------- 상태 */
static void set_state(Engine *e, int state, const char *msg)
{
    os_lock(&e->m);
    e->st.state = state;
    if (msg) { strncpy(e->st.msg, msg, sizeof e->st.msg - 1); e->st.msg[sizeof e->st.msg - 1] = 0; }
    os_unlock(&e->m);
}

static long ring_avail(Engine *e)
{
    long a;
    os_lock(&e->m);
    a = e->w - e->r;
    os_unlock(&e->m);
    return a;
}

/* 고리버퍼에 쓰기 (자리가 날 때까지 기다림) */
static void ring_write(Engine *e, const short *pcm, int frames)
{
    int oc = e->cfg.outCh;
    while (frames > 0 && !e->quit) {
        long room, pos, n, first;
        os_lock(&e->m);
        room = e->cap - (e->w - e->r);
        if (room <= 0) { os_unlock(&e->m); os_sleep(50); continue; }
        n = frames < room ? frames : room;
        pos = e->w % e->cap;
        first = e->cap - pos < n ? e->cap - pos : n;
        memcpy(e->ring + pos * oc, pcm, (size_t)(first * oc) * sizeof(short));
        if (n > first) memcpy(e->ring, pcm + first * oc, (size_t)((n - first) * oc) * sizeof(short));
        e->w += n;
        os_unlock(&e->m);
        pcm += n * oc;
        frames -= (int)n;
    }
}

int en_read(Engine *e, short *out, int frames)
{
    long avail, n, pos, first;
    int oc;
    if (!e || !e->ring) return 0;
    oc = e->cfg.outCh;
    os_lock(&e->m);
    avail = e->w - e->r;
    if (!e->gate) {
        long need = (long)e->cfg.prebufMs * e->cfg.outRate / 1000;
        if (avail < need || avail == 0) { os_unlock(&e->m); return 0; }
        e->gate = 1;
        e->everPlayed = 1;
        e->st.state = EN_PLAY;
        e->st.msg[0] = 0;
    }
    if (avail <= 0) {
        e->gate = 0;
        e->st.underruns++;
        if (e->st.state == EN_PLAY) { e->st.state = EN_BUFFER; strcpy(e->st.msg, "버퍼링 중"); }
        os_unlock(&e->m);
        return 0;
    }
    n = frames < avail ? frames : avail;
    pos = e->r % e->cap;
    first = e->cap - pos < n ? e->cap - pos : n;
    memcpy(out, e->ring + pos * oc, (size_t)(first * oc) * sizeof(short));
    if (n > first) memcpy(out + first * oc, e->ring, (size_t)((n - first) * oc) * sizeof(short));
    e->r += n;
    e->st.playedMs += (unsigned long)(n * 1000 / e->cfg.outRate);
    os_unlock(&e->m);
    return (int)n;
}

/* ---------------------------------------------------------------- 디코딩 */
static void on_frame(void *ctx, const unsigned char *fr, int len)
{
    Engine *e = (Engine *)ctx;
    const short *pcm;
    int rate, ch, ns, used, o;
    unsigned long t0 = os_ms();
    if (e->quit) return;
    ns = dec_frame(e->dec, fr, len, &pcm, &rate, &ch);
    if (ns < 0) { e->st.badFrames++; return; }
    if (ns == 0) return;
    e->st.frames++;
    if (rate != e->dspRate || ch != e->dspCh) {
        DspParams p;
        p.outRate = e->cfg.outRate;
        p.outCh = e->cfg.outCh;
        p.levelPct = e->cfg.levelPct;
        p.hpfHz = e->cfg.hpfHz;
        p.lpfHz = 0;
        dsp_init(&e->dsp, rate, ch, &p);
        e->dspRate = rate;
        e->dspCh = ch;
        os_lock(&e->m);
        e->st.srcRate = rate;
        e->st.srcCh = ch;
        os_unlock(&e->m);
    }
    while (ns > 0 && !e->quit) {
        int maxOut = (int)(sizeof e->tmp / sizeof e->tmp[0]) / e->cfg.outCh;
        o = dsp_process(&e->dsp, pcm, ns, &used, e->tmp, maxOut);
        pcm += used * ch;
        ns -= used;
        e->busyMs += os_ms() - t0;
        if (o > 0) {
            ring_write(e, e->tmp, o);
            e->audioMs += (unsigned long)o * 1000 / (unsigned long)e->cfg.outRate;
        }
        t0 = os_ms();
        if (!used && !o) break;
    }
    e->busyMs += os_ms() - t0;
    if (e->audioMs >= 6000) {
        os_lock(&e->m);
        e->st.loadPct = (int)(e->busyMs * 100 / e->audioMs);
        e->st.limiterHits = e->dsp.clipCount;
        os_unlock(&e->m);
        e->busyMs = e->audioMs = 0;
    }
}

/* ---------------------------------------------------------------- 받기 */
static int wait_ms(Engine *e, int ms)
{
    while (ms > 0 && !e->quit) { int s = ms < 100 ? ms : 100; os_sleep(s); ms -= s; }
    return !e->quit;
}

static int adts_cb(void *ctx, const unsigned char *d, int n)
{
    Engine *e = (Engine *)ctx;
    dmx_feed(&e->dmx, d, n, 0, on_frame, e);
    if (e->st.state == EN_CONNECT) set_state(e, EN_BUFFER, "소리 모으는 중");
    e->goodSince++;
    return !e->quit;
}

enum { RUN_QUIT, RUN_RETRY, RUN_RESOLVE, RUN_FATAL };

static int run_hls(Engine *e, const char *start)
{
    char err[200];
    char *media = (char *)malloc(strlen(start) + 1);
    long nextSeq = -1;
    int depth = 0, plFails = 0, segFails = 0;
    RBuf b;
    HlsList l;
    memset(&b, 0, sizeof b);
    strcpy(media, start);

    for (;;) {
        int st, i, got = 0;
        unsigned long tl;
        if (e->quit) { free(media); rb_free(&b); return RUN_QUIT; }
        rb_clear(&b);
        tl = os_ms();
        st = fetch_get(e->f, media, &b, 512 * 1024, err, sizeof err);
        if (e->quit) { free(media); rb_free(&b); return RUN_QUIT; }
        if (st == 401 || st == 403 || st == 404 || st == 410) {
            /* 인증값 만료 등: 방송사에서 새 주소 받기 */
            free(media); rb_free(&b);
            return RUN_RESOLVE;
        }
        if (st != 200) {
            char m[200];
            if (st) snprintf_(m, sizeof m, "목록 받기 실패 (HTTP %d)", st);
            else snprintf_(m, sizeof m, "인터넷 연결 확인 중… (%s)", err);
            if (++plFails >= 4) { set_state(e, EN_RETRY, m); free(media); rb_free(&b); return RUN_RETRY; }
            if (ring_avail(e) == 0) set_state(e, EN_RETRY, m);
            if (!wait_ms(e, 1000 * plFails)) { free(media); rb_free(&b); return RUN_QUIT; }
            continue;
        }
        plFails = 0;
        if (!hls_parse((const char *)b.p, media, &l)) {
            /* m3u8 가 아니면 그냥 AAC 스트림일 수도 */
            if (b.len > 7 && b.p[0] == 0xFF && (b.p[1] & 0xF6) == 0xF0) {
                dmx_feed(&e->dmx, b.p, b.len, 0, on_frame, e);
            }
            set_state(e, EN_RETRY, "재생 목록을 읽을 수 없음");
            free(media); rb_free(&b);
            return RUN_RESOLVE;
        }
        if (l.master) {
            int k = hls_pick_audio(&l, e->cfg.maxBw);
            char *next = NULL;
            if (l.audioUri) next = url_join(l.audioUri, l.audioUri);
            else if (k >= 0) next = url_join(l.var[k].uri, l.var[k].uri);
            hls_free(&l);
            if (!next || ++depth > 3) { free(next); set_state(e, EN_ERROR, "재생할 수 있는 음질이 없음"); free(media); rb_free(&b); return RUN_FATAL; }
            free(media);
            media = next;
            continue;
        }
        depth = 0;
        if (l.encrypted) {
            hls_free(&l);
            set_state(e, EN_ERROR, "암호화된 방송이라 재생할 수 없음");
            free(media); rb_free(&b);
            return RUN_FATAL;
        }
        if (nextSeq < 0 || nextSeq > l.seq + l.nseg + 30) {
            nextSeq = l.seq + (l.nseg > START_BACK ? l.nseg - START_BACK : 0);
            if (l.endlist) nextSeq = l.seq;
        }
        if (nextSeq < l.seq) { dmx_discont(&e->dmx); nextSeq = l.seq; }   /* 너무 늦어서 놓침 */

        for (i = 0; i < l.nseg && !e->quit; i++) {
            long sq = l.seq + i;
            const HlsSeg *s = &l.seg[i];
            int tries, ok = 0;
            if (sq < nextSeq) continue;
            /* 자리가 날 때까지 기다림: 조각 하나 + 2초 */
            for (;;) {
                long room;
                os_lock(&e->m);
                room = e->cap - (e->w - e->r);
                os_unlock(&e->m);
                if (room >= (long)(s->durMs + 2000) * e->cfg.outRate / 1000 || e->quit) break;
                os_sleep(100);
            }
            for (tries = 0; tries < 2 && !ok && !e->quit; tries++) {
                unsigned long t0 = os_ms();
                rb_clear(&b);
                st = fetch_get(e->f, s->uri, &b, 8 * 1024 * 1024, err, sizeof err);
                if (st == 200 && b.len > 0) {
                    unsigned long dt = os_ms() - t0;
                    if (s->durMs > 0) {
                        os_lock(&e->m);
                        e->st.kbps = (int)((long)b.len * 8 / s->durMs);
                        os_unlock(&e->m);
                    }
                    (void)dt;
                    if (e->st.state == EN_CONNECT || e->st.state == EN_RETRY) set_state(e, EN_BUFFER, "소리 모으는 중");
                    dmx_feed(&e->dmx, b.p, b.len, 1, on_frame, e);
                    if (e->dmx.unsupported && !e->dmx.frames) {
                        hls_free(&l);
                        set_state(e, EN_ERROR, "지원하지 않는 소리 형식");
                        free(media); rb_free(&b);
                        return RUN_FATAL;
                    }
                    ok = 1;
                } else if (st == 401 || st == 403 || st == 410) {
                    hls_free(&l); free(media); rb_free(&b);
                    return RUN_RESOLVE;
                }
            }
            if (e->quit) break;
            if (!ok) {
                dmx_discont(&e->dmx);
                if (++segFails >= 4) {
                    hls_free(&l);
                    set_state(e, EN_RETRY, "조각 받기 실패, 다시 연결");
                    free(media); rb_free(&b);
                    return RUN_RETRY;
                }
            } else {
                segFails = 0;
                e->goodSince++;
            }
            nextSeq = sq + 1;
            got++;
            /* 오래 걸렸으면 목록부터 새로 (생방송에서 조각이 빠지는 것 방지) */
            if (os_ms() - tl > (unsigned long)l.targetMs * 2) break;
        }
        {
            int tgt = l.targetMs, end = l.endlist && nextSeq >= l.seq + l.nseg;
            hls_free(&l);
            if (end) {
                /* 생방송이 아닌 목록(끝 있음): 다 들었으면 처음부터 다시 받지 않고 다시 연결 */
                free(media); rb_free(&b);
                return RUN_RESOLVE;
            }
            if (!got && !wait_ms(e, tgt / 2 < 1000 ? 1000 : tgt / 2)) break;
        }
    }
    free(media);
    rb_free(&b);
    return RUN_QUIT;
}

static int run_once(Engine *e)
{
    char err[200], m[260];
    char *url;
    int r;
    url = chan_resolve(e->f, &e->ch, err, sizeof err);
    if (e->quit) { free(url); return RUN_QUIT; }
    if (!url) {
        snprintf_(m, sizeof m, "%s", err);
        set_state(e, EN_RETRY, m);
        return RUN_RETRY;
    }
    dmx_discont(&e->dmx);
    if (e->ch.kind == CK_ADTS) {
        int st = fetch_stream(e->f, url, adts_cb, e, err, sizeof err);
        free(url);
        if (e->quit) return RUN_QUIT;
        if (st != 200) {
            if (st) snprintf_(m, sizeof m, "방송 서버 응답 %d", st);
            else snprintf_(m, sizeof m, "%s", err);
            set_state(e, EN_RETRY, m);
        }
        return RUN_RETRY;
    }
    r = run_hls(e, url);
    free(url);
    return r;
}

static OS_THREAD_FN(net_thread)
{
    Engine *e = (Engine *)arg;
    int fails = 0;
    while (!e->quit) {
        int r;
        e->goodSince = 0;
        fetch_reset(e->f);
        r = run_once(e);
        if (e->quit || r == RUN_QUIT) break;
        if (r == RUN_FATAL) break;
        os_lock(&e->m);
        e->st.retries++;
        os_unlock(&e->m);
        if (e->goodSince > 0) fails = 0;
        fails++;
        if (fails >= 10 && !e->everPlayed) {
            char m[200];
            os_lock(&e->m);
            snprintf_(m, sizeof m, "%s", e->st.msg[0] ? e->st.msg : "연결할 수 없음");
            os_unlock(&e->m);
            set_state(e, EN_ERROR, m);
            break;
        }
        /* 만료로 새 주소가 필요하면 바로, 그 밖에는 점점 길게 (최대 10초) */
        if (!wait_ms(e, r == RUN_RESOLVE && fails < 3 ? 200 : (fails * 1500 < 10000 ? fails * 1500 : 10000))) break;
        if (e->st.state != EN_PLAY) set_state(e, EN_CONNECT, NULL);
    }
    e->running = 0;
    OS_THREAD_RET;
}

/* ---------------------------------------------------------------- 바깥 */
Engine *en_new(void)
{
    Engine *e = (Engine *)calloc(1, sizeof(Engine));
    if (!e) return NULL;
    os_mutex_init(&e->m);
    e->f = fetch_new();
    e->dec = dec_new();
    if (!e->f || !e->dec) { en_free(e); return NULL; }
    return e;
}

void en_stop(Engine *e)
{
    if (!e) return;
    if (e->th) {
        e->quit = 1;
        fetch_abort(e->f);
        os_thread_join(e->th);
        e->th = 0;
    }
    e->quit = 0;
    e->running = 0;
    os_lock(&e->m);
    e->w = e->r = 0;
    e->gate = 0;
    e->st.state = EN_IDLE;
    e->st.msg[0] = 0;
    os_unlock(&e->m);
}

void en_free(Engine *e)
{
    if (!e) return;
    en_stop(e);
    if (e->f) fetch_free(e->f);
    if (e->dec) dec_free(e->dec);
    free(e->ring);
    os_mutex_free(&e->m);
    free(e);
}

void en_play(Engine *e, const Channel *c, const EnCfg *cfg)
{
    long cap;
    unsigned long bytes;
    en_stop(e);
    e->ch = *c;
    e->cfg = *cfg;
    if (e->cfg.outCh < 1 || e->cfg.outCh > 2) e->cfg.outCh = 2;
    if (e->cfg.outRate < 8000) e->cfg.outRate = 22050;
    if (e->cfg.prebufMs <= 0) e->cfg.prebufMs = 2500;
    if (e->cfg.maxBw <= 0) e->cfg.maxBw = 200000;
    cap = (long)RING_SEC * e->cfg.outRate;
    free(e->ring);
    e->ring = (short *)malloc((size_t)(cap * e->cfg.outCh) * sizeof(short));
    if (!e->ring) { set_state(e, EN_ERROR, "메모리 부족"); return; }
    bytes = e->st.bytes;
    os_lock(&e->m);
    e->cap = cap;
    e->w = e->r = 0;
    e->gate = 0;
    e->everPlayed = 0;
    memset(&e->st, 0, sizeof e->st);
    e->st.bytes = bytes;
    e->st.state = EN_CONNECT;
    strcpy(e->st.msg, "연결 중");
    os_unlock(&e->m);
    e->dspRate = e->dspCh = 0;
    e->busyMs = e->audioMs = 0;
    dmx_reset(&e->dmx);
    dec_flush(e->dec);
    e->quit = 0;
    e->running = 1;
    fetch_reset(e->f);
    e->th = os_thread_start(net_thread, e);
    if (!e->th) { e->running = 0; set_state(e, EN_ERROR, "스레드를 만들 수 없음"); }
}

void en_status(Engine *e, EnStatus *st)
{
    os_lock(&e->m);
    *st = e->st;
    st->bufMs = e->cfg.outRate ? (int)((e->w - e->r) * 1000 / e->cfg.outRate) : 0;
    os_unlock(&e->m);
    st->bytes = fetch_bytes(e->f);
}

int en_playing(Engine *e) { return e && e->running; }
