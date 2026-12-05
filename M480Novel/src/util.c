/* 공용 유틸: 글자 변환, 텍스트 파일, 문자열, 오류 알림 */
#include "nv.h"
#include <stdlib.h>
#include <stdarg.h>

int plat_mb2w(const u8 *s, int n, wchar_t *out, int max);   /* CP949 -> wchar (플랫폼) */

int u8_to_w(const u8 *s, int n, wchar_t *out, int outmax)
{
    int i = 0, o = 0;
    while (i < n && o < outmax - 1) {
        u32 c = s[i];
        if (c < 0x80) { i++; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < n) { c = ((c & 31) << 6) | (s[i + 1] & 63); i += 2; }
        else if ((c & 0xF0) == 0xE0 && i + 2 < n) { c = ((c & 15) << 12) | ((s[i + 1] & 63) << 6) | (s[i + 2] & 63); i += 3; }
        else if ((c & 0xF8) == 0xF0 && i + 3 < n) { c = 0xFFFD; i += 4; }
        else { c = 0xFFFD; i++; }
        out[o++] = (wchar_t)c;
    }
    out[o] = 0;
    return o;
}

static int valid_utf8(const u8 *s, int n)
{
    int i = 0;
    while (i < n) {
        u8 c = s[i];
        int k;
        if (c < 0x80) { i++; continue; }
        if ((c & 0xE0) == 0xC0) k = 1; else if ((c & 0xF0) == 0xE0) k = 2; else if ((c & 0xF8) == 0xF0) k = 3; else return 0;
        while (k--) { i++; if (i >= n || (s[i] & 0xC0) != 0x80) return 0; }
        i++;
    }
    return 1;
}

wchar_t *load_text(const wchar_t *path, int *len)
{
    void *f = plat_fopen(path);
    long n;
    u8 *raw;
    wchar_t *w;
    int o;
    if (!f) return NULL;
    n = plat_fsize(f);
    if (n < 0) n = 0;
    raw = (u8 *)malloc(n + 4);
    if (!raw) { plat_fclose(f); return NULL; }
    n = plat_fread(f, raw, (int)n);
    plat_fclose(f);
    raw[n] = raw[n + 1] = 0;
    w = (wchar_t *)malloc((n + 2) * sizeof(wchar_t));
    if (!w) { free(raw); return NULL; }
    if (n >= 2 && raw[0] == 0xFF && raw[1] == 0xFE) {               /* UTF-16LE (메모장 '유니코드') */
        long i;
        o = 0;
        for (i = 2; i + 1 < n; i += 2) w[o++] = (wchar_t)(raw[i] | (raw[i + 1] << 8));
        w[o] = 0;
    } else if (n >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF) {
        o = u8_to_w(raw + 3, (int)n - 3, w, (int)n + 2);
    } else if (valid_utf8(raw, (int)n)) {
        o = u8_to_w(raw, (int)n, w, (int)n + 2);
    } else {                                                        /* 한글 윈도우 ANSI (CP949) */
        o = plat_mb2w(raw, (int)n, w, (int)n + 2);
    }
    free(raw);
    if (len) *len = o;
    return w;
}

