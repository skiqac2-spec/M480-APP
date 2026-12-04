/* 소리: WAV 배경음(파일에서 흘려 읽기, 반복) + 효과음 4채널, 22kHz 모노 출력 */
#include "nv.h"
#include <stdlib.h>

typedef struct { int rate, ch, bits; long off, len, loop; } WavInfo;   /* loop = 되풀이 시작 (data 안 바이트) */

static int wav_parse(void *f, WavInfo *wi)
{
    u8 h[12], ck[8];
    long pos = 12, fs = plat_fsize(f);
    int gotfmt = 0;
    long loopf = 0;
    wi->loop = 0;
    if (plat_fread(f, h, 12) != 12 || memcmp(h, "RIFF", 4) || memcmp(h + 8, "WAVE", 4)) return 0;
    while (pos + 8 <= fs) {
        u32 sz;
        plat_fseek(f, pos);
        if (plat_fread(f, ck, 8) != 8) return 0;
        sz = ck[4] | (ck[5] << 8) | (ck[6] << 16) | ((u32)ck[7] << 24);
        if (!memcmp(ck, "fmt ", 4)) {
            u8 fm[16];
            if (plat_fread(f, fm, 16) != 16) return 0;
            if ((fm[0] | (fm[1] << 8)) != 1) return 0;        /* PCM 만 */
            wi->ch = fm[2] | (fm[3] << 8);
            wi->rate = fm[4] | (fm[5] << 8) | (fm[6] << 16) | (fm[7] << 24);
            wi->bits = fm[14] | (fm[15] << 8);
            gotfmt = 1;
        } else if (!memcmp(ck, "smpl", 4) && sz >= 36 + 24) {
            /* 'smpl' 청크: 첫 번째 루프의 시작 위치(프레임) -> 곡이 끝나면 여기로 돌아감 (인트로 + 반복 구간) */
            u8 sm[60];
            if (plat_fread(f, sm, 60) == 60 && (sm[28] | (sm[29] << 8)) >= 1)
                loopf = sm[44] | (sm[45] << 8) | (sm[46] << 16) | ((long)sm[47] << 24);
        } else if (!memcmp(ck, "data", 4)) {
            wi->off = pos + 8;
            wi->len = (long)sz;
            if (wi->off + wi->len > fs) wi->len = fs - wi->off;
            if (gotfmt && loopf > 0) {
                wi->loop = loopf * wi->ch * (wi->bits / 8);
                if (wi->loop >= wi->len) wi->loop = 0;
            }
            return gotfmt && (wi->bits == 8 || wi->bits == 16) && wi->ch >= 1 && wi->ch <= 2 && wi->rate >= 4000 && wi->rate <= 96000;
        }
        pos += 8 + sz + (sz & 1);
    }
    return 0;
}
/* 원본 프레임들을 모노 16비트로 */
static void to_mono(const u8 *raw, int frames, const WavInfo *wi, short *out)
{
    int i;
    for (i = 0; i < frames; i++) {
        int v;
        if (wi->bits == 16) {
            const short *p = (const short *)(raw + i * 2 * wi->ch);
            v = wi->ch == 2 ? (p[0] + p[1]) >> 1 : p[0];
        } else {
            const u8 *p = raw + i * wi->ch;
            v = wi->ch == 2 ? ((p[0] + p[1]) - 256) << 7 : (p[0] - 128) << 8;
        }
        out[i] = (short)v;
    }
}

/* ---------- 배경음 ---------- */
static void *bf;
static WavInfo bw;
static long bpos;                 /* data 안의 바이트 위치 */
static u32 bfrac, bstep;
static short bprev;
static wchar_t bpath[260];
static int vol_bgm = 7 * 7 * 256 / 100, vol_se = 8 * 8 * 256 / 100;
#define BSRC 4200
static short bsrc[BSRC + 2];
static u8 braw[BSRC * 4];

static int bgm_read(short *dst, int frames)
{
    int fsz = bw.ch * bw.bits / 8, got = 0;
    while (got < frames) {
        int want = frames - got, n;
        long left = (bw.len - bpos) / fsz;
        if (left <= 0) { bpos = bw.loop; plat_fseek(bf, bw.off + bw.loop); left = (bw.len - bw.loop) / fsz; if (left <= 0) return 0; }
        if (want > left) want = (int)left;
        n = plat_fread(bf, braw, want * fsz) / fsz;
        if (n <= 0) { bpos = bw.len; continue; }
        to_mono(braw, n, &bw, dst + got);
        got += n;
        bpos += (long)n * fsz;
    }
    return got;
}

