/* KTF WIPI-C interfaces: kernel, graphics, file system, database, media... */
#include "ktf_wipic.h"
#include "zip.h"
#include "host.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

Surf *ktf_surf;
s64 ktf_time_bias;             /* ms added to the clock the game sees */
int ktf_sound_on = 1;

enum { T_KNL, T_UMEM, T_INCMEM, T_UTIL, T_MISC, T_GRP, T_IM, T_DB, T_PLUGIN, T_FS, T_I7, T_UIC, T_MEDIA, T_NET,
       T_I11, T_I12, T_I13, T_I14, T_I15, T_I16, T_COUNT };
static const int tsize[T_COUNT] = { 65, 4, 16, 7, 5, 64, 5, 13, 64, 17, 64, 47, 27, 33, 64, 3, 64, 64, 64, 64 };
static const char *tname[T_COUNT] = { "knl", "usermem", "incmem", "util", "misc", "grp", "im", "db", "plugin", "fs", "i7", "uic",
                                      "media", "net", "i11", "i12", "i13", "i14", "i15", "i16" };

static const char *knl_names[65] = { "printk", "sprintk", "getExecNames", "execute", "mexecute", "load", "mload", "exit",
    "programStop", "getCurProgramID", "getParentProgramID", "getAppManagerID", "getProgramInfo", "getAccessLevel",
    "getProgramName", "createSharedBuf", "destroySharedBuf", "getSharedBuf", "getSharedBufSize", "resizeSharedBuf",
    "alloc", "calloc", "free", "getTotalMemory", "getFreeMemory", "defTimer", "setTimer", "unsetTimer", "currentTime",
    "getSystemProperty", "setSystemProperty", "getResourceID", "getResource", "reserved1", "reserved2", "reserved3",
    "reserved4", "r5", "r6", "r7", "r8", "r9", "r10", "r11", "sendMessage", "setTimerEx", "getSystemState",
    "createProgressBar", "setProgressBar", "destroyProgressBar", "executeEx", "getProcAddress", "unload",
    "createSysMessageBox", "destroySysMessageBox", "getProgramIDList", "getProgramInfo2", "r12", "r13",
    "createAppPrivateArea", "getAppPrivateArea", "createLibPrivateArea", "getLibPrivateArea", "getPlatformVersion", "getToken" };
static const char *grp_names[64] = { "getImageProperty", "getImageFrameBuffer", "getScreenFrameBuffer",
    "destroyOffScreenFrameBuffer", "createOffScreenFrameBuffer", "initContext", "setContext", "getContext", "putPixel",
    "drawLine", "drawRect", "fillRect", "copyFrameBuffer", "drawImage", "copyArea", "drawArc", "fillArc", "drawString",
    "drawUnicodeString", "getRGBPixels", "setRGBPixels", "flushLcd", "getPixelFromRGB", "getRGBFromPixel",
    "getDisplayInfo", "repaint", "getFont", "getFontHeight", "getFontAscent", "getFontDescent", "getStringWidth",
    "getUnicodeStringWidth", "createImage", "destroyImage", "decodeNextImage", "encodeImage", "postEvent",
    "handleInput", "setCurrentMode", "getCurrentMode", "getSupportModeCount", "getSupportedModes", "fillPolygon",
    "drawPolygon", "showAnnunciator", "getAnnunciatorInfo", "setAnnunciatorIcon", "getIdleHelpLineInfo",
    "showHelpLine", "getCharGlyph", "createImageEx", "hideHelpLine", "setCloneScreenFrameBuffer", "getFontEx",
    "getFontLists", "getFontInfo", "setFontHelpLine", "getFontHelpLine", "encodeImageEx", "getImageInfo" };
static const char *fs_names[17] = { "open", "read", "write", "close", "seek", "fileAttribute", "remove", "rename", "mkDir",
    "rmDir", "list", "totalSpace", "available", "setMode", "getCounts", "tell", "exists" };
static const char *db_names[13] = { "open", "close", "delete", "insertRecord", "selectRecord", "updateRecord",
    "deleteRecord", "listRecords", "sortRecords", "getAccessMode", "getNumberOfRecords", "getRecordSize", "listDataBases" };

static const char *fn_name(int t, int i)
{
    static char b[64];
    if (t == T_KNL && i < 65) return knl_names[i];
    if (t == T_GRP && i < 64 && grp_names[i]) return grp_names[i];
    if (t == T_FS && i < 17) return fs_names[i];
    if (t == T_DB && i < 13) return db_names[i];
    snprintf(b, sizeof b, "#%d", i);
    return b;
}

static u32 make_table(int t)
{
    int i, n = tsize[t];
    u32 *tab = (u32 *)arena(n * 4 + 4);
    for (i = 0; i < n; i++) tab[i] = stub_wipic(t, i);
    return P2U(tab);
}

static u32 knl_iface, umem_iface, all_ifaces;

u32 wipic_knl_interface(void)
{
    if (!knl_iface) {
        knl_iface = make_table(T_KNL);
        U2P(u32 *, knl_iface)[36] = stub_init(0);   /* reserved4 = get_interface */
    }
    return knl_iface;
}

u32 wipic_usermem_interface(void) { return umem_iface ? umem_iface : (umem_iface = make_table(T_UMEM)); }
static u32 incmem_iface;
u32 wipic_incmem_interface(void) { return incmem_iface ? incmem_iface : (incmem_iface = make_table(T_INCMEM)); }

static u32 interfaces(void)
{
    u32 *t;
    int i;
    if (all_ifaces) return all_ifaces;
    t = (u32 *)arena(17 * 4);
    for (i = 0; i < 17; i++) t[i] = make_table(T_UTIL + i);
    all_ifaces = P2U(t);
    return all_ifaces;
}

