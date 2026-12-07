/* 그래픽: 이미지 읽기(PNG/JPG/BMP) + 화면 크기 자동 맞춤 + 캐시, 그리기 도구 */
#include "nv.h"
#include <stdlib.h>

#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

int GW = 320, GH = 320;
u16 *FB;
u16 ui_win, ui_frame = 0xFFFF, ui_text = 0xFFFF, ui_name, ui_hi;
int ui_win_alpha = 200;

/* ---------------- 픽셀 섞기 ---------------- */
static u16 bl(u16 dst, u16 src, u32 a5)
{
    u32 d = (dst | ((u32)dst << 16)) & 0x07E0F81F;
    u32 s = (src | ((u32)src << 16)) & 0x07E0F81F;
    d = (d + (((s - d) * a5) >> 5)) & 0x07E0F81F;
    return (u16)(d | (d >> 16));
}

void fill(int x, int y, int w, int h, u16 c)
{
    int i, j;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > GW) w = GW - x;
    if (y + h > GH) h = GH - y;
    for (j = 0; j < h; j++) {
        u16 *p = FB + (y + j) * GW + x;
        for (i = 0; i < w; i++) p[i] = c;
    }
}
void blend(int x, int y, int w, int h, u16 c, int a)
{
    int i, j;
    u32 a5 = (u32)(a * 32 / 256);
    if (a >= 256) { fill(x, y, w, h, c); return; }
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > GW) w = GW - x;
    if (y + h > GH) h = GH - y;
    for (j = 0; j < h; j++) {
        u16 *p = FB + (y + j) * GW + x;
        for (i = 0; i < w; i++) p[i] = bl(p[i], c, a5);
    }
}
void box(int x, int y, int w, int h, u16 c)
{
    fill(x, y, w, 1, c); fill(x, y + h - 1, w, 1, c);
    fill(x, y, 1, h, c); fill(x + w - 1, y, 1, h, c);
}
/* ---------- UI 스킨: games\게임\ui (또는 games\_공통\ui) 의 그림으로 창·선택막대 그리기 ---------- */
static int skin_state;          /* 0 모름, 1 있음, -1 없음 */
void ui_skin_reset(void) { skin_state = 0; }
Img *ui_img(const wchar_t *name)
{
    wchar_t n[64];
    int i, j = 0;
    for (i = 0; name[i] && j < 63; i++) if (name[i] != ' ') n[j++] = name[i];   /* "퍼플 하트" -> "퍼플하트" */
    n[j] = 0;
    return img_get(L"ui", n, FIT_NONE, 0, 0);
}
int ui_skin(void)
{
    if (!skin_state) skin_state = ui_img(L"win") ? 1 : -1;
    return skin_state > 0;
}
/* 그림을 (x,y,w,h) 로 늘려 그리기, 가장자리 c 픽셀은 늘리지 않음 (9칸) */
void img_draw_9(Img *im, int x, int y, int w, int h, int c, int alpha)
{
    static short mx[1024];
    int i, j, i0, i1;
    if (!im || w <= 0 || h <= 0) return;
    i0 = x < 0 ? -x : 0; i1 = x + w > GW ? GW - x : w; if (i1 > 1024) i1 = 1024;
    for (i = i0; i < i1; i++) {           /* 가로 대응표는 한 번만 (나눗셈 줄이기) */
        int sx = i < c ? i : i >= w - c ? im->w - (w - i) : c + (i - c) * (im->w - 2 * c) / (w - 2 * c > 0 ? w - 2 * c : 1);
        if (sx < 0) sx = 0; if (sx >= im->w) sx = im->w - 1;
        mx[i] = (short)sx;
    }
    for (j = 0; j < h; j++) {
        int yy = y + j, sy;
        const u16 *sp; const u8 *sa;
        u16 *d;
        if (yy < 0 || yy >= GH) continue;
        sy = j < c ? j : j >= h - c ? im->h - (h - j) : c + (j - c) * (im->h - 2 * c) / (h - 2 * c > 0 ? h - 2 * c : 1);
        if (sy < 0) sy = 0; if (sy >= im->h) sy = im->h - 1;
        sp = im->px + sy * im->w; sa = im->a ? im->a + sy * im->w : NULL;
        d = FB + yy * GW + x;
        for (i = i0; i < i1; i++) {
            int k = mx[i];
            u32 av = sa ? sa[k] : 255;
            if (alpha < 256) av = av * (u32)alpha >> 8;
            if (!av) continue;
            if (av >= 250) d[i] = sp[k];
            else d[i] = bl(d[i], sp[k], (av + 4) >> 3);
        }
    }
}
/* 그림을 num/den 배로 확대해서 화면 전체에 (cx,cy 는 확대된 좌표의 화면 왼쪽 위) */
void img_draw_zoom(Img *im, int cx, int cy, int num, int den)
{
    static short mx[1024];
    int i, j;
    for (i = 0; i < GW && i < 1024; i++) { int sx = (cx + i) * den / num; mx[i] = (short)(sx < 0 || sx >= im->w ? -1 : sx); }
    for (j = 0; j < GH; j++) {
        int sy = (cy + j) * den / num;
        u16 *d = FB + j * GW;
        const u16 *sp;
        if (sy < 0 || sy >= im->h) continue;
        sp = im->px + sy * im->w;
        for (i = 0; i < GW; i++) if (mx[i] >= 0) d[i] = sp[mx[i]];
    }
}
/* 원작풍 제목 탭 */
void ui_tab(int x, int y, const wchar_t *t)
{
    Img *tb = ui_skin() ? ui_img(L"tab") : NULL;
    int w = textw(t, 0) + 18;
    if (tb) img_draw_9(tb, x, y, w, 18, 8, 256);
    else blend(x, y, w, 16, C_BLACK, 180);
    text(x + 7, y + 2, t, C_WHITE, T_SHADOW);
}
/* 드래곤퀘스트풍 창: 반투명 바탕 + 둥근 흰 테두리 */
void win(int x, int y, int w, int h)
{
    if (ui_skin()) { img_draw_9(ui_img(L"win"), x, y, w, h, 12, 256); return; }
    blend(x + 1, y + 1, w - 2, h - 2, ui_win, ui_win_alpha);
    fill(x + 3, y, w - 6, 2, ui_frame); fill(x + 3, y + h - 2, w - 6, 2, ui_frame);
    fill(x, y + 3, 2, h - 6, ui_frame); fill(x + w - 2, y + 3, 2, h - 6, ui_frame);
    fill(x + 1, y + 1, 2, 2, ui_frame); fill(x + w - 3, y + 1, 2, 2, ui_frame);
    fill(x + 1, y + h - 3, 2, 2, ui_frame); fill(x + w - 3, y + h - 3, 2, 2, ui_frame);
}
void win_sel(int x, int y, int w, int h) { if (ui_skin()) { img_draw_9(ui_img(L"sel"), x, y, w, h, 6, 230); return; } blend(x, y, w, h, ui_hi, 110); }
void bar(int x, int y, int w, int h, int v, int mx, u16 c)
{
    int f = mx > 0 ? v * (w - 2) / mx : 0;
    if (f < 0) f = 0;
    if (v > 0 && f == 0) f = 1;
    fill(x, y, w, h, C_DGRAY);
    fill(x + 1, y + 1, f, h - 2, c);
}
void cursor(int x, int y, u16 c)
{
    int i;
    if (ui_skin() && ui_img(L"cur")) { img_draw(ui_img(L"cur"), x - 1, y - 1, 0, 256); return; }
    for (i = 0; i < 5; i++) fill(x + i, y + i, 1, 11 - i * 2, c);
}

