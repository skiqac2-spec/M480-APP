/* chan.c - 채널 목록과 방송사별 주소 알아내기
 *
 * 방송사 재생 주소에는 몇 시간~며칠 지나면 만료되는 인증값이 붙어 있어서,
 * 재생할 때마다 방송사 공개 웹 플레이어와 같은 방법으로 새 주소를 받아 온다.
 *  - KBS: cfpwwwapi.kbs.co.kr/api/v1/landing/live/channel_code/<코드> (JSON)
 *  - MBC: sminiplay.imbc.com/aacplay.ashx?agent=webapp&channel=<채널> (주소 한 줄)
 *  - SBS: apis.sbs.co.kr/play-api/1.0/livestream/<경로>?protocol=hls&ssl=Y (주소 한 줄)
 *  - 그 밖: 고정 m3u8 주소
 */
#include <stdio.h>
#include "chan.h"
#include "json.h"

static const char g_builtin[] =
    "#ver 1\n"
    "# 그룹|이름|부제|종류|값   (종류: kbs, mbc, sbs, m3u8, adts / TV 채널은 종류 앞에 tv: )\n"
    "KBS|1라디오|뉴스·시사|kbs|21\n"
    "KBS|2라디오 해피FM|가요·생활정보|kbs|22\n"
    "KBS|3라디오 사랑의소리|장애인·소외계층|kbs|23\n"
    "KBS|클래식FM|클래식 음악|kbs|24\n"
    "KBS|쿨FM|가요·팝·예능|kbs|25\n"
    "KBS|한민족방송|남북·해외동포|kbs|26\n"
    "MBC|표준FM|시사·가요|mbc|sfm\n"
    "MBC|FM4U|음악|mbc|mfm\n"
    "MBC|올댓뮤직|음악 (인터넷 전용)|mbc|chm\n"
    "SBS|러브FM|시사·생활|sbs|lovepc/lovefm\n"
    "SBS|파워FM|가요·팝·예능|sbs|powerpc/powerfm\n"
    "EBS|EBS FM|교육·외국어|m3u8|https://ebsonairiosaod.ebs.co.kr/fmradiobandiaod/bandiappaac/playlist.m3u8\n"
    "CBS|표준FM|시사·교양|m3u8|https://m-aac.cbs.co.kr/mweb_cbs981/_definst_/cbs981.stream/playlist.m3u8\n"
    "CBS|음악FM|음악|m3u8|https://m-aac.cbs.co.kr/mweb_cbs939/_definst_/cbs939.stream/playlist.m3u8\n"
    "YTN|YTN 라디오|뉴스|m3u8|https://radiolive.ytn.co.kr/radio/_definst_/20211118_fmlive/playlist.m3u8\n"
    "국악|국악방송|국악|m3u8|https://mgugaklive.nowcdn.co.kr/gugakradio/gugakradio.stream/playlist.m3u8\n"
    "tbn|tbn 대전교통방송|교통정보·음악 (대전)|m3u8|http://radio2.tbn.or.kr:1935/daejeon/myStream/playlist.m3u8\n"
    "tbn|tbn 경인교통방송|교통정보·음악 (경인)|m3u8|http://radio2.tbn.or.kr:1935/gyeongin/myStream/playlist.m3u8\n";

const char *chan_builtin(void) { return g_builtin; }

static int kind_of(const char *s, int *type)
{
    *type = CT_RADIO;
    if (!strncmp(s, "tv:", 3)) { *type = CT_TV; s += 3; }
    if (!strcmp(s, "kbs")) return CK_KBS;
    if (!strcmp(s, "mbc")) return CK_MBC;
    if (!strcmp(s, "sbs")) return CK_SBS;
    if (!strcmp(s, "adts") || !strcmp(s, "aac")) return CK_ADTS;
    if (!strcmp(s, "m3u8") || !strcmp(s, "hls")) return CK_M3U8;
    return -1;
}

static void copy_field(char *dst, int dstlen, const char *s, int n)
{
    while (n > 0 && (*s == ' ' || *s == '\t')) { s++; n--; }
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) n--;
    if (n >= dstlen) n = dstlen - 1;
    memcpy(dst, s, (size_t)n);
    dst[n] = 0;
}

