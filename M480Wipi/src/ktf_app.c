/* KTF native game driver: package loading, startup, event loop */
#include "ktf_wipic.h"
#include "host.h"
#include "audio.h"
#include "zip.h"
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static KtfGame *G;
static jmp_buf top;
static int in_guest, running, failed;
static char fail_msg[256];
static int snd_handle;

void ktf_fatal(const char *msg)
{
    if (msg) { snprintf(fail_msg, sizeof fail_msg, "%s", msg); klog("ktf: FATAL %s", msg); failed = 1; }
    else klog("ktf: program exit");
    L.quit = 1;
    if (in_guest) longjmp(top, 1);
}

/* ------------------------------------------------------------ package */
static char adf[4096];

static const char *adf_get(const char *key)
{
    static char v[512];
    size_t kl = strlen(key);
    const char *p = adf;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p) : strlen(p);
        if (n > kl && !strncmp(p, key, kl) && p[kl] == ':') {
            size_t vl = n - kl - 1;
            if (vl >= sizeof v) vl = sizeof v - 1;
            memcpy(v, p + kl + 1, vl);
            v[vl] = 0;
            while (vl && (v[vl - 1] == '\r' || v[vl - 1] == ' ')) v[--vl] = 0;
            return v;
        }
        if (!e) break;
        p = e + 1;
    }
    return NULL;
}

static void to_utf8(const char *ksc, char *out, int max)
{
    u16 w[256];
    int n = ksc_to_u16((const u8 *)ksc, (int)strlen(ksc), w), i, k = 0;
    for (i = 0; i < n && k < max - 4; i++) {
        u16 c = w[i];
        if (c < 0x80) out[k++] = (char)c;
        else if (c < 0x800) { out[k++] = (char)(0xC0 | (c >> 6)); out[k++] = (char)(0x80 | (c & 63)); }
        else { out[k++] = (char)(0xE0 | (c >> 12)); out[k++] = (char)(0x80 | ((c >> 6) & 63)); out[k++] = (char)(0x80 | (c & 63)); }
    }
    out[k] = 0;
}

const char *ktf_app_property(const char *key)
{
    static char v[512];
    const char *r = adf_get(key);
    if (r) return r;
    if (G && G->jar) {
        u32 len;
        u8 *m = zip_extract((Zip *)G->jar, "META-INF/MANIFEST.MF", &len);
        if (m) {
            char *p = strstr((char *)m, key);
            if (p && p[strlen(key)] == ':') {
                char *e;
                p += strlen(key) + 1;
                while (*p == ' ') p++;
                e = p;
                while (*e && *e != '\r' && *e != '\n') e++;
                snprintf(v, sizeof v, "%.*s", (int)(e - p), p);
                free(m);
                return v;
            }
            free(m);
        }
    }
    return NULL;
}

static int is_dir_path(const char *p)
{
    char t[700];
    void *f;
    snprintf(t, sizeof t, "%s/__adf__", p);
    f = pal_fopen(t, 'r');
    if (f) { pal_fclose(f); return 1; }
    return 0;
}

/* find a file in the package: folder or outer zip (also accepts one sub-folder level in zips) */
static u8 *pkg_file(KtfGame *g, const char *name, u32 *len)
{
    if (g->outer) {
        Zip *z = (Zip *)g->outer;
        int i;
        size_t nl = strlen(name);
        u8 *d = zip_extract(z, name, len);
        if (d) return d;
        for (i = 0; i < z->n; i++) {
            const char *e = z->ents[i].name;
            size_t el = strlen(e);
            if (el > nl && e[el - nl - 1] == '/' && !strcasecmp(e + el - nl, name)) return zip_extract(z, e, len);
        }
        return NULL;
    } else {
        char p[700];
        snprintf(p, sizeof p, "%s/%s", g->datadir, name);
        return pal_load(p, len);
    }
}