/* ------------------------------------------------------------ memory */
static u32 mem_used;
u32 wmem_alloc(u32 size)
{
    u32 *b = (u32 *)calloc(1, size + 16);
    if (!b) { klog("ktf: out of memory (%u)", size); return 0; }
    b[0] = P2U(b) + 4;
    b[1] = size;
    mem_used += size;
    return P2U(b);
}

void wmem_free(u32 h)
{
    if (!h) return;
    mem_used -= U2P(u32 *, h)[1];
    free(U2P(void *, h));
}

/* ------------------------------------------------------------ timers */
typedef struct KTimer { u32 ptr, cb, param, due; int active; } KTimer;
#define MAX_TIMERS 64
static KTimer timers[MAX_TIMERS];

static KTimer *timer_get(u32 ptr, int create)
{
    int i, free_i = -1;
    for (i = 0; i < MAX_TIMERS; i++) {
        if (timers[i].ptr == ptr) return &timers[i];
        if (!timers[i].ptr && free_i < 0) free_i = i;
    }
    if (!create || free_i < 0) return NULL;
    timers[free_i].ptr = ptr;
    timers[free_i].active = 0;
    return &timers[free_i];
}

int ktf_timers_due(u32 now)
{
    int i, ran = 0;
    for (i = 0; i < MAX_TIMERS; i++) {
        KTimer *t = &timers[i];
        if (t->ptr && t->active && (s32)(now - t->due) >= 0) {
            t->active = 0;
            gcall(t->cb, 2, t->ptr, t->param);
            ran++;
        }
    }
    return ran;
}

int ktf_next_timer_ms(u32 now)
{
    int i, best = 1000;
    for (i = 0; i < MAX_TIMERS; i++) {
        KTimer *t = &timers[i];
        if (t->ptr && t->active) {
            s32 d = (s32)(t->due - now);
            if (d < 0) d = 0;
            if (d < best) best = d;
        }
    }
    return best;
}

/* ------------------------------------------------------------ resources */
/* outer zip lookup: exact, then any entry ending in "/p/<name>" or "/<name>" */
static u8 *outer_find(Zip *z, const char *name, u32 *len)
{
    int i, pass;
    size_t nl = strlen(name);
    u8 *d = zip_extract(z, name, len);
    if (d) return d;
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < z->n; i++) {
            const char *e = z->ents[i].name;
            size_t el = strlen(e);
            if (el <= nl || strcasecmp(e + el - nl, name) || e[el - nl - 1] != '/') continue;
            if (pass == 0 && !(el >= nl + 2 && (e[el - nl - 2] == 'p' || e[el - nl - 2] == 'P') && (el == nl + 2 || e[el - nl - 3] == '/'))) continue;
            return zip_extract(z, e, len);
        }
    }
    return NULL;
}

u8 *ktf_resource(const char *name, u32 *len)
{
    KtfGame *g = K.game;
    char path[700];
    u8 *d;
    while (*name == '/') name++;
    if (g->savedir[0]) {
        snprintf(path, sizeof path, "%s/%s", g->savedir, name);
        if ((d = pal_load(path, len)) != NULL) return d;
    }
    if (g->datadir[0]) {
        snprintf(path, sizeof path, "%s/p/%s", g->datadir, name);      /* KTF private folder */
        if ((d = pal_load(path, len)) != NULL) return d;
        snprintf(path, sizeof path, "%s/%s", g->datadir, name);
        if ((d = pal_load(path, len)) != NULL) return d;
    }
    if (g->outer && (d = outer_find((Zip *)g->outer, name, len)) != NULL) return d;
    if (g->jar) {
        d = zip_extract((Zip *)g->jar, name, len);
        if (d) return d;
    }
    return NULL;
}

/* ------------------------------------------------------------ sprintk */
static int fmt_guest(char *out, int max, const char *f, const u32 *a, int na)
{
    int k = 0, ai = 0;
    while (*f && k < max - 1) {
        char spec[16], tmp[256];
        int sl = 0;
        if (*f != '%') { out[k++] = *f++; continue; }
        spec[sl++] = *f++;
        if (*f == '%') { out[k++] = '%'; f++; continue; }
        while (*f && strchr("-+ #0123456789.", *f) && sl < 10) spec[sl++] = *f++;
        while (*f == 'l' || *f == 'h') f++;
        spec[sl++] = *f;
        spec[sl] = 0;
        if (!*f) break;
        {
            u32 v = ai < na ? a[ai] : 0;
            ai++;
            if (*f == 's') snprintf(tmp, sizeof tmp, spec, v ? U2P(const char *, v) : "(null)");
            else if (*f == 'c') snprintf(tmp, sizeof tmp, spec, (int)v);
            else if (strchr("dixXuo", *f)) snprintf(tmp, sizeof tmp, spec, (int)v);
            else if (*f == 'p') snprintf(tmp, sizeof tmp, "%x", v);
            else tmp[0] = 0;
            f++;
        }
        {
            int i;
            for (i = 0; tmp[i] && k < max - 1; i++) out[k++] = tmp[i];
        }
    }
    out[k] = 0;
    return k;
}

/* ------------------------------------------------------------ graphics */
typedef struct GCtx { u32 mask; u16 clip[4]; u32 fg, bg, trans, alpha; u16 off[2]; u32 pixop, param1, reserved, font, style; } __attribute__((packed)) GCtx;

static u32 screen_fb;

static WFb *fb_of(u32 h) { return (WFb *)wmem_ptr(h); }
static u16 *fb_px(WFb *f) { return (u16 *)wmem_ptr(f->buf); }