/* ---------------- 글자 ---------------- */
void text(int x, int y, const wchar_t *s, u16 c, int fl) { plat_text(x, y, s, -1, c, fl); }
void textn(int x, int y, const wchar_t *s, int n, u16 c, int fl) { if (n > 0) plat_text(x, y, s, n, c, fl); }
int textw(const wchar_t *s, int fl) { return plat_text_w(s, -1, fl); }

static short cw_ascii[3][128];
static short cw_wide[3];
static int cw_idx(int fl) { return (fl & T_BIG) ? 2 : (fl & T_MID) ? 1 : 0; }
static int cwidth(wchar_t c, int fl)
{
    int k = cw_idx(fl);
    if (c < 128) {
        if (!cw_ascii[k][c]) { wchar_t t = c < 32 ? ' ' : c; cw_ascii[k][c] = (short)(plat_text_w(&t, 1, fl) + 0); if (!cw_ascii[k][c]) cw_ascii[k][c] = 1; }
        return cw_ascii[k][c];
    }
    if (!cw_wide[k]) cw_wide[k] = (short)plat_text_w(L"가", 1, fl);
    if (c >= 0x2000 && c < 0x2100) { wchar_t t = c; return plat_text_w(&t, 1, fl); }
    return cw_wide[k];
}
int wrap_text(const wchar_t *s, int maxw, int fl, int *st, int *ln, int maxl)
{
    int n = 0, i = 0;
    while (s[i] && n < maxl) {
        int w = 0, j = i, lastsp = -1;
        while (s[j] && s[j] != '\n') {
            int cw = cwidth(s[j], fl);
            if (w + cw > maxw && j > i) break;
            if (s[j] == ' ') lastsp = j;
            w += cw;
            j++;
        }
        if (s[j] && s[j] != '\n' && lastsp > i + (j - i) / 2) j = lastsp;   /* 단어 사이에서 끊기 */
        st[n] = i; ln[n] = j - i; n++;
        i = j;
        if (s[i] == '\n' || s[i] == ' ') i++;
    }
    return n;
}