int ktf_open(KtfGame *g, const char *path, char *err, int errmax)
{
    u32 len;
    u8 *d;
    char jarname[80];
    Zip *jar;
    int i;
    memset(g, 0, sizeof *g);
    adf[0] = 0;
    if (is_dir_path(path)) snprintf(g->datadir, sizeof g->datadir, "%s", path);
    else {
        d = pal_load(path, &len);
        if (!d || !(g->outer = zip_open_mem(d, len, 1))) { free(d); snprintf(err, errmax, "게임 파일을 열 수 없습니다"); return 0; }
    }
    d = pkg_file(g, "__adf__", &len);
    if (d) { snprintf(adf, sizeof adf, "%.*s", (int)(len < sizeof adf - 1 ? len : sizeof adf - 1), (char *)d); free(d); }
    snprintf(g->aid, sizeof g->aid, "%s", adf_get("AID") ? adf_get("AID") : "game");
    snprintf(jarname, sizeof jarname, "%s.jar", g->aid);
    d = pkg_file(g, jarname, &len);
    if (!d && g->outer) {         /* zip with a single jar of another name */
        Zip *z = (Zip *)g->outer;
        for (i = 0; i < z->n && !d; i++) {
            size_t el = strlen(z->ents[i].name);
            if (el > 4 && !strcasecmp(z->ents[i].name + el - 4, ".jar")) d = zip_extract(z, z->ents[i].name, &len);
        }
    }
    if (!d) { snprintf(err, errmax, "게임 jar 파일(%s)을 찾지 못했습니다", jarname); return 0; }
    jar = zip_open_mem(d, len, 1);
    if (!jar) { free(d); snprintf(err, errmax, "jar 형식 오류"); return 0; }
    g->jar = jar;
    for (i = 0; i < jar->n; i++) {
        if (!strncmp(jar->ents[i].name, "client.bin", 10)) {
            g->bss = (u32)strtoul(jar->ents[i].name + 10, NULL, 10);
            g->client = zip_extract(jar, jar->ents[i].name, &g->client_len);
            break;
        }
    }
    if (!g->client) { snprintf(err, errmax, "client.bin이 없습니다 (KTF C 게임이 아님)"); return 0; }
    snprintf(g->pid, sizeof g->pid, "%s", adf_get("PID") ? adf_get("PID") : g->aid);
    snprintf(g->mclass, sizeof g->mclass, "%s", adf_get("MClass") ? adf_get("MClass") : "Clet");
    if (adf_get("Name")) to_utf8(adf_get("Name"), g->name, sizeof g->name); else snprintf(g->name, sizeof g->name, "%s", g->aid);
    g->scr_w = 240; g->scr_h = 320;
    if (adf_get("DisplaySize")) sscanf(adf_get("DisplaySize"), "%d%*[*xX]%d", &g->scr_w, &g->scr_h);
    /* phone number the game was bought with (license files are tied to it) */
    d = pkg_file(g, "phone.txt", &len);
    if (d) {
        int k = 0;
        for (i = 0; i < (int)len && k < (int)sizeof g->phone - 1; i++) if (d[i] >= '0' && d[i] <= '9') g->phone[k++] = (char)d[i];
        g->phone[k] = 0;
        free(d);
    }
    return 1;
}

void ktf_close(KtfGame *g)
{
    if (g->jar) zip_close((Zip *)g->jar);
    if (g->outer) zip_close((Zip *)g->outer);
    free(g->client);
    g->jar = g->outer = NULL;
    g->client = NULL;
}

void ktf_request_repaint(void) { L.repaint = 1; }

/* ------------------------------------------------------------ sound */
void ktf_sound_play(const u8 *d, u32 len, int loop)
{
    if (snd_handle) { snd_stop(snd_handle); snd_free(snd_handle); snd_handle = 0; }
    snd_handle = snd_load(d, len);
    if (snd_handle) snd_play(snd_handle, loop ? -1 : 1);
}

void ktf_sound_stop(void) { if (snd_handle) snd_stop(snd_handle); }
void ktf_set_sound(int on) { ktf_sound_on = on; if (!on) ktf_sound_stop(); }

/* ------------------------------------------------------------ painting */
void ktf_paint_now(void)
{
    JObj *c;
    if (!L.ncards || L.painting) return;
    c = L.cards[L.ncards - 1];
    L.repaint = 0;
    L.painting = 1;
    L.clip[0] = 0; L.clip[1] = 0; L.clip[2] = L.w; L.clip[3] = L.h;
    if (!L.graphics) L.graphics = jnew(jclass_find("org/kwis/msp/lcdui/Graphics"));
    jcall_virtual(c, "paint", "(Lorg/kwis/msp/lcdui/Graphics;)V", 1, P2U(L.graphics));
    L.painting = 0;
}

