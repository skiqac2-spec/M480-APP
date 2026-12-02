/* hls.c - HLS(m3u8) 재생목록 읽기 */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "hls.h"

static char *sdup(const char *s, int n)
{
    char *p = (char *)malloc((size_t)n + 1);
    if (!p) return NULL;
    memcpy(p, s, (size_t)n);
    p[n] = 0;
    return p;
}

char *url_join(const char *base, const char *ref)
{
    const char *p;
    int n;
    char *out;
    if (!ref) return NULL;
    if (strstr(ref, "://")) return sdup(ref, (int)strlen(ref));
    if (!base) return sdup(ref, (int)strlen(ref));
    if (ref[0] == '/' && ref[1] == '/') {           /* //host/path */
        p = strstr(base, "://");
        n = p ? (int)(p - base) + 1 : 0;
        out = (char *)malloc((size_t)n + strlen(ref) + 1);
        if (!out) return NULL;
        memcpy(out, base, (size_t)n);
        strcpy(out + n, ref);
        return out;
    }
    if (ref[0] == '/') {                            /* /path */
        p = strstr(base, "://");
        p = p ? strchr(p + 3, '/') : NULL;
        n = p ? (int)(p - base) : (int)strlen(base);
    } else {                                        /* 상대 경로: 마지막 / 까지 (쿼리 제외) */
        const char *q = strchr(base, '?');
        const char *s = strstr(base, "://");
        n = q ? (int)(q - base) : (int)strlen(base);
        while (n > 0 && base[n - 1] != '/') n--;
        if (s && n <= (int)(s - base) + 3) {        /* 경로가 없는 주소 */
            n = q ? (int)(q - base) : (int)strlen(base);
            out = (char *)malloc((size_t)n + strlen(ref) + 2);
            if (!out) return NULL;
            memcpy(out, base, (size_t)n);
            out[n] = '/';
            strcpy(out + n + 1, ref);
            return out;
        }
    }
    out = (char *)malloc((size_t)n + strlen(ref) + 1);
    if (!out) return NULL;
    memcpy(out, base, (size_t)n);
    strcpy(out + n, ref);
    return out;
}

/* 속성 값 찾기: KEY=value 또는 KEY="value" */
static int attr(const char *line, const char *key, char *out, int outlen)
{
    const char *p = line;
    int kl = (int)strlen(key);
    while ((p = strstr(p, key)) != NULL) {
        if ((p == line || p[-1] == ',' || p[-1] == ':') && p[kl] == '=') {
            const char *v = p + kl + 1, *e;
            int n;
            if (*v == '"') { v++; e = strchr(v, '"'); if (!e) e = v + strlen(v); }
            else { e = v; while (*e && *e != ',' && *e != '\r' && *e != '\n') e++; }
            n = (int)(e - v);
            if (n >= outlen) n = outlen - 1;
            memcpy(out, v, (size_t)n);
            out[n] = 0;
            return 1;
        }
        p += kl;
    }
    return 0;
}

static int parse_ms(const char *s)
{
    /* "3.989" → 3989 (부동소수점 없이) */
    long whole = 0, frac = 0, div = 1;
    while (*s >= '0' && *s <= '9') whole = whole * 10 + (*s++ - '0');
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9' && div < 1000) { frac = frac * 10 + (*s++ - '0'); div *= 10; }
    }
    return (int)(whole * 1000 + frac * 1000 / div);
}