void snd_bgm(const wchar_t *path)
{
    void *f = NULL;
    WavInfo wi;
    if (path && bf && w_eq(path, bpath)) return;
    if (path) {
        f = plat_fopen(path);
        if (f && !wav_parse(f, &wi)) { plat_fclose(f); f = NULL; err_add(L"WAV 형식 아님(PCM만 가능): %s", path); }
    }
    plat_audio_lock();
    if (bf) plat_fclose(bf);
    bf = f;
    bpath[0] = 0;
    if (f) {
        bw = wi; bpos = 0; bfrac = 0; bprev = 0;
        bstep = (u32)(((long long)wi.rate << 16) / SND_RATE);
        plat_fseek(f, wi.off);
        w_cpy(bpath, path, 260);
    }
    plat_audio_unlock();
}

/* ---------- 효과음 ---------- */
typedef struct { wchar_t path[260]; short *d; int n; u32 used; } SeBuf;
#define NSEB 16
static SeBuf seb[NSEB];
static u32 se_clock;
typedef struct { const short *d; int n, pos; } Voice;
static Voice vc[4];
static int vnext;

/* WAV 파일 전체를 22kHz 모노로 읽기 (효과음·음성 공용). *outn = 프레임 수 */
static short *wav_load_mono(const wchar_t *path, int *outn, long maxlen)
{
    void *f;
    WavInfo wi;
    u8 *raw;
    short *mono;
    int frames, on, i;
    f = plat_fopen(path);
    if (!f) return NULL;
    if (!wav_parse(f, &wi) || wi.len > maxlen) { plat_fclose(f); err_add(L"WAV 형식 오류: %s", path); return NULL; }
    raw = (u8 *)malloc(wi.len + 4);
    if (!raw) { plat_fclose(f); return NULL; }
    plat_fseek(f, wi.off);
    wi.len = plat_fread(f, raw, (int)wi.len);
    plat_fclose(f);
    frames = (int)(wi.len / (wi.ch * wi.bits / 8));
    mono = (short *)malloc((frames + 1) * 2);
    if (!mono) { free(raw); return NULL; }
    to_mono(raw, frames, &wi, mono);
    free(raw);
    on = (int)((long long)frames * SND_RATE / wi.rate);
    if (wi.rate != SND_RATE && on > 0) {
        short *o = (short *)malloc(on * 2);
        if (o) {
            u32 st = (u32)(((long long)wi.rate << 16) / SND_RATE), p = 0;
            for (i = 0; i < on; i++, p += st) {
                int k = (int)(p >> 16), fr = (int)(p & 0xFFFF);
                int x = mono[k < frames ? k : frames - 1], y = mono[k + 1 < frames ? k + 1 : frames - 1];
                o[i] = (short)(x + (((y - x) * fr) >> 16));
            }
            free(mono); mono = o; frames = on;
        }
    }
    *outn = frames;
    return mono;
}

/* ---------- 음성 (대사 목소리): 한 번에 하나, 새 대사가 나오면 이전 음성은 멈춤 ---------- */
static short *vo_d;
static int vo_n, vo_pos;
static int vol_voice = 9 * 9 * 256 / 100;
void snd_voice(const wchar_t *path)
{
    short *d = NULL;
    int n = 0;
    if (path && vol_voice) d = wav_load_mono(path, &n, 12 * 1024 * 1024);
    plat_audio_lock();
    free(vo_d);
    vo_d = d; vo_n = n; vo_pos = 0;
    plat_audio_unlock();
}
void snd_voice_stop(void) { snd_voice(NULL); }
int snd_voice_playing(void) { return vo_d && vo_pos < vo_n; }
void snd_setvoice(int v) { vol_voice = v * v * 256 / 100; if (!v) snd_voice(NULL); }