static u32 fb_new(int w, int h)
{
    u32 m = wmem_alloc(sizeof(WFb));
    WFb *f = fb_of(m);
    f->w = w; f->h = h; f->bpp = 16; f->bpl = w * 2;
    f->buf = wmem_alloc(w * h * 2 + 4);
    return m;
}

u32 wfb_screen(void)
{
    if (!screen_fb) screen_fb = fb_new(L.w, L.h);
    return screen_fb;
}

static int clip_of(GCtx *g, WFb *f, int *x0, int *y0, int *x1, int *y1)
{
    *x0 = 0; *y0 = 0; *x1 = (int)f->w; *y1 = (int)f->h;
    if (g && (g->mask & 1)) {
        int cx0 = (s16)g->clip[0], cy0 = (s16)g->clip[1], cx1 = (s16)g->clip[2], cy1 = (s16)g->clip[3];
        if (cx0 > *x0) *x0 = cx0;
        if (cy0 > *y0) *y0 = cy0;
        if (cx1 < *x1) *x1 = cx1;
        if (cy1 < *y1) *y1 = cy1;
    }
    return *x0 < *x1 && *y0 < *y1;
}

static void g_fillrect(WFb *f, GCtx *g, int x, int y, int w, int h, u16 c)
{
    int x0, y0, x1, y1, i, j;
    u16 *p = fb_px(f);
    if (!clip_of(g, f, &x0, &y0, &x1, &y1)) return;
    if (x > x0) x0 = x;
    if (y > y0) y0 = y;
    if (x + w < x1) x1 = x + w;
    if (y + h < y1) y1 = y + h;
    for (j = y0; j < y1; j++) {
        u16 *r = p + j * (f->bpl / 2);
        for (i = x0; i < x1; i++) r[i] = c;
    }
}

static void g_plot(WFb *f, GCtx *g, int x, int y, u16 c)
{
    int x0, y0, x1, y1;
    if (!clip_of(g, f, &x0, &y0, &x1, &y1)) return;
    if (x < x0 || y < y0 || x >= x1 || y >= y1) return;
    fb_px(f)[y * (f->bpl / 2) + x] = c;
}

static void g_drawline(WFb *f, GCtx *g, int x0, int y0, int x1, int y1, u16 c)
{
    int dx = x1 > x0 ? x1 - x0 : x0 - x1, sx = x0 < x1 ? 1 : -1;
    int dy = y1 > y0 ? y0 - y1 : y1 - y0, sy = y0 < y1 ? 1 : -1;
    int e = dx + dy;
    for (;;) {
        g_plot(f, g, x0, y0, c);
        if (x0 == x1 && y0 == y1) break;
        if (2 * e >= dy) { e += dy; x0 += sx; }
        if (2 * e <= dx) { e += dx; y0 += sy; }
    }
}

/* copy (sx,sy,w,h) of src (+ optional 8-bit mask) to dst at (dx,dy) */
static void g_blit_fb(WFb *dst, GCtx *g, int dx, int dy, int w, int h, WFb *src, const u8 *mask, int mbpl, int sx, int sy, int use_trans)
{
    int x0, y0, x1, y1, i, j;
    u16 *dp = fb_px(dst), *sp = fb_px(src);
    u16 tc = g ? (u16)g->trans : 0;
    int sstride = src->bpl / 2, dstride = dst->bpl / 2;
    if (!clip_of(g, dst, &x0, &y0, &x1, &y1)) return;
    if (sx < 0) { w += sx; dx -= sx; sx = 0; }
    if (sy < 0) { h += sy; dy -= sy; sy = 0; }
    if (sx + w > (int)src->w) w = (int)src->w - sx;
    if (sy + h > (int)src->h) h = (int)src->h - sy;
    if (dx < x0) { int d = x0 - dx; sx += d; w -= d; dx = x0; }
    if (dy < y0) { int d = y0 - dy; sy += d; h -= d; dy = y0; }
    if (dx + w > x1) w = x1 - dx;
    if (dy + h > y1) h = y1 - dy;
    if (w <= 0 || h <= 0) return;
    if (dp == sp && !mask && !use_trans) {
        for (j = 0; j < h; j++) {
            int jj = (dy > sy) ? h - 1 - j : j;
            memmove(dp + (dy + jj) * dstride + dx, sp + (sy + jj) * sstride + sx, w * 2);
        }
        return;
    }
    for (j = 0; j < h; j++) {
        u16 *d = dp + (dy + j) * dstride + dx;
        const u16 *s = sp + (sy + j) * sstride + sx;
        if (mask) {
            const u8 *m = mask + (sy + j) * mbpl + sx;
            for (i = 0; i < w; i++) {
                u32 a = m[i];
                if (a == 255) d[i] = s[i];
                else if (a) {
                    u32 sc = s[i], dc = d[i];
                    u32 r = (((sc >> 11) * a + (dc >> 11) * (255 - a)) / 255) & 31;
                    u32 gg = ((((sc >> 5) & 63) * a + ((dc >> 5) & 63) * (255 - a)) / 255) & 63;
                    u32 b = (((sc & 31) * a + (dc & 31) * (255 - a)) / 255) & 31;
                    d[i] = (u16)((r << 11) | (gg << 5) | b);
                }
            }
        } else if (use_trans) {
            for (i = 0; i < w; i++) if (s[i] != tc) d[i] = s[i];
        } else memcpy(d, s, w * 2);
    }
}

static int font_px(u32 font) { int s = (int)(font & 0xff); return s >= 8 && s <= 32 ? s : 12; }

static int text_u16(const u8 *s, int len, u16 *out, int max)
{
    int n = len < 0 ? (int)strlen((const char *)s) : len;
    if (n > max) n = max;
    return ksc_to_u16(s, n, out);
}