/* ---------------- 이미지 ---------------- */
typedef struct {
    wchar_t sub[48], name[NAMEMAX];
    int fit, bw, bh;
    Img im;
    u32 used;
    int bytes, missing;
} Cache;
#define NCACHE 48
#define CACHE_BYTES (7 * 1024 * 1024)
static Cache cache[NCACHE];
static u32 use_clock;
static int cache_total;

static int c_name0(int i);
static void cfree(Cache *c)
{
    free(c->im.px); free(c->im.a);
    cache_total -= c->bytes;
    memset(c, 0, sizeof(*c));
}
void img_cache_clear(void)
{
    int i;
    for (i = 0; i < NCACHE; i++) if (c_name0(i)) cfree(&cache[i]);
}

/* RGBA8 원본 -> (sx,sy,sw,sh) 영역을 dw x dh 로. 투명도 가중 평균(가장자리 검은 테두리 방지) */
static void resample(const u8 *src, int w, int h, int sx, int sy, int sw, int sh, Img *o)
{
    int dw = o->w, dh = o->h, x, y, hasa = 0;
    /* 1/2 이하로 줄일 때는 상자 평균, 그 외에는 쌍선형 */
    for (y = 0; y < dh; y++) {
        int y0 = sy + y * sh / dh, y1 = sy + (y + 1) * sh / dh;
        for (x = 0; x < dw; x++) {
            int x0 = sx + x * sw / dw, x1 = sx + (x + 1) * sw / dw;
            u32 r = 0, g = 0, b = 0, a = 0, cnt = 0;
            int i, j, idx = y * dw + x;
            if (x1 - x0 >= 2 || y1 - y0 >= 2) {
                int stx = (x1 - x0 > 6) ? (x1 - x0) / 6 : 1, sty = (y1 - y0 > 6) ? (y1 - y0) / 6 : 1;   /* 너무 큰 원본은 건너뛰며 표본 */
                for (j = y0; j < y1; j += sty) for (i = x0; i < x1; i += stx) {
                    const u8 *p = src + (j * w + i) * 4;
                    r += p[0] * p[3]; g += p[1] * p[3]; b += p[2] * p[3]; a += p[3]; cnt++;
                }
            } else {
                /* 쌍선형 (16.16) */
                int ix, iy, ax, ay, k;
                long long px = ((long long)(2 * x + 1) * sw * 65536) / (2 * dw) - 32768 + (long long)sx * 65536;
                long long py = ((long long)(2 * y + 1) * sh * 65536) / (2 * dh) - 32768 + (long long)sy * 65536;
                if (px < 0) px = 0;
                if (py < 0) py = 0;
                ix = (int)(px >> 16); iy = (int)(py >> 16); ax = (int)((px >> 8) & 255); ay = (int)((py >> 8) & 255);
                if (ix >= w - 1) { ix = w - 1; ax = 0; }
                if (iy >= h - 1) { iy = h - 1; ay = 0; }
                for (k = 0; k < 4; k++) {
                    int xx = ix + (k & 1), yy = iy + (k >> 1);
                    u32 wt = (u32)(((k & 1) ? ax : 256 - ax) * ((k >> 1) ? ay : 256 - ay));
                    const u8 *p;
                    if (xx >= w) xx = w - 1;
                    if (yy >= h) yy = h - 1;
                    if (!wt) continue;
                    p = src + (yy * w + xx) * 4;
                    r += p[0] * p[3] * (wt >> 8); g += p[1] * p[3] * (wt >> 8); b += p[2] * p[3] * (wt >> 8); a += p[3] * (wt >> 8);
                    cnt += wt >> 8;
                }
            }
            if (!cnt) cnt = 1;
            if (a) { r /= a; g /= a; b /= a; }
            a /= cnt;
            if (a > 255) a = 255;
            o->px[idx] = RGB565(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
            o->a[idx] = (u8)a;
            if (a < 250) hasa = 1;
        }
    }
    if (!hasa) { free(o->a); o->a = NULL; }
}

static u32 fnv(const wchar_t *s, u32 h)
{
    for (; *s; s++) { h ^= (u32)*s; h *= 16777619u; }
    return h;
}
static void cache_path(wchar_t *out, const wchar_t *sub, const wchar_t *name, int fit, int bw, int bh)
{
    u32 h = fnv(sub, 2166136261u);
    wchar_t t[16];
    int i;
    h = fnv(name, h);
    h ^= (u32)(fit * 131 + bw * 7919 + bh * 104729);
    h *= 16777619u;
    for (i = 0; i < 8; i++) t[i] = L"0123456789abcdef"[(h >> (28 - i * 4)) & 15];
    t[8] = 0;
    w_cpy(out, game_dir, 260);
    w_cat(out, L"cache\\", 260);
    w_cat(out, t, 260);
    w_cat(out, L".img", 260);
}
typedef struct { u32 magic, size, mtime; int w, h, hasa; } CHead;
#define CMAGIC 0x3143564E   /* NVC1 */

static int cache_read(const wchar_t *cp, u32 sz, u32 mt, Img *im)
{
    CHead hd;
    void *f = plat_fopen(cp);
    int n;
    if (!f) return 0;
    if (plat_fread(f, &hd, sizeof(hd)) != sizeof(hd) || hd.magic != CMAGIC || hd.size != sz || hd.mtime != mt ||
        hd.w <= 0 || hd.h <= 0 || hd.w > 2048 || hd.h > 2048) { plat_fclose(f); return 0; }
    n = hd.w * hd.h;
    im->w = hd.w; im->h = hd.h;
    im->px = (u16 *)malloc(n * 2);
    im->a = hd.hasa ? (u8 *)malloc(n) : NULL;
    if (!im->px || (hd.hasa && !im->a) || plat_fread(f, im->px, n * 2) != n * 2 || (hd.hasa && plat_fread(f, im->a, n) != n)) {
        free(im->px); free(im->a); im->px = NULL; im->a = NULL; plat_fclose(f); return 0;
    }
    plat_fclose(f);
    return 1;
}
static void cache_write(const wchar_t *cp, u32 sz, u32 mt, Img *im)
{
    CHead hd;
    void *f;
    wchar_t d[260];
    w_cpy(d, game_dir, 260); w_cat(d, L"cache", 260);
    plat_mkdir(d);
    f = plat_fcreate(cp);
    if (!f) return;
    hd.magic = CMAGIC; hd.size = sz; hd.mtime = mt; hd.w = im->w; hd.h = im->h; hd.hasa = im->a != NULL;
    plat_fwrite(f, &hd, sizeof(hd));
    plat_fwrite(f, im->px, im->w * im->h * 2);
    if (im->a) plat_fwrite(f, im->a, im->w * im->h);
    plat_fclose(f);
}

static int decode_fit(const wchar_t *path, int fit, int bw, int bh, Img *im)
{
    void *f = plat_fopen(path);
    long n;
    u8 *buf, *rgba;
    int w, h, comp, sx = 0, sy = 0, sw, sh, dw, dh;
    if (!f) return 0;
    n = plat_fsize(f);
    buf = (u8 *)malloc(n > 0 ? n : 1);
    if (!buf) { plat_fclose(f); err_add(L"메모리 부족: %s", path); return 0; }
    n = plat_fread(f, buf, (int)n);
    plat_fclose(f);
    rgba = stbi_load_from_memory(buf, (int)n, &w, &h, &comp, 4);
    free(buf);
    if (!rgba) { err_add(L"그림을 읽을 수 없음 (너무 크거나 형식 오류): %s", path); return 0; }
    sw = w; sh = h;
    switch (fit) {
    case FIT_COVER:
    case FIT_FACE:
        dw = bw; dh = bh;
        if ((long long)w * bh > (long long)h * bw) { sw = (int)((long long)h * bw / bh); sx = (w - sw) / 2; }
        else { sh = (int)((long long)w * bh / bw); sy = fit == FIT_FACE ? 0 : (h - sh) / 2; }
        break;
    case FIT_CHARA:
        dh = bh; dw = (int)((long long)w * bh / h);
        if (dw > bw) { dw = bw; dh = (int)((long long)h * bw / w); }
        break;
    case FIT_BOX:
        if ((long long)w * bh > (long long)h * bw) { dw = bw; dh = (int)((long long)h * bw / w); }
        else { dh = bh; dw = (int)((long long)w * bh / h); }
        if (dw > w * 3) { dw = w * 3; dh = h * 3; }
        break;
    default:
        dw = w; dh = h;
        if (dw > 1600) { dw = 1600; dh = (int)((long long)h * 1600 / w); }
        if (dh > 1600) { dh = 1600; dw = (int)((long long)w * 1600 / h); }
    }
    if (dw < 1) dw = 1;
    if (dh < 1) dh = 1;
    im->w = dw; im->h = dh;
    im->px = (u16 *)malloc(dw * dh * 2);
    im->a = (u8 *)malloc(dw * dh);
    if (!im->px || !im->a) { free(im->px); free(im->a); stbi_image_free(rgba); err_add(L"메모리 부족: %s", path); return 0; }
    resample(rgba, w, h, sx, sy, sw, sh, im);
    stbi_image_free(rgba);
    return 1;
}

static int c_name0(int i) { return cache[i].name[0] != 0; }

Img *img_get(const wchar_t *sub, const wchar_t *name, int fit, int bw, int bh)
{
    int i, slot = -1;
    u32 oldest = 0xFFFFFFFF;
    wchar_t path[260], cp[260];
    u32 sz, mt;
    Cache *c;
    if (!name || !*name) return NULL;
    use_clock++;
    for (i = 0; i < NCACHE; i++) {
        c = &cache[i];
        if (c->name[0] && c->fit == fit && c->bw == bw && c->bh == bh && w_eq(c->name, name) && w_eq(c->sub, sub)) {
            c->used = use_clock;
            return c->missing ? NULL : &c->im;
        }
    }
    /* 빈 자리 또는 가장 오래 안 쓴 것 */
    for (i = 0; i < NCACHE; i++) if (!cache[i].name[0]) { slot = i; break; }
    while (slot < 0 || cache_total > CACHE_BYTES) {
        int v = -1;
        oldest = 0xFFFFFFFF;
        for (i = 0; i < NCACHE; i++) if (cache[i].name[0] && cache[i].used < oldest && cache[i].used + 2 < use_clock) { oldest = cache[i].used; v = i; }
        if (v < 0) break;
        cfree(&cache[v]);
        if (slot < 0) slot = v;
    }
    if (slot < 0) slot = 0, cfree(&cache[0]);
    c = &cache[slot];
    w_cpy(c->sub, sub, 48); w_cpy(c->name, name, NAMEMAX);
    c->fit = fit; c->bw = bw; c->bh = bh; c->used = use_clock;
    if (!find_media(path, sub, name, 0)) {
        c->missing = 1;
        if (!w_eq(sub, L"ui")) err_add(L"그림 파일 없음: %s\\%s (.png/.jpg)", sub, name);   /* ui 꾸밈 그림은 없어도 됨 */
        return NULL;
    }
    plat_fstat(path, &sz, &mt);
    cache_path(cp, sub, name, fit, bw, bh);
    if (!cache_read(cp, sz, mt, &c->im)) {
        if (!decode_fit(path, fit, bw, bh, &c->im)) { c->missing = 1; return NULL; }
        cache_write(cp, sz, mt, &c->im);
    }
    c->bytes = c->im.w * c->im.h * (c->im.a ? 3 : 2);
    cache_total += c->bytes;
    return &c->im;
}

void img_draw(Img *im, int x, int y, int dim, int alpha)
{
    int i, j, x0 = 0, y0 = 0, x1, y1;
    u32 dm = dim == 0 ? 32 : dim == 1 ? 21 : dim == 2 ? 14 : 8;
    if (!im) return;
    x1 = im->w; y1 = im->h;
    if (x < 0) x0 = -x;
    if (y < 0) y0 = -y;
    if (x + x1 > GW) x1 = GW - x;
    if (y + y1 > GH) y1 = GH - y;
    if (alpha > 256) alpha = 256;
    for (j = y0; j < y1; j++) {
        u16 *d = FB + (y + j) * GW + x;
        const u16 *s = im->px + j * im->w;
        const u8 *a = im->a ? im->a + j * im->w : NULL;
        for (i = x0; i < x1; i++) {
            u32 av = a ? a[i] : 255;
            u16 c = s[i];
            if (!av) continue;
            if (dm < 32) c = bl(0, c, dm);
            av = av * (u32)alpha >> 8;
            if (av >= 250) d[i] = c;
            else d[i] = bl(d[i], c, (av + 4) >> 3);
        }
    }
}
void img_draw_flash(Img *im, int x, int y, u16 col)
{
    int i, j;
    if (!im) return;
    for (j = 0; j < im->h; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= GH) continue;
        for (i = 0; i < im->w; i++) {
            int xx = x + i;
            if (xx < 0 || xx >= GW) continue;
            if (!im->a || im->a[j * im->w + i] > 100) FB[yy * GW + xx] = bl(FB[yy * GW + xx], col, 22);
        }
    }
}