int w_eq(const wchar_t *a, const wchar_t *b) { return wcscmp(a, b) == 0; }
int w_ieq(const wchar_t *a, const wchar_t *b)
{
    for (; *a && *b; a++, b++) {
        wchar_t x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
    }
    return *a == *b;
}
void w_cpy(wchar_t *d, const wchar_t *s, int max)
{
    int i = 0;
    if (!s) s = L"";
    while (s[i] && i < max - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}
void w_cat(wchar_t *d, const wchar_t *s, int max)
{
    int n = (int)wcslen(d);
    w_cpy(d + n, s, max - n);
}
static int isspc(wchar_t c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == 0x3000 || c == 0xFEFF; }
wchar_t *w_trim(wchar_t *s)
{
    int n;
    while (*s && isspc(*s)) s++;
    n = (int)wcslen(s);
    while (n > 0 && isspc(s[n - 1])) s[--n] = 0;
    return s;
}
int w_atoi(const wchar_t *s)
{
    int v = 0, neg = 0;
    while (*s == ' ') s++;
    if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return neg ? -v : v;
}
int w_starts(const wchar_t *s, const wchar_t *p)
{
    while (*p) if (*s++ != *p++) return 0;
    return 1;
}
int w_split(wchar_t *s, wchar_t sep, wchar_t **out, int max)
{
    int n = 0;
    wchar_t *p = s;
    if (!*w_trim(s)) return 0;
    while (n < max) {
        wchar_t *e = p;
        while (*e && *e != sep) e++;
        if (*e) { *e = 0; out[n++] = w_trim(p); p = e + 1; }
        else { out[n++] = w_trim(p); break; }
    }
    return n;
}

static void w_vfmt(wchar_t *out, int max, const wchar_t *fmt, va_list ap)
{
    int o = 0;
    while (*fmt && o < max - 1) {
        if (*fmt != '%') { out[o++] = *fmt++; continue; }
        fmt++;
        if (*fmt == 'd') {
            wchar_t t[16];
            int v = va_arg(ap, int), k = 0, neg = v < 0;
            unsigned u = neg ? (unsigned)(-v) : (unsigned)v;
            do { t[k++] = (wchar_t)('0' + u % 10); u /= 10; } while (u);
            if (neg && o < max - 1) out[o++] = '-';
            while (k && o < max - 1) out[o++] = t[--k];
        } else if (*fmt == 's') {
            const wchar_t *s = va_arg(ap, const wchar_t *);
            if (!s) s = L"";
            while (*s && o < max - 1) out[o++] = *s++;
        } else if (*fmt == 'c') {
            out[o++] = (wchar_t)va_arg(ap, int);
        } else if (*fmt == '%') out[o++] = '%';
        if (*fmt) fmt++;
    }
    out[o] = 0;
}
void w_fmt(wchar_t *out, int max, const wchar_t *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    w_vfmt(out, max, fmt, ap);
    va_end(ap);
}

static u32 rs = 12345;
int rnd(int n)
{
    rs = rs * 1103515245u + 12345u;
    if (n <= 0) return 0;
    return (int)((rs >> 8) % (u32)n);
}
void rnd_seed(unsigned s) { rs = s ? s : 1; }

wchar_t err_msg[256];
int err_show;
void err_add(const wchar_t *fmt, ...)
{
    wchar_t m[256], p[300];
    char u[800];
    int i, o = 0;
    void *f;
    va_list ap;
    va_start(ap, fmt);
    w_vfmt(m, 256, fmt, ap);
    va_end(ap);
    w_cpy(err_msg, m, 256);
    err_show = 60;
    /* error.txt (UTF-8) */
    for (i = 0; m[i] && o < 790; i++) {
        u32 c = m[i];
        if (c < 0x80) u[o++] = (char)c;
        else if (c < 0x800) { u[o++] = (char)(0xC0 | (c >> 6)); u[o++] = (char)(0x80 | (c & 63)); }
        else { u[o++] = (char)(0xE0 | (c >> 12)); u[o++] = (char)(0x80 | ((c >> 6) & 63)); u[o++] = (char)(0x80 | (c & 63)); }
    }
    u[o++] = '\r'; u[o++] = '\n';
    w_cpy(p, game_dir[0] ? game_dir : L"", 260);
    w_cat(p, L"error.txt", 300);
    f = plat_fopen(p);
    {
        long sz = 0;
        if (f) { sz = plat_fsize(f); plat_fclose(f); }
        if (sz > 20000) plat_delete(p);
    }
    /* 덧붙이기: 기존 내용 읽고 다시 씀 (CE 에는 append 모드가 따로 없음) */
    {
        void *r = plat_fopen(p);
        char *old = NULL;
        long on = 0;
        if (r) {
            on = plat_fsize(r);
            old = (char *)malloc(on + 1);
            if (old) on = plat_fread(r, old, (int)on); else on = 0;
            plat_fclose(r);
        }
        f = plat_fcreate(p);
        if (f) {
            if (old && on > 0) plat_fwrite(f, old, (int)on);
            plat_fwrite(f, u, o);
            plat_fclose(f);
        }
        free(old);
    }
    u[o - 2] = 0;
    plat_log(u);
}

wchar_t game_dir[260];
static void path_in(wchar_t *out, const wchar_t *base, const wchar_t *sub, const wchar_t *name, const wchar_t *ext)
{
    w_cpy(out, base, 260);
    if (sub && *sub) { w_cat(out, sub, 260); w_cat(out, L"\\", 260); }
    w_cat(out, name, 260);
    if (ext) w_cat(out, ext, 260);
}
/* 게임 폴더에 없는 그림·소리는 games\_공통\ 에서 찾는다 (시리즈끼리 리소스 같이 쓰기) */
void path_of(wchar_t *out, const wchar_t *sub, const wchar_t *name, const wchar_t *ext)
{
    static const wchar_t *shared[] = { L"sprite", L"bg", L"bgm", L"se", L"chara", L"voice", L"enemy", L"ui", NULL };
    wchar_t com[260], top[48];
    u32 sz, mt;
    int i, n;
    path_in(out, game_dir, sub, name, ext);
    if (!sub || !*sub) return;
    for (i = 0; sub[i] && sub[i] != '\\' && i < 47; i++) top[i] = sub[i];
    top[i] = 0;
    for (i = 0; shared[i] && !w_eq(top, shared[i]); i++);
    if (!shared[i] || plat_fstat(out, &sz, &mt)) return;
    /* game_dir = ...\games\이름\  ->  ...\games\_공통\ */
    w_cpy(com, game_dir, 260);
    n = (int)wcslen(com);
    if (n && com[n - 1] == '\\') com[--n] = 0;
    while (n > 0 && com[n - 1] != '\\') n--;
    if (n <= 0) return;
    com[n] = 0; w_cat(com, L"_공통\\", 260);
    { wchar_t alt[260]; path_in(alt, com, sub, name, ext); if (plat_fstat(alt, &sz, &mt)) w_cpy(out, alt, 260); }
}
/* name 에 확장자가 없으면 흔한 확장자를 차례로 찾아본다 */
int find_media(wchar_t *out, const wchar_t *sub, const wchar_t *name, int sound)
{
    static const wchar_t *imgx[] = { L".png", L".PNG", L".jpg", L".JPG", L".jpeg", L".bmp", L".BMP", L"" };
    static const wchar_t *sndx[] = { L".wav", L".WAV", L"" };
    const wchar_t **x = sound ? sndx : imgx;
    u32 sz, mt;
    for (; ; x++) {
        path_of(out, sub, name, *x);
        if (plat_fstat(out, &sz, &mt)) return 1;
        if (!**x) break;
    }
    return 0;
}

/* "루미은(는)" -> "루미는", "세나을(를)" -> "세나를" 처럼 받침에 맞는 조사 고르기 */
void josa_fix(wchar_t *s)
{
    static const wchar_t *pat[][3] = {
        { L"은(는)", L"은", L"는" }, { L"이(가)", L"이", L"가" }, { L"을(를)", L"을", L"를" },
        { L"과(와)", L"과", L"와" }, { L"와(과)", L"과", L"와" }, { L"아(야)", L"아", L"야" },
        { L"(으)로", L"으로", L"로" }, { L"(이)여", L"이여", L"여" }, { L"(이)다", L"이다", L"다" } };
    int i, k;
    for (i = 1; s[i]; i++) {
        for (k = 0; k < 9; k++) {
            const wchar_t *p = pat[k][0];
            int n = (int)wcslen(p), j;
            wchar_t c = s[i - 1];
            int bat, rieul;
            const wchar_t *r;
            if (wcsncmp(s + i, p, n)) continue;
            if (c == ' ' || c == ')') { j = i - 2; while (j >= 0 && (s[j] == ' ')) j--; if (j >= 0) c = s[j]; }
            if (c >= 0xAC00 && c <= 0xD7A3) { bat = (c - 0xAC00) % 28; rieul = bat == 8; }
            else if (c >= '0' && c <= '9') { bat = !(c == '2' || c == '4' || c == '5' || c == '9'); rieul = c == '1' || c == '7' || c == '8'; }
            else { bat = 0; rieul = 0; }
            r = bat ? pat[k][1] : pat[k][2];
            if (k == 6 && rieul) r = L"로";          /* ㄹ 받침 + 로 */
            {
                int rn = (int)wcslen(r);
                memmove(s + i + rn, s + i + n, (wcslen(s + i + n) + 1) * sizeof(wchar_t));
                memcpy(s + i, r, rn * sizeof(wchar_t));
            }
            break;
        }
    }
}