int chan_parse(const char *text, ChanList *out)
{
    const char *p = text;
    out->n = 0;
    out->ver = 0;
    if ((unsigned char)p[0] == 0xEF && (unsigned char)p[1] == 0xBB && (unsigned char)p[2] == 0xBF) p += 3;
    while (*p) {
        const char *e = p, *f[5];
        int fl[5], nf = 0;
        while (*e && *e != '\n' && *e != '\r') e++;
        if (!strncmp(p, "#ver", 4)) out->ver = atoi(p + 4);
        if (*p != '#' && e > p && out->n < MAX_CHAN) {
            const char *s = p;
            while (nf < 5) {
                const char *bar = s;
                while (bar < e && *bar != '|') bar++;
                f[nf] = s;
                fl[nf] = (int)(bar - s);
                nf++;
                if (bar >= e) break;
                s = bar + 1;
                if (nf == 4) { f[4] = s; fl[4] = (int)(e - s); nf = 5; break; }   /* 값에는 | 가 있어도 됨 */
            }
            if (nf == 5) {
                Channel *c = &out->ch[out->n];
                char k[16];
                memset(c, 0, sizeof *c);
                copy_field(c->group, sizeof c->group, f[0], fl[0]);
                copy_field(c->name, sizeof c->name, f[1], fl[1]);
                copy_field(c->sub, sizeof c->sub, f[2], fl[2]);
                copy_field(k, sizeof k, f[3], fl[3]);
                copy_field(c->arg, sizeof c->arg, f[4], fl[4]);
                c->kind = kind_of(k, &c->type);
                if (c->kind >= 0 && c->name[0] && c->arg[0]) out->n++;
            }
        }
        p = e;
        while (*p == '\r' || *p == '\n') p++;
    }
    return out->n;
}

static char *first_line(const RBuf *b)
{
    const char *s = (const char *)b->p;
    int n = 0;
    char *o;
    if (!s) return NULL;
    while (*s == ' ' || *s == '\r' || *s == '\n' || *s == '"') s++;
    while (s[n] && s[n] != '\r' && s[n] != '\n' && s[n] != '"') n++;
    if (n < 8 || strncmp(s, "http", 4)) return NULL;
    o = (char *)malloc((size_t)n + 1);
    memcpy(o, s, (size_t)n);
    o[n] = 0;
    return o;
}

/* KBS: channel_item 중 media_type 이 "radio" 인 것 (없으면 첫 번째).
 * TV 는 해상도가 가장 낮은 것을 쓰기 위해 bitrate 가 가장 낮은 것 */
static char *kbs_pick(const RBuf *b, int tv)
{
    JDoc *doc = json_parse((const char *)b->p, b->len);
    JNode *items, *it;
    const char *best = NULL;
    long bestRate = 0x7FFFFFFF;
    char *o = NULL;
    if (!doc) return NULL;
    items = jget(json_root(doc), "channel_item");
    for (it = items ? items->child : NULL; it; it = it->next) {
        const char *u = jstr(jget(it, "service_url"));
        const char *mt = jstr(jget(it, "media_type"));
        const char *br = jstr(jget(it, "bitrate"));
        if (!u) continue;
        if (!tv) {
            if (mt && !strcmp(mt, "radio")) { best = u; break; }
            if (!best) best = u;
        } else {
            long r = br ? atol(br) : 0;
            if (!r) r = 0x7FFFFFF0;
            if (!best || r < bestRate) { best = u; bestRate = r; }
        }
    }
    if (best) {
        o = (char *)malloc(strlen(best) + 1);
        strcpy(o, best);
    }
    json_free(doc);
    return o;
}

char *chan_resolve(Fetch *f, const Channel *c, char *err, int errlen)
{
    char api[700];
    RBuf b;
    int st;
    char *u = NULL;
    memset(&b, 0, sizeof b);
    switch (c->kind) {
    case CK_M3U8:
    case CK_ADTS:
        u = (char *)malloc(strlen(c->arg) + 1);
        strcpy(u, c->arg);
        return u;
    case CK_KBS:
        snprintf_(api, sizeof api, "https://cfpwwwapi.kbs.co.kr/api/v1/landing/live/channel_code/%s", c->arg);
        break;
    case CK_MBC:
        snprintf_(api, sizeof api, "https://sminiplay.imbc.com/aacplay.ashx?agent=webapp&channel=%s", c->arg);
        break;
    case CK_SBS:
        snprintf_(api, sizeof api, "https://apis.sbs.co.kr/play-api/1.0/livestream/%s?protocol=hls&ssl=Y", c->arg);
        break;
    default:
        snprintf_(err, errlen, "모르는 채널 종류");
        return NULL;
    }
    st = fetch_get(f, api, &b, 256 * 1024, err, errlen);
    if (st != 200) {
        if (st) snprintf_(err, errlen, "방송사 서버 응답 %d", st);
        rb_free(&b);
        return NULL;
    }
    if (c->kind == CK_KBS) u = kbs_pick(&b, c->type == CT_TV);
    else u = first_line(&b);
    if (!u) snprintf_(err, errlen, "방송사에서 재생 주소를 못 받음");
    rb_free(&b);
    return u;
}