static void g_string(WFb *f, GCtx *g, int x, int y, const u16 *t, int n)
{
    Surf s;
    GC gc;
    int x0, y0, x1, y1;
    if (!clip_of(g, f, &x0, &y0, &x1, &y1)) return;
    s.w = (int)f->w; s.h = (int)f->h; s.px = fb_px(f); s.a = NULL; s.ext = 1;
    memset(&gc, 0, sizeof gc);
    gc.s = &s;
    gc.cx0 = x0; gc.cy0 = y0; gc.cx1 = x1; gc.cy1 = y1;
    gc.c = (u16)g->fg;
    gc.rgb = c888(gc.c);
    gc.alpha = 255;
    g_text(&gc, t, n, x, y, font_px(g->font) << 4);
}

void ktf_screen_present(void)
{
    WFb *f;
    int y;
    if (!screen_fb || !ktf_surf) return;
    f = fb_of(screen_fb);
    for (y = 0; y < (int)f->h && y < ktf_surf->h; y++)
        memcpy(ktf_surf->px + y * ktf_surf->w, fb_px(f) + y * (f->bpl / 2), (f->w < (u32)ktf_surf->w ? f->w : (u32)ktf_surf->w) * 2);
    host.dirty = 1;
    if (host.flush) host.flush();
}

static u32 image_create(u32 out, u32 bufh, u32 off, u32 len)
{
    const u8 *d = (const u8 *)wmem_ptr(bufh) + off;
    Surf *s = img_decode(d, len);
    u32 m;
    WImage *im;
    if (!s) { klog("ktf: image decode failed (%u bytes, %02x %02x %02x %02x)", len, d[0], d[1], d[2], d[3]); if (out) *U2P(u32 *, out) = 0; return (u32)-1; }
    m = wmem_alloc(sizeof(WImage));
    im = (WImage *)wmem_ptr(m);
    im->img.w = s->w; im->img.h = s->h; im->img.bpp = 16; im->img.bpl = s->w * 2;
    im->img.buf = wmem_alloc(s->w * s->h * 2 + 4);
    memcpy(wmem_ptr(im->img.buf), s->px, s->w * s->h * 2);
    if (s->a) {
        int i, any = 0;
        for (i = 0; i < s->w * s->h; i++) if (s->a[i] != 255) { any = 1; break; }
        if (any) {
            im->mask.w = s->w; im->mask.h = s->h; im->mask.bpp = 8; im->mask.bpl = s->w;
            im->mask.buf = wmem_alloc(s->w * s->h + 4);
            memcpy(wmem_ptr(im->mask.buf), s->a, s->w * s->h);
        }
    }
    im->buf = bufh; im->offset = off; im->len = len;
    surf_destroy(s);
    if (out) *U2P(u32 *, out) = m;
    return 1;
}

static void image_destroy(u32 h)
{
    WImage *im = (WImage *)wmem_ptr(h);
    if (!im) return;
    wmem_free(im->img.buf);
    if (im->mask.buf) wmem_free(im->mask.buf);
    wmem_free(h);
}

/* ------------------------------------------------------------ files */
typedef struct KFile { int used; char name[160]; u8 *data; u32 len, cap, pos; int mode, dirty; } KFile;
static KFile files[16];

static void save_path(char *out, int max, const char *name)
{
    while (*name == '/') name++;
    snprintf(out, max, "%s/%s", K.game->savedir, name);
}

static void file_flush(KFile *f)
{
    char p[700];
    if (!f->dirty) return;
    save_path(p, sizeof p, f->name);
    pal_save(p, f->data, f->len);
    f->dirty = 0;
}

static int fs_open(const char *name, int mode)
{
    int i;
    KFile *f = NULL;
    u32 len = 0;
    u8 *d;
    for (i = 0; i < 16; i++) if (!files[i].used) { f = &files[i]; break; }
    if (!f) return -1;
    d = (mode & 4) ? NULL : ktf_resource(name, &len);
    if (!d && mode == 1) { klog("ktf: fs open %s: not found", name); return -12; }
    memset(f, 0, sizeof *f);
    f->used = 1;
    snprintf(f->name, sizeof f->name, "%s", name);
    f->data = d; f->len = d ? len : 0; f->cap = f->len;
    f->mode = mode;
    if (!d && mode != 1) f->dirty = 1;
    klog("ktf: fs open %s mode %d -> %d (%u bytes)", name, mode, i + 1, f->len);
    return i + 1;
}

static KFile *fs_get(int fd) { return fd >= 1 && fd <= 16 && files[fd - 1].used ? &files[fd - 1] : NULL; }

/* ------------------------------------------------------------ database */
typedef struct KRec { int id; u32 len; u8 *data; } KRec;
typedef struct KDb { int used; char name[64]; int recsize; KRec *r; int n, cap, next_id; } KDb;
static KDb dbs[8];

static void db_path(char *out, int max, const char *name) { snprintf(out, max, "%s/%s.db", K.game->savedir, name); }

static void db_save(KDb *d)
{
    char p[700];
    u32 total = 8, k = 0;
    u8 *b;
    int i;
    for (i = 0; i < d->n; i++) total += 8 + d->r[i].len;
    b = (u8 *)malloc(total);
    memcpy(b, &d->n, 4); memcpy(b + 4, &d->next_id, 4); k = 8;
    for (i = 0; i < d->n; i++) {
        memcpy(b + k, &d->r[i].id, 4); memcpy(b + k + 4, &d->r[i].len, 4);
        memcpy(b + k + 8, d->r[i].data, d->r[i].len);
        k += 8 + d->r[i].len;
    }
    db_path(p, sizeof p, d->name);
    pal_save(p, b, total);
    free(b);
}

