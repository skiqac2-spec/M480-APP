/* PC test for KTF native games (build for ARM Linux, run with qemu-arm):
 *   ktf_host <game folder> <seconds> [shot-prefix] [key script]
 * key script: comma separated "ms:key" (press+release), key = 0-9 * # u d l r f s1 s2 c
 * Screenshots are written as <prefix>NNN.ppm every second and at the end. */
#include "../src/ktf.h"
#include "../src/host.h"
#include "../src/audio.h"
#include "../src/pal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

Host host;
void pal_audio_lock(void) {}
void pal_audio_unlock(void) {}

static void shot(Surf *s, const char *path)
{
    FILE *f = fopen(path, "wb");
    int i;
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", s->w, s->h);
    for (i = 0; i < s->w * s->h; i++) {
        u32 c = c888(s->px[i]);
        fputc((c >> 16) & 255, f); fputc((c >> 8) & 255, f); fputc(c & 255, f);
    }
    fclose(f);
}

static int parse_key(const char *k)
{
    if (k[0] >= '0' && k[0] <= '9' && !k[1]) return PK_0 + (k[0] - '0');
    if (!strcmp(k, "*")) return PK_STAR;
    if (!strcmp(k, "#")) return PK_POUND;
    if (!strcmp(k, "u")) return PK_UP;
    if (!strcmp(k, "d")) return PK_DOWN;
    if (!strcmp(k, "l")) return PK_LEFT;
    if (!strcmp(k, "r")) return PK_RIGHT;
    if (!strcmp(k, "f")) return PK_FIRE;
    if (!strcmp(k, "s1")) return PK_SOFT1;
    if (!strcmp(k, "s2")) return PK_SOFT2;
    if (!strcmp(k, "c")) return PK_CLEAR;
    return -1;
}

int main(int argc, char **argv)
{
    static KtfGame g;
    char err[300];
    Surf *scr;
    u32 t0, next_shot = 1000;
    int secs = argc > 2 ? atoi(argv[2]) : 5, n = 0;
    const char *prefix = argc > 3 ? argv[3] : "shot";
    char script[2048] = "";
    int kt[128], kk[128], nk = 0, ki = 0;
    { extern s64 ktf_time_bias; if (getenv("KTF_YEAR")) ktf_time_bias = -(s64)(2026 - atoi(getenv("KTF_YEAR"))) * 365 * 86400000LL; }
    { extern int ktf_trace; ktf_trace = getenv("KTF_TRACE") != NULL; }
    if (argc < 2) { fprintf(stderr, "usage: ktf_host dir secs [prefix] [keys]\n"); return 1; }
    if (argc > 4) {
        char *p;
        snprintf(script, sizeof script, "%s", argv[4]);
        for (p = strtok(script, ","); p && nk < 128; p = strtok(NULL, ",")) {
            char *c = strchr(p, ':');
            if (!c) continue;
            *c = 0;
            kt[nk] = atoi(p); kk[nk] = parse_key(c + 1);
            if (kk[nk] >= 0) nk++;
        }
    }
    if (!ktf_open(&g, argv[1], err, sizeof err)) { fprintf(stderr, "open: %s\n", err); return 1; }
    snprintf(g.savedir, sizeof g.savedir, "/tmp/ktfsave_%s", g.aid);
    pal_mkdir(g.savedir);
    fprintf(stderr, "game: %s aid=%s mclass=%s %dx%d bss=%u\n", g.name, g.aid, g.mclass, g.scr_w, g.scr_h, g.bss);
    scr = surf_alloc(g.scr_w, g.scr_h, 0);
    host.screen = scr;
    if (!ktf_start(&g, scr, err, sizeof err)) { fprintf(stderr, "start: %s\n", err); shot(scr, "fail.ppm"); return 1; }
    if (getenv("KTF_FIND")) {
        extern void ktf_debug_find(u32 off);
        ktf_debug_find((u32)strtoul(getenv("KTF_FIND"), NULL, 16));
    }
    t0 = pal_ms();
    while (pal_ms() - t0 < (u32)secs * 1000) {
        u32 el = pal_ms() - t0;
        int idle;
        while (ki < nk && el >= (u32)kt[ki]) {
            fprintf(stderr, "[key %d at %u]\n", kk[ki], el);
            ktf_key(1, kk[ki]);
            ktf_key(0, kk[ki]);
            ki++;
        }
        if (!ktf_step()) { fprintf(stderr, "game ended\n"); break; }
        if (el >= next_shot) {
            char p[256];
            snprintf(p, sizeof p, "%s%03d.ppm", prefix, n++);
            shot(scr, p);
            next_shot += 1000;
        }
        idle = ktf_idle_ms();
        if (idle > 20) idle = 20;
        if (idle > 0) usleep(idle * 1000);
    }
    if (getenv("KTF_FIND")) {
        extern void ktf_debug_find(u32 off);
        ktf_debug_find((u32)strtoul(getenv("KTF_FIND"), NULL, 16));
    }
    {
        char p[256];
        snprintf(p, sizeof p, "%send.ppm", prefix);
        shot(scr, p);
    }
    return 0;
}