/* 스프라이트 시트의 일부분 (sx,sy,sw,sh) 를 (x,y) 에 그리기. flip=좌우반전, flash=색 덮기(0이면 없음) */
void img_draw_sub(Img *im, int sx, int sy, int sw, int sh, int x, int y, int alpha, int flip, u16 flash, int dim)
{
    int i, j;
    u32 dm = dim == 0 ? 32 : dim == 1 ? 21 : dim == 2 ? 14 : 8;
    if (!im) return;
    if (sx < 0) { sw += sx; x -= sx; sx = 0; }
    if (sy < 0) { sh += sy; y -= sy; sy = 0; }
    if (sx + sw > im->w) sw = im->w - sx;
    if (sy + sh > im->h) sh = im->h - sy;
    if (alpha > 256) alpha = 256;
    if (alpha <= 0 || sw <= 0 || sh <= 0) return;
    for (j = 0; j < sh; j++) {
        int yy = y + j;
        const u16 *s;
        const u8 *a;
        u16 *d;
        if (yy < 0 || yy >= GH) continue;
        s = im->px + (sy + j) * im->w + sx;
        a = im->a ? im->a + (sy + j) * im->w + sx : NULL;
        d = FB + yy * GW;
        for (i = 0; i < sw; i++) {
            int xx = x + i, si = flip ? sw - 1 - i : i;
            u32 av = a ? a[si] : 255;
            u16 c;
            if (!av || xx < 0 || xx >= GW) continue;
            c = s[si];
            if (dm < 32) c = bl(0, c, dm);
            if (flash) c = bl(c, flash, 20);
            av = av * (u32)alpha >> 8;
            if (av >= 250) d[xx] = c;
            else d[xx] = bl(d[xx], c, (av + 4) >> 3);
        }
    }
}