static int db_open(const char *name, int recsize, int create)
{
    char p[700];
    u32 len;
    u8 *b;
    int i;
    KDb *d = NULL;
    for (i = 0; i < 8; i++) if (dbs[i].used && !strcmp(dbs[i].name, name)) return i + 1;
    for (i = 0; i < 8; i++) if (!dbs[i].used) { d = &dbs[i]; break; }
    if (!d) return -1;
    db_path(p, sizeof p, name);
    b = pal_load(p, &len);
    if (!b && !create) return -12;
    memset(d, 0, sizeof *d);
    d->used = 1;
    snprintf(d->name, sizeof d->name, "%s", name);
    d->recsize = recsize;
    d->next_id = 1;
    if (b && len >= 8) {
        u32 k = 8;
        int n;
        memcpy(&n, b, 4); memcpy(&d->next_id, b + 4, 4);
        d->cap = n + 4;
        d->r = (KRec *)calloc(d->cap, sizeof(KRec));
        for (i = 0; i < n && k + 8 <= len; i++) {
            KRec *r = &d->r[d->n++];
            memcpy(&r->id, b + k, 4); memcpy(&r->len, b + k + 4, 4);
            r->data = (u8 *)malloc(r->len + 1);
            memcpy(r->data, b + k + 8, r->len);
            k += 8 + r->len;
        }
    }
    free(b);
    if (!b) db_save(d);
    return (int)(d - dbs) + 1;
}

static KDb *db_get(int id) { return id >= 1 && id <= 8 && dbs[id - 1].used ? &dbs[id - 1] : NULL; }
static KRec *rec_get(KDb *d, int id) { int i; for (i = 0; i < d->n; i++) if (d->r[i].id == id) return &d->r[i]; return NULL; }

/* ------------------------------------------------------------ media */
typedef struct KClip { int used; u8 *data; u32 len; int type, playing; } KClip;
static KClip clips[16];
extern void ktf_sound_play(const u8 *d, u32 len, int loop);
extern void ktf_sound_stop(void);

/* ------------------------------------------------------------ properties */
static const char *sysprop(const char *id)
{
    if (!strcmp(id, "RSSILEVEL")) return "30";
    if (!strcmp(id, "BATTERYLEVEL")) return "100";
    if (!strcmp(id, "PHONEMODEL")) return "SCH-M480";
    if (!strcmp(id, "PHONENUMBER") || !strcmp(id, "MIN")) return K.game && K.game->phone[0] ? K.game->phone : "01012345678";
    if (!strncmp(id, "ANNUN_", 6) || !strcmp(id, "CURRENTCH") || !strcmp(id, "AIRPLANE_MODE") ||
        !strcmp(id, "ROAMING_AREA") || !strcmp(id, "DS_LOCK")) return "0";
    return NULL;
}

/* ------------------------------------------------------------ dispatch */
#define S(i) ((s32)a[i])
#define PTR(t, i) U2P(t, a[i])

static u64 knl(int i, u32 *a)
{
    switch (i) {
    case 0: { char b[512]; fmt_guest(b, sizeof b, PTR(const char *, 0), a + 1, 8); klog("printk: %s", b); return 0; }
    case 1: { char b[1024]; int n = fmt_guest(b, sizeof b, PTR(const char *, 1), a + 2, 10); strcpy(PTR(char *, 0), b); return (u32)n; }
    case 2: {          /* getExecNames(name, a, b, out, outlen): installed path of the program */
        char *o = PTR(char *, 3);
        int max = (int)a[4];
        if (!o || max <= 0) return (u32)-1;
        snprintf(o, max, "/user/app/%s/%s.jar", K.game->aid, K.game->aid);
        return (u32)strlen(o);
    }
    case 7: klog("ktf: MC_knlExit(%d)", S(0)); L.quit = 1; return 0;
    case 9: return 1;
    case 13: return 0xFF;        /* access level: full privilege bits (games check 0xBC) */
    case 14: { char *o = PTR(char *, 0); snprintf(o, S(1), "%s", K.game->aid); return (u32)strlen(o); }
    case 20: return wmem_alloc(a[0]);
    case 21: return wmem_alloc(a[0]);
    case 22: wmem_free(a[0]); return a[0];
    case 23: return 16u << 20;
    case 24: return (16u << 20) - mem_used;
    case 25: { KTimer *t = timer_get(a[0], 1); if (t) { t->cb = a[1]; t->active = 0; } return 0; }
    case 26: {
        KTimer *t = timer_get(a[0], 1);
        if (!t) return (u32)-1;
        t->due = pal_ms() + a[1];
        t->param = a[3];
        t->active = 1;
        return 0;
    }
    case 27: { KTimer *t = timer_get(a[0], 0); if (t) t->active = 0; return 0; }
    case 28: { s64 t = pal_time_ms() + ktf_time_bias; return (u64)t; }
    case 29: {
        const char *v = sysprop(PTR(const char *, 0));
        klog("ktf: getSystemProperty(%s) = %s", PTR(const char *, 0), v ? v : "-");
        if (!v) return (u32)-9;
        if (strlen(v) + 1 > a[2]) return (u32)-18;
        strcpy(PTR(char *, 1), v);
        return 0;
    }
    case 30: return 0;
    case 31: {
        u32 len = 0;
        u8 *d = ktf_resource(PTR(const char *, 0), &len);
        if (!d) { klog("ktf: resource %s not found", PTR(const char *, 0)); if (a[1]) *PTR(u32 *, 1) = 0; return (u32)-12; }
        free(d);
        if (a[1]) *PTR(u32 *, 1) = len;
        return P2U(strdup(PTR(const char *, 0)));
    }
    case 32: {
        u32 len = 0;
        u8 *d;
        if ((s32)a[0] <= 0) return (u32)-9;
        d = ktf_resource(PTR(const char *, 0), &len);
        if (!d) return (u32)-12;
        if (len > a[2]) { free(d); return (u32)-1; }
        memcpy(wmem_ptr(a[1]), d, len);
        free(d);
        return 0;
    }
    case 33: return interfaces();
    case 46: return 0;
    case 63: return 0x0201;
    }
    klog("ktf: TODO knl.%s(%x, %x, %x, %x)", knl_names[i], a[0], a[1], a[2], a[3]);
    return 0;
}