static SeBuf *se_load(const wchar_t *path)
{
    int i, best = 0;
    void *f;
    WavInfo wi;
    u8 *raw;
    short *mono;
    int frames, outn;
    se_clock++;
    for (i = 0; i < NSEB; i++) if (seb[i].d && w_eq(seb[i].path, path)) { seb[i].used = se_clock; return &seb[i]; }
    for (i = 0; i < NSEB; i++) { if (!seb[i].d) { best = i; break; } if (seb[i].used < seb[best].used) best = i; }
    f = plat_fopen(path);
    if (!f) return NULL;
    if (!wav_parse(f, &wi) || wi.len > 4 * 1024 * 1024) { plat_fclose(f); err_add(L"효과음 WAV 형식 오류: %s", path); return NULL; }
    raw = (u8 *)malloc(wi.len + 4);
    if (!raw) { plat_fclose(f); return NULL; }
    plat_fseek(f, wi.off);
    wi.len = plat_fread(f, raw, (int)wi.len);
    plat_fclose(f);
    frames = (int)(wi.len / (wi.ch * wi.bits / 8));
    mono = (short *)malloc((frames + 1) * 2);
    if (!mono) { free(raw); return NULL; }
    to_mono(raw, frames, &wi, mono);
    free(raw);
    outn = (int)((long long)frames * SND_RATE / wi.rate);
    if (wi.rate != SND_RATE && outn > 0) {
        short *o = (short *)malloc(outn * 2);
        if (o) {
            u32 st = (u32)(((long long)wi.rate << 16) / SND_RATE), p = 0;
            for (i = 0; i < outn; i++, p += st) {
                int k = (int)(p >> 16), fr = (int)(p & 0xFFFF);
                int a = mono[k < frames ? k : frames - 1], b = mono[k + 1 < frames ? k + 1 : frames - 1];
                o[i] = (short)(a + (((b - a) * fr) >> 16));
            }
            free(mono); mono = o; frames = outn;
        }
    }
    plat_audio_lock();
    for (i = 0; i < 4; i++) if (vc[i].d == seb[best].d) vc[i].d = NULL;
    free(seb[best].d);
    seb[best].d = mono; seb[best].n = frames; seb[best].used = se_clock;
    w_cpy(seb[best].path, path, 260);
    plat_audio_unlock();
    return &seb[best];
}
void snd_se(const wchar_t *path)
{
    SeBuf *b;
    if (!path || !vol_se) return;
    b = se_load(path);
    if (!b) return;
    plat_audio_lock();
    vc[vnext].d = b->d; vc[vnext].n = b->n; vc[vnext].pos = 0;
    vnext = (vnext + 1) & 3;
    plat_audio_unlock();
}
void snd_setvol(int bg, int se)
{
    vol_bgm = bg * bg * 256 / 100;
    vol_se = se * se * 256 / 100;
}
void snd_stop_all(void)
{
    int i;
    snd_bgm(NULL);
    snd_voice(NULL);
    plat_audio_lock();
    for (i = 0; i < 4; i++) vc[i].d = NULL;
    plat_audio_unlock();
}

void audio_init(void) {}

static int mixb[1100];
void audio_mix(short *out, int n)
{
    int i, k;
    while (n > 0) {
        int m = n > 900 ? 900 : n;
        for (i = 0; i < m; i++) mixb[i] = 0;
        if (bf && vol_bgm) {
            u32 end = bfrac + (u32)m * bstep;
            int cnt = (int)(end >> 16);
            if (cnt > BSRC) cnt = BSRC;
            bsrc[0] = bprev;
            if (cnt > 0) {
                int got = bgm_read(bsrc + 1, cnt);
                for (i = got; i < cnt; i++) bsrc[1 + i] = 0;
            }
            for (i = 0; i < m; i++) {
                u32 p = bfrac + (u32)i * bstep;
                int idx = (int)(p >> 16), fr = (int)(p & 0xFFFF);
                int a, b;
                if (idx > cnt) idx = cnt;
                a = bsrc[idx]; b = bsrc[idx + 1 <= cnt ? idx + 1 : cnt];
                mixb[i] += ((a + (((b - a) * fr) >> 16)) * vol_bgm) >> 8;
            }
            bprev = bsrc[cnt];
            bfrac = end & 0xFFFF;
        }
        for (k = 0; k < 4; k++) {
            Voice *v = &vc[k];
            if (!v->d) continue;
            for (i = 0; i < m && v->pos < v->n; i++) mixb[i] += (v->d[v->pos++] * vol_se) >> 8;
            if (v->pos >= v->n) v->d = NULL;
        }
        if (vo_d && vo_pos < vo_n) {
            for (i = 0; i < m && vo_pos < vo_n; i++) mixb[i] += (vo_d[vo_pos++] * vol_voice) >> 8;
        }
        for (i = 0; i < m; i++) {
            int s = mixb[i];
            out[i] = (short)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        out += m; n -= m;
    }
}