/* 크기를 바꿔 그리기 (scale: 256 = 원래 크기, 가까운 점) */
void img_draw_sub_s(Img *im, int sx, int sy, int sw, int sh, int x, int y, int scale, int alpha, int flip, u16 flash, int dim)
{
    int dw, dh, i, j, i0, i1;
    u32 dm = dim == 0 ? 32 : dim == 1 ? 21 : dim == 2 ? 14 : 8;
    static short mx[GWMAX];
    if (!im || scale <= 0) return;
    if (scale == 256) { img_draw_sub(im, sx, sy, sw, sh, x, y, alpha, flip, flash, dim); return; }
    if (alpha > 256) alpha = 256;
    if (alpha <= 0 || sw <= 0 || sh <= 0) return;
    dw = sw * scale / 256; dh = sh * scale / 256;
    if (dw <= 0 || dh <= 0) return;
    /* 화면에 들어오는 열만 (i0..i1), 각 열의 원본 x */
    i0 = x < 0 ? -x : 0; i1 = x + dw > GW ? GW - x : dw;
    if (i1 - i0 > GWMAX) i1 = i0 + GWMAX;
    for (i = i0; i < i1; i++) { int u = (int)((long long)i * 256 / scale); if (flip) u = sw - 1 - u; mx[i - i0] = (short)(u < 0 || u >= sw || sx + u >= im->w ? -1 : sx + u); }
    for (j = 0; j < dh; j++) {
        int yy = y + j, v = sy + (int)((long long)j * 256 / scale);
        const u16 *s; const u8 *a; u16 *d;
        if (yy < 0 || yy >= GH || v >= im->h || v < 0) continue;
        s = im->px + v * im->w; a = im->a ? im->a + v * im->w : NULL; d = FB + yy * GW;
        for (i = i0; i < i1; i++) {
            int u = mx[i - i0]; u32 av; u16 c;
            if (u < 0) continue;
            av = a ? a[u] : 255;
            if (!av) continue;
            c = s[u];
            if (dm < 32) c = bl(0, c, dm);
            if (flash) c = bl(c, flash, 20);
            av = av * (u32)alpha >> 8;
            if (av >= 250) d[x + i] = c; else d[x + i] = bl(d[x + i], c, (av + 4) >> 3);
        }
    }
}