static u64 grp(int i, u32 *a)
{
    switch (i) {
    case 0: {          /* getImageProperty(img, prop) */
        WImage *im = (WImage *)wmem_ptr(a[0]);
        if (!im) return 0;
        switch (a[1]) { case 4: return im->img.w; case 5: return im->img.h; case 0: return im->img.bpp; }
        klog("ktf: getImageProperty %d", a[1]);
        return 0;
    }
    case 1: return a[0];
    case 2: return wfb_screen();
    case 3: if (a[0]) { wmem_free(fb_of(a[0])->buf); wmem_free(a[0]); } return 0;
    case 4: return fb_new(S(0), S(1));
    case 5: memset(PTR(void *, 0), 0, sizeof(GCtx)); return 0;
    case 6: {
        GCtx *g = PTR(GCtx *, 0);
        u32 v = a[2];
        switch (a[1]) {
        case 0: if (!v) g->mask &= ~1u; else { s32 *c = U2P(s32 *, v); int k; for (k = 0; k < 4; k++) g->clip[k] = (u16)c[k]; g->mask |= 1; } break;
        case 1: g->fg = v; break;
        case 2: g->bg = v; break;
        case 3: g->trans = v; break;
        case 4: g->alpha = v; break;
        case 5: g->pixop = v; break;
        case 6: g->param1 = v; break;
        case 7: g->font = v; break;
        case 8: g->style = v; break;
        case 10: { s32 *c = U2P(s32 *, v); g->off[0] = (u16)c[0]; g->off[1] = (u16)c[1]; break; }
        default: break;
        }
        if (a[1] < 12) g->mask |= (a[1] ? (1u << a[1]) : 0);
        return 0;
    }
    case 7: {
        GCtx *g = PTR(GCtx *, 0);
        u32 *o = PTR(u32 *, 2);
        switch (a[1]) {
        case 0: { int k; for (k = 0; k < 4; k++) o[k] = (u32)(s32)(s16)g->clip[k]; break; }
        case 1: *o = g->fg; break;
        case 2: *o = g->bg; break;
        case 3: *o = g->trans; break;
        case 4: *o = g->alpha; break;
        case 5: *o = g->pixop; break;
        case 6: *o = g->param1; break;
        case 7: *o = g->font; break;
        case 8: *o = g->style; break;
        case 10: o[0] = (u32)(s32)(s16)g->off[0]; o[1] = (u32)(s32)(s16)g->off[1]; break;
        }
        return 0;
    }
    case 8: { GCtx *g = PTR(GCtx *, 3); g_plot(fb_of(a[0]), g, S(1), S(2), (u16)g->fg); return 0; }
    case 9: { GCtx *g = PTR(GCtx *, 5); g_drawline(fb_of(a[0]), g, S(1), S(2), S(3), S(4), (u16)g->fg); return 0; }
    case 10: {
        GCtx *g = PTR(GCtx *, 5);
        WFb *f = fb_of(a[0]);
        int x = S(1), y = S(2), w = S(3), h = S(4);
        u16 c = (u16)g->fg;
        if (w < 0 || h < 0) return 0;
        g_drawline(f, g, x, y, x + w, y, c); g_drawline(f, g, x, y + h, x + w, y + h, c);
        g_drawline(f, g, x, y, x, y + h, c); g_drawline(f, g, x + w, y, x + w, y + h, c);
        return 0;
    }
    case 11: { GCtx *g = PTR(GCtx *, 5); if (S(3) > 0 && S(4) > 0) g_fillrect(fb_of(a[0]), g, S(1), S(2), S(3), S(4), (u16)g->fg); return 0; }
    case 12: {         /* copyFrameBuffer(dst, dx, dy, w, h, src, sx, sy, gctx) */
        GCtx *g = PTR(GCtx *, 8);
        g_blit_fb(fb_of(a[0]), g, S(1), S(2), S(3), S(4), fb_of(a[5]), NULL, 0, S(6), S(7), g && (g->mask & 8));
        return 0;
    }
    case 13: {         /* drawImage(dst, dx, dy, w, h, img, sx, sy, gctx) */
        GCtx *g = PTR(GCtx *, 8);
        WImage *im = (WImage *)wmem_ptr(a[5]);
        if (!im) return 0;
        g_blit_fb(fb_of(a[0]), g, S(1), S(2), S(3), S(4), &im->img, im->mask.buf ? (const u8 *)wmem_ptr(im->mask.buf) : NULL,
                  (int)im->mask.bpl, S(6), S(7), g && (g->mask & 8));
        return 0;
    }
    case 14: {         /* copyArea(dst, dx, dy, w, h, x, y, gctx) */
        WFb *f = fb_of(a[0]);
        g_blit_fb(f, PTR(GCtx *, 7), S(1), S(2), S(3), S(4), f, NULL, 0, S(5), S(6), 0);
        return 0;
    }
    case 17: {         /* drawString(dst, x, y, str, len, gctx) */
        u16 t[512];
        int n = text_u16(PTR(const u8 *, 3), S(4), t, 511);
        g_string(fb_of(a[0]), PTR(GCtx *, 5), S(1), S(2), t, n);
        return 0;
    }
    case 18: {         /* drawUnicodeString(dst, x, y, str, len, gctx) */
        const u16 *s = PTR(const u16 *, 3);
        int n = S(4);
        if (n < 0) { n = 0; while (s[n]) n++; }
        g_string(fb_of(a[0]), PTR(GCtx *, 5), S(1), S(2), s, n);
        return 0;
    }
    case 21: if (a[1] == screen_fb || !a[1]) ktf_screen_present(); return 0;
    case 22: return RGB565(a[0], a[1], a[2]);
    case 23: {
        u32 p = a[0];
        *PTR(s32 *, 1) = (s32)((p >> 11) & 31) << 3;
        *PTR(s32 *, 2) = (s32)((p >> 5) & 63) << 2;
        *PTR(s32 *, 3) = (s32)(p & 31) << 3;
        return p;
    }
    case 24: {
        u32 *o = PTR(u32 *, 1);
        o[0] = 16; o[1] = 16; o[2] = L.w; o[3] = L.h; o[4] = L.w * 2; o[5] = 1; o[6] = 0xf800; o[7] = 0x1f; o[8] = 0x7e0;
        return 1;
    }
    case 25: L.repaint = 1; return 0;
    case 26: return (u32)(a[1] & 0xff ? a[1] : 12);
    case 27: return (u32)font_height(font_px(a[0]) << 4);
    case 28: return (u32)font_ascent(font_px(a[0]) << 4);
    case 29: return (u32)(font_height(font_px(a[0]) << 4) - font_ascent(font_px(a[0]) << 4));
    case 30: { u16 t[512]; int n = text_u16(PTR(const u8 *, 1), S(2), t, 511); return (u32)g_text_width(t, n, font_px(a[0]) << 4); }
    case 31: { const u16 *s = PTR(const u16 *, 1); int n = S(2); if (n < 0) { n = 0; while (s[n]) n++; } return (u32)g_text_width(s, n, font_px(a[0]) << 4); }
    case 32: return image_create(a[0], a[1], a[2], a[3]);
    case 33: image_destroy(a[0]); return 0;
    case 34: return 1;
    case 36: klog("ktf: postEvent(%d, %d, %d, %d)", S(0), S(1), S(2), S(3)); return 0;
    }
    klog("ktf: TODO grp.%s(%x, %x, %x, %x, %x, %x)", grp_names[i] ? grp_names[i] : "?", a[0], a[1], a[2], a[3], a[4], a[5]);
    return 0;
}