int hls_parse(const char *text, const char *base, HlsList *l)
{
    const char *p = text;
    int pendingDur = -1, pendingVar = 0, gotHeader = 0;
    HlsVar pv;
    memset(l, 0, sizeof *l);
    memset(&pv, 0, sizeof pv);
    l->targetMs = 4000;
    if (text[0] == (char)0xEF && text[1] == (char)0xBB && text[2] == (char)0xBF) p += 3;
    while (*p) {
        const char *e = p;
        char line[2048];
        int n;
        while (*e && *e != '\n' && *e != '\r') e++;
        n = (int)(e - p);
        if (n >= (int)sizeof line) n = (int)sizeof line - 1;
        memcpy(line, p, (size_t)n);
        line[n] = 0;
        while (n > 0 && (line[n - 1] == ' ' || line[n - 1] == '\t')) line[--n] = 0;
        p = e;
        while (*p == '\r' || *p == '\n') p++;
        if (!n) continue;
        if (!strncmp(line, "#EXTM3U", 7)) { gotHeader = 1; continue; }
        if (!strncmp(line, "#EXT-X-STREAM-INF:", 18)) {
            char v[256];
            memset(&pv, 0, sizeof pv);
            if (attr(line + 18, "BANDWIDTH", v, sizeof v)) pv.bw = atol(v);
            if (attr(line + 18, "CODECS", v, sizeof v)) pv.video = strstr(v, "avc1") || strstr(v, "hvc1") || strstr(v, "hev1");
            if (attr(line + 18, "RESOLUTION", v, sizeof v)) {
                pv.width = atoi(v);
                if (strchr(v, 'x')) pv.height = atoi(strchr(v, 'x') + 1);
                pv.video = 1;
            }
            pendingVar = 1;
            l->master = 1;
            continue;
        }
        if (!strncmp(line, "#EXT-X-MEDIA:", 13)) {
            char t[32], u[1024];
            if (attr(line + 13, "TYPE", t, sizeof t) && !strcmp(t, "AUDIO") && attr(line + 13, "URI", u, sizeof u) && !l->audioUri)
                l->audioUri = url_join(base, u);
            continue;
        }
        if (!strncmp(line, "#EXT-X-MEDIA-SEQUENCE:", 22)) { l->seq = atol(line + 22); continue; }
        if (!strncmp(line, "#EXT-X-TARGETDURATION:", 22)) { l->targetMs = parse_ms(line + 22); continue; }
        if (!strncmp(line, "#EXT-X-ENDLIST", 14)) { l->endlist = 1; continue; }
        if (!strncmp(line, "#EXT-X-KEY:", 11)) { if (!strstr(line, "METHOD=NONE")) l->encrypted = 1; continue; }
        if (!strncmp(line, "#EXTINF:", 8)) { pendingDur = parse_ms(line + 8); continue; }
        if (line[0] == '#') continue;
        /* 주소 줄 */
        if (pendingVar) {
            if (l->nvar < HLS_MAXVAR) {
                pv.uri = url_join(base, line);
                l->var[l->nvar++] = pv;
            }
            pendingVar = 0;
        } else {
            HlsSeg *s;
            if (l->nseg >= HLS_MAXSEG) {         /* 오래된 것부터 버림 */
                free(l->seg[0].uri);
                memmove(l->seg, l->seg + 1, sizeof(HlsSeg) * (HLS_MAXSEG - 1));
                l->nseg--;
                l->seq++;
            }
            s = &l->seg[l->nseg++];
            s->uri = url_join(base, line);
            s->durMs = pendingDur >= 0 ? pendingDur : l->targetMs;
        }
        pendingDur = -1;
    }
    return gotHeader && (l->nvar > 0 || l->nseg > 0);
}

void hls_free(HlsList *l)
{
    int i;
    for (i = 0; i < l->nvar; i++) free(l->var[i].uri);
    for (i = 0; i < l->nseg; i++) free(l->seg[i].uri);
    free(l->audioUri);
    memset(l, 0, sizeof *l);
}

int hls_pick_audio(const HlsList *l, long maxbw)
{
    int i, best = -1, anyAudio = 0;
    for (i = 0; i < l->nvar; i++) if (!l->var[i].video) anyAudio = 1;
    for (i = 0; i < l->nvar; i++) {
        const HlsVar *v = &l->var[i];
        if (anyAudio && v->video) continue;
        if (best < 0) { best = i; continue; }
        if (v->bw <= maxbw && (l->var[best].bw > maxbw || v->bw > l->var[best].bw)) best = i;
        else if (l->var[best].bw > maxbw && v->bw < l->var[best].bw) best = i;
    }
    return best;
}

int hls_pick_video(const HlsList *l, int maxh, long maxbw)
{
    int i, best = -1;
    for (i = 0; i < l->nvar; i++) {
        const HlsVar *v = &l->var[i];
        int h = v->height ? v->height : 240;
        int ok = h <= maxh && (!maxbw || v->bw <= maxbw);
        if (best < 0) { best = i; continue; }
        {
            const HlsVar *b = &l->var[best];
            int bh = b->height ? b->height : 240;
            int bok = bh <= maxh && (!maxbw || b->bw <= maxbw);
            if (ok && (!bok || v->bw > b->bw)) best = i;
            else if (!ok && !bok && v->bw < b->bw) best = i;
        }
    }
    return best;
}