/* ------------------------------------------------------------ start / run */
int ktf_start(KtfGame *g, Surf *screen, char *err, int errmax)
{
    JClass *mc;
    JObj *app, *args;
    G = g;
    memset(&K, 0, sizeof K);
    memset(&L, 0, sizeof L);
    K.game = g;
    wipic_reset();
    failed = 0; fail_msg[0] = 0;
    L.w = g->scr_w; L.h = g->scr_h;
    ktf_surf = screen;
    if (!g->phone[0] && g->savedir[0]) {
        char p[700];
        u32 len;
        u8 *d;
        snprintf(p, sizeof p, "%s/phone.txt", g->savedir);
        if ((d = pal_load(p, &len)) != NULL) {
            u32 i;
            int k = 0;
            for (i = 0; i < len && k < (int)sizeof g->phone - 1; i++) if (d[i] >= '0' && d[i] <= '9') g->phone[k++] = (char)d[i];
            g->phone[k] = 0;
            free(d);
        }
    }
    klog("ktf: start %s (aid %s), phone %s", g->name, g->aid, g->phone[0] ? g->phone : "(default)");
    if (!ktf_load_binary(g, err, errmax)) return 0;
    in_guest = 1;
    if (setjmp(top)) {
        in_guest = 0;
        snprintf(err, errmax, "%s", fail_msg[0] ? fail_msg : "게임이 시작 중에 종료되었습니다");
        return 0;
    }
    mc = jclass_find(g->mclass);
    if (!mc) { in_guest = 0; snprintf(err, errmax, "시작 클래스 %s 없음", g->mclass); return 0; }
    app = jnew(mc);
    L.jlet = app;
    jcall_virtual(app, "<init>", "()V", 0);
    L.jlet = app;
    args = jnew_array_of("[Ljava/lang/String;", 0);
    klog("ktf: startApp");
    jcall_virtual(app, "startApp", "([Ljava/lang/String;)V", 1, P2U(args));
    in_guest = 0;
    klog("ktf: started, %d cards", L.ncards);
    running = 1;
    return 1;
}

int ktf_step(void)
{
    if (!running) return 0;
    in_guest = 1;
    if (setjmp(top)) {
        in_guest = 0;
        running = 0;
        return 0;
    }
    ktf_timers_due(pal_ms());
    if (L.repaint) ktf_paint_now();
    in_guest = 0;
    if (L.quit) running = 0;
    return running;
}

int ktf_idle_ms(void) { return L.repaint ? 0 : ktf_next_timer_ms(pal_ms()); }

static int key_code(int pk)
{
    if (pk >= PK_0 && pk <= 9) return '0' + pk;
    switch (pk) {
    case PK_STAR: return '*';
    case PK_POUND: return '#';
    case PK_UP: return -1;
    case PK_DOWN: return -2;
    case PK_LEFT: return -3;
    case PK_RIGHT: return -4;
    case PK_FIRE: return -5;
    case PK_SOFT1: return -6;
    case PK_SOFT2: return -7;
    case PK_CLEAR: return -16;
    case PK_SEND: return -10;
    case PK_END: return -11;
    case PK_VOLUP: return -13;
    case PK_VOLDN: return -14;
    }
    return 0;
}

void ktf_key(int down, int pk)
{
    JObj *c;
    if (!running || !L.ncards) return;
    c = L.cards[L.ncards - 1];
    in_guest = 1;
    if (setjmp(top)) { in_guest = 0; running = 0; return; }
    jcall_virtual(c, "keyNotify", "(II)Z", 2, down == 1 ? 1u : down == 2 ? 3u : 2u, (u32)key_code(pk));
    in_guest = 0;
    if (L.quit) running = 0;
}

void ktf_pointer(int type, int x, int y)
{
    JObj *c;
    if (!running || !L.ncards) return;
    c = L.cards[L.ncards - 1];
    in_guest = 1;
    if (setjmp(top)) { in_guest = 0; running = 0; return; }
    jcall_virtual(c, "pointerNotify", "(III)Z", 3, (u32)type, (u32)x, (u32)y);
    in_guest = 0;
}

void ktf_pause(int paused)
{
    if (!running || !L.jlet) return;
    in_guest = 1;
    if (setjmp(top)) { in_guest = 0; running = 0; return; }
    if (paused) jcall_virtual(L.jlet, "pauseApp", "()V", 0);
    else { jcall_virtual(L.jlet, "resumeApp", "()V", 0); L.repaint = 1; }
    in_guest = 0;
}

void ktf_quit(void)
{
    if (running && L.jlet) {
        in_guest = 1;
        if (!setjmp(top)) jcall_virtual(L.jlet, "destroyApp", "(Z)V", 1, 1);
        in_guest = 0;
    }
    running = 0;
    if (snd_handle) { snd_stop(snd_handle); snd_free(snd_handle); snd_handle = 0; }
}

const char *ktf_fail_message(void) { return fail_msg; }