static u64 fs(int i, u32 *a)
{
    switch (i) {
    case 0: return (u32)fs_open(PTR(const char *, 0), S(1));
    case 1: {
        KFile *f = fs_get(S(0));
        int n = S(2);
        if (!f) return (u32)-2;
        if (f->pos >= f->len) return (u32)-23;
        if ((u32)n > f->len - f->pos) n = (int)(f->len - f->pos);
        memcpy(PTR(void *, 1), f->data + f->pos, n);
        f->pos += n;
        return (u32)n;
    }
    case 2: {
        KFile *f = fs_get(S(0));
        u32 n = a[2];
        if (!f) return (u32)-2;
        if (f->pos + n > f->cap) {
            f->cap = (f->pos + n) * 2 + 64;
            f->data = (u8 *)realloc(f->data, f->cap);
        }
        memcpy(f->data + f->pos, PTR(void *, 1), n);
        f->pos += n;
        if (f->pos > f->len) f->len = f->pos;
        f->dirty = 1;
        return n;
    }
    case 3: { KFile *f = fs_get(S(0)); if (!f) return (u32)-2; file_flush(f); free(f->data); f->used = 0; return 0; }
    case 4: {
        KFile *f = fs_get(S(0));
        s32 base, p;
        if (!f) return (u32)-2;
        base = a[2] == 0 ? 0 : a[2] == 1 ? (s32)f->pos : (s32)f->len;
        p = base + S(1);
        if (p < 0) return (u32)-1;
        f->pos = (u32)p;
        return (u32)p;
    }
    case 5: {
        u32 len = 0;
        u8 *d = ktf_resource(PTR(const char *, 0), &len);
        u32 *o = PTR(u32 *, 1);
        if (!d) return (u32)-12;
        free(d);
        o[0] = 0; o[1] = 0; o[2] = len;
        return 0;
    }
    case 6: { char p[700]; save_path(p, sizeof p, PTR(const char *, 0)); pal_remove(p); return 0; }
    case 11: return 16u << 20;
    case 12: return 8u << 20;
    case 15: { KFile *f = fs_get(S(0)); return f ? f->pos : (u32)-2; }
    case 16: { u32 len; u8 *d = ktf_resource(PTR(const char *, 0), &len); if (d) { free(d); return 0; } return (u32)-12; }
    }
    klog("ktf: TODO fs.%s(%x, %x, %x)", fs_names[i], a[0], a[1], a[2]);
    return (u32)-1;
}

