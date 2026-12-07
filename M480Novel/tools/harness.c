/* Linux 미리보기: 엔진을 돌리며 화면을 PPM + 글자 기록으로 저장 (tools/compose.py 가 PNG 로 합성)
   사용: harness <게임폴더/> <명령파일>   명령: k 키이름 | t x y | w 틱수 | s 이름 */
#include "../src/nv.h"
#include <stdio.h>
#include <stdlib.h>
#include <locale.h>
#include <sys/stat.h>
#include <dirent.h>
#include <time.h>

static u16 fb[GWMAX * GHMAX];
static FILE *tlog;
static char base[512];

static void w2u(const wchar_t *w, char *o, int max)
{
    int i = 0;
    for (; *w && i < max - 4; w++) {
        u32 c = (u32)*w;
        if (c == '\\') c = '/';
        if (c < 0x80) o[i++] = (char)c;
        else if (c < 0x800) { o[i++] = (char)(0xC0 | (c >> 6)); o[i++] = (char)(0x80 | (c & 63)); }
        else { o[i++] = (char)(0xE0 | (c >> 12)); o[i++] = (char)(0x80 | ((c >> 6) & 63)); o[i++] = (char)(0x80 | (c & 63)); }
    }
    o[i] = 0;
}
static int cw(wchar_t c, int fl) { int s = (fl & T_BIG) ? 20 : (fl & T_MID) ? 15 : 12; return c >= 0x1100 ? s : (c == ' ' ? s / 3 : s * 55 / 100); }
int plat_text_w(const wchar_t *s, int n, int fl) { int w = 0, i; if (n < 0) n = (int)wcslen(s); for (i = 0; i < n; i++) w += cw(s[i], fl); return w; }
int plat_font_h(int fl) { return (fl & T_BIG) ? 20 : (fl & T_MID) ? 15 : 12; }
void plat_text(int x, int y, const wchar_t *s, int n, u16 c, int fl)
{
    char u[1024];
    wchar_t t[400];
    int w;
    if (n < 0) n = (int)wcslen(s);
    if (n > 399) n = 399;
    wmemcpy(t, s, n); t[n] = 0;
    w = plat_text_w(t, n, fl);
    if (fl & T_CENTER) x -= w / 2; else if (fl & T_RIGHT) x -= w;
    if (!tlog) return;
    w2u(t, u, 1024);
    fprintf(tlog, "%d %d %d %d %s\n", x, y, c, fl & ~(T_CENTER | T_RIGHT), u);
}
int plat_mb2w(const u8 *s, int n, wchar_t *out, int max) { int i; for (i = 0; i < n && i < max - 1; i++) out[i] = s[i]; out[i] = 0; return i; }
void plat_exedir(wchar_t *out) { mbstowcs(out, base, 260); }
int plat_storage_roots(wchar_t r[][64], int m) { (void)r; (void)m; return 0; }
void *plat_fopen(const wchar_t *p) { char u[1024]; w2u(p, u, 1024); return fopen(u, "rb"); }
void *plat_fcreate(const wchar_t *p) { char u[1024]; w2u(p, u, 1024); return fopen(u, "wb"); }
int plat_fread(void *f, void *b, int n) { return (int)fread(b, 1, n, (FILE *)f); }
int plat_fwrite(void *f, const void *b, int n) { return (int)fwrite(b, 1, n, (FILE *)f); }
int plat_fseek(void *f, long o) { return fseek((FILE *)f, o, SEEK_SET) == 0; }
long plat_fsize(void *f) { long p = ftell((FILE *)f), s; fseek((FILE *)f, 0, SEEK_END); s = ftell((FILE *)f); fseek((FILE *)f, p, SEEK_SET); return s; }
void plat_fclose(void *f) { fclose((FILE *)f); }
int plat_fstat(const wchar_t *p, u32 *sz, u32 *mt) { char u[1024]; struct stat st; w2u(p, u, 1024); if (stat(u, &st) || S_ISDIR(st.st_mode)) return 0; *sz = (u32)st.st_size; *mt = (u32)st.st_mtime; return 1; }
void plat_mkdir(const wchar_t *p) { char u[1024]; w2u(p, u, 1024); mkdir(u, 0755); }
void plat_delete(const wchar_t *p) { char u[1024]; w2u(p, u, 1024); remove(u); }
int plat_listdir(const wchar_t *d, int dirs, void (*cb)(const wchar_t *, void *), void *ud)
{
    char u[1024]; DIR *dd; struct dirent *e; int n = 0;
    w2u(d, u, 1024);
    dd = opendir(u);
    if (!dd) return 0;
    while ((e = readdir(dd))) {
        char p[1200]; struct stat st; wchar_t w[260];
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s", u, e->d_name);
        if (stat(p, &st)) continue;
        if ((S_ISDIR(st.st_mode) != 0) != (dirs != 0)) continue;
        mbstowcs(w, e->d_name, 260);
        cb(w, ud); n++;
    }
    closedir(dd);
    return n;
}
int plat_keydown(int vk) { (void)vk; return 0; }
u32 plat_ms(void) { return (u32)(clock() * 1000 / CLOCKS_PER_SEC); }
void plat_log(const char *s) { fprintf(stderr, "[log] %s\n", s); }
void plat_audio_lock(void) {}
void plat_audio_unlock(void) {}