static u64 db(int i, u32 *a)
{
    KDb *d;
    KRec *r;
    switch (i) {
    case 0: { int id = db_open(PTR(const char *, 0), S(1), S(2)); klog("ktf: db open %s -> %d", PTR(const char *, 0), id); return (u32)id; }
    case 1: return db_get(S(0)) ? 0 : (u32)-25;
    case 2: { char p[700]; db_path(p, sizeof p, PTR(const char *, 0)); pal_remove(p); return 0; }
    case 3:
        if (!(d = db_get(S(0)))) return (u32)-25;
        if (d->n >= d->cap) { d->cap = d->cap * 2 + 8; d->r = (KRec *)realloc(d->r, d->cap * sizeof(KRec)); }
        r = &d->r[d->n++];
        r->id = d->next_id++;
        r->len = a[2];
        r->data = (u8 *)malloc(r->len + 1);
        memcpy(r->data, PTR(void *, 1), r->len);
        db_save(d);
        return (u32)r->id;
    case 4:
        if (!(d = db_get(S(0)))) return (u32)-25;
        if (!(r = rec_get(d, S(1)))) return (u32)-22;
        if (r->len > a[3]) return (u32)-18;
        memcpy(PTR(void *, 2), r->data, r->len);
        return r->len;
    case 5:
        if (!(d = db_get(S(0)))) return (u32)-25;
        if (!(r = rec_get(d, S(1)))) return (u32)-22;
        free(r->data);
        r->len = a[3];
        r->data = (u8 *)malloc(r->len + 1);
        memcpy(r->data, PTR(void *, 2), r->len);
        db_save(d);
        return r->len;
    case 6:
        if (!(d = db_get(S(0)))) return (u32)-25;
        if (!(r = rec_get(d, S(1)))) return (u32)-22;
        free(r->data);
        *r = d->r[--d->n];
        db_save(d);
        return 0;
    case 7: {
        int k, max = S(2) / 4;
        if (!(d = db_get(S(0)))) return (u32)-25;
        for (k = 0; k < d->n && k < max; k++) PTR(s32 *, 1)[k] = d->r[k].id;
        return (u32)k;
    }
    case 9: return 0;
    case 10: return (d = db_get(S(0))) ? (u32)d->n : (u32)-25;
    case 11: return (d = db_get(S(0))) ? (u32)d->recsize : (u32)-25;
    }
    klog("ktf: TODO db.%s(%x, %x, %x)", db_names[i], a[0], a[1], a[2]);
    return (u32)-1;
}

static u64 media(int i, u32 *a)
{
    KClip *c;
    int k;
    switch (i) {
    case 0:            /* clipCreate(type, bufsize, callback) */
        for (k = 0; k < 16; k++) if (!clips[k].used) break;
        if (k == 16) return 0;
        memset(&clips[k], 0, sizeof clips[k]);
        clips[k].used = 1;
        return (u32)(k + 1);
    case 3: if (a[0] >= 1 && a[0] <= 16) { free(clips[a[0] - 1].data); clips[a[0] - 1].used = 0; } return 0;
    case 4:            /* clipPutData(clip, buf, size) */
        if (a[0] < 1 || a[0] > 16) return (u32)-1;
        c = &clips[a[0] - 1];
        free(c->data);
        c->data = (u8 *)malloc(a[2] + 1);
        memcpy(c->data, PTR(void *, 1), a[2]);
        c->len = a[2];
        return a[2];
    case 8:            /* play(clip, repeat) */
        if (a[0] < 1 || a[0] > 16) return (u32)-1;
        c = &clips[a[0] - 1];
        if (c->data && ktf_sound_on) ktf_sound_play(c->data, c->len, (int)a[1]);
        c->playing = 1;
        return 0;
    case 9: case 10: return 0;
    case 11: ktf_sound_stop(); if (a[0] >= 1 && a[0] <= 16) clips[a[0] - 1].playing = 0; return 0;
    case 14: return 3;
    case 15: return 0;
    case 16: return 0;
    case 25: return 3;
    case 26: return 0;
    case 7: return 0;
    case 17: case 18: { const char *e = getenv(i == 17 ? "KTF_M17" : "KTF_M18"); return e ? (u32)strtol(e, NULL, 0) : 0; }
    }
    klog("ktf: TODO media.#%d(%x, %x, %x)", i, a[0], a[1], a[2]);
    return 0;
}

int ktf_trace;
u64 wipic_dispatch(int t, int i, u32 *a)
{
    if (ktf_trace && !(t == T_GRP && (i == 11 || i == 13 || i == 12 || i == 8 || i == 9)) && !(t == T_FS && (i == 1 || i == 4)))
    { extern u32 ktf_last_lr; klog("> %s.%s(%x, %x, %x, %x, %x) from +%x", tname[t], fn_name(t, i), a[0], a[1], a[2], a[3], a[4], ktf_last_lr - P2U(K.image)); }
    switch (t) {
    case T_KNL: return knl(i, a);
    case T_UMEM:
        if (i == 0) { u32 *p = PTR(u32 *, 0); p[0] = a[0] + 8; p[1] = a[0] + a[1]; return 0; }
        if (i == 1) { u32 *p = PTR(u32 *, 0); u32 s = (p[0] + 3) & ~3u; if (a[1] > p[1] - s) return 0; p[0] = s + a[1]; return s; }
        break;
    case T_UTIL:
        if (i <= 1 || i == 2 || i == 3) { u32 v = a[0]; return i == 0 || i == 2 ? ((v >> 24) | ((v >> 8) & 0xff00) | ((v << 8) & 0xff0000) | (v << 24)) : (((v >> 8) & 0xff) | ((v & 0xff) << 8)); }
        break;
    case T_MISC: return 0;
    case T_GRP: return grp(i, a);
    case T_IM: return 0;
    case T_DB: return db(i, a);
    case T_FS: return fs(i, a);
    case T_MEDIA: return media(i, a);
    case T_NET: return (u32)-1;
    case T_I12: if (i == 1) { ktf_screen_present(); return 0; } return 0;
    }
    klog("ktf: TODO %s.%s(%x, %x, %x, %x)", tname[t], fn_name(t, i), a[0], a[1], a[2], a[3]);
    return 0;
}

void wipic_reset(void)
{
    int i;
    knl_iface = umem_iface = all_ifaces = incmem_iface = 0;
    screen_fb = 0;
    memset(timers, 0, sizeof timers);
    for (i = 0; i < 16; i++) if (files[i].used) { free(files[i].data); files[i].used = 0; }
    memset(dbs, 0, sizeof dbs);
    memset(clips, 0, sizeof clips);
    mem_used = 0;
}