static int shot;
static void snap(const char *name)
{
    char p[256]; FILE *f; int i;
    sprintf(p, "/tmp/nvshots/%02d_%s.txt", shot, name);
    tlog = fopen(p, "w");
    nv_render();
    fclose(tlog); tlog = 0;
    sprintf(p, "/tmp/nvshots/%02d_%s.ppm", shot, name);
    f = fopen(p, "wb");
    fprintf(f, "P6 %d %d 255\n", GW, GH);
    for (i = 0; i < GW * GH; i++) {
        unsigned char c[3] = { (unsigned char)(((fb[i] >> 11) & 31) << 3), (unsigned char)(((fb[i] >> 5) & 63) << 2), (unsigned char)((fb[i] & 31) << 3) };
        fwrite(c, 1, 3, f);
    }
    fclose(f);
    shot++;
}
static short ab[2048];
extern int mode;
static int lastmode;
static void ticks(int n) { while (n--) { nv_tick(); nv_tick(); audio_mix(ab, 1102); if (getenv("TRACE") && mode != lastmode) { fprintf(stderr, "mode %d -> %d\n", lastmode, mode); lastmode = mode; } } nv_render(); }
static int keyname(const char *s)
{
    static const char *nm[] = { "", "UP", "DOWN", "LEFT", "RIGHT", "OK", "BACK", "MENU", "SOFTL", "SOFTR", "AUTO", "SKIP", "LOG", "HIDE", "SAVE", "LOAD" };
    int i;
    for (i = 1; i < 16; i++) if (!strcmp(s, nm[i])) return i;
    if (s[0] >= '1' && s[0] <= '8' && !s[1]) return s[0];
    return 0;
}
int main(int argc, char **argv)
{
    FILE *cf;
    char line[256];
    setlocale(LC_ALL, "C.UTF-8");
    if (argc < 3) return 1;
    snprintf(base, sizeof base, "%s", argv[1]);
    if (getenv("GW")) GW = atoi(getenv("GW"));
    nv_init(GW, getenv("GH") ? atoi(getenv("GH")) : 320, fb, 777);
    cf = fopen(argv[2], "r");
    while (fgets(line, sizeof line, cf)) {
        char a[64] = "", b[64] = "";
        int x, y;
        if (line[0] == 'k' && sscanf(line + 2, "%63s", a) == 1) { int k = keyname(a); if (!k) fprintf(stderr, "bad key %s\n", a); nv_key(k); ticks(1); }
        else if (line[0] == 't' && sscanf(line + 2, "%d %d", &x, &y) == 2) { nv_touch(x, y, 0); ticks(1); nv_touch(x, y, 2); ticks(1); }
        else if (line[0] == 'R' && sscanf(line + 2, "%d", &x) == 1) { clock_t c0 = clock(); int q; for (q = 0; q < x; q++) nv_render(); fprintf(stderr, "RENDER %.3f ms\n", (clock() - c0) * 1000.0 / CLOCKS_PER_SEC / x); }
        else if (line[0] == 'D' && sscanf(line + 2, "%d %d", &x, &y) == 2) { fprintf(stderr, "TOUCH D %d %d mode %d\n", x, y, mode); nv_touch(x, y, 0); ticks(1); }   /* 누르고 있기 */
        else if (line[0] == 'U' && sscanf(line + 2, "%d %d", &x, &y) == 2) { nv_touch(x, y, 2); ticks(1); }   /* 떼기 */
        else if (line[0] == 'w' && sscanf(line + 2, "%d", &x) == 1) ticks(x);
        else if (line[0] == 's' && sscanf(line + 2, "%63s", b) == 1) { snap(b);
#ifdef RPGDBG
            { extern void rpg_dbgpos(void); rpg_dbgpos(); }
#endif
        }
#ifdef RPGDBG
        else if (line[0] == 'a' && sscanf(line + 2, "%d %d", &x, &y) == 2) {
            extern int rpg_autokey(void); int i, lm = -1;
            for (i = 0; i < x; i++) {
                extern int battle_autokey(void); int k = (mode == M_WORLD || mode == M_FIELD) ? rpg_autokey() : mode == M_BATTLE ? battle_autokey() : K_OK;
                if (mode != lm) { fprintf(stderr, "AUTO %d mode %d\n", i, mode); lm = mode; }
                if (k > 0) nv_key(k);
                ticks(mode == M_FIELD ? 1 : 3);
                if (y && i % y == 0) { char nm[32]; snprintf(nm, 32, "auto%05d", i / y); snap(nm); }
                { static int bn, lh; extern int battle_hits(void); if (mode == M_BATTLE) { if (battle_hits() != lh) { lh = battle_hits(); bn = 0; } if (++bn == 20000) { extern void battle_dbg(void); battle_dbg(); snap("bstuck"); break; } } else bn = 0; }
                if (nv_wants_quit()) break;
            }
        }
#endif
        if (nv_wants_quit()) break;
    }
    return 0;
}
