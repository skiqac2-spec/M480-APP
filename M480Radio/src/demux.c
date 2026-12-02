/* demux.c - HLS 조각에서 AAC(ADTS) 프레임 꺼내기
 *  - .aac 조각: ID3 태그(시간 정보) + ADTS 프레임들
 *  - .ts 조각 : MPEG-TS → PAT → PMT → 소리 PID 의 PES → ADTS 프레임들 */
#include <string.h>
#include "demux.h"

void dmx_reset(Demux *d)
{
    memset(d, 0, sizeof *d);
    d->pmtPid = d->aPid = -1;
}

void dmx_discont(Demux *d)
{
    d->alen = 0;
    d->skip = 0;
    d->inPes = 0;
    d->pesLen = d->pesNeed = 0;
}

/* acc 에서 완성된 ADTS 프레임을 꺼내 cb 로 보냄 */
static void extract(Demux *d, DmxFrameCb cb, void *ctx)
{
    int i = 0;
    while (d->alen - i >= 10) {
        const unsigned char *q = d->acc + i;
        if (d->skip > 0) {
            int s = d->alen - i < d->skip ? d->alen - i : (int)d->skip;
            i += s;
            d->skip -= s;
            continue;
        }
        if (q[0] == 'I' && q[1] == 'D' && q[2] == '3' && q[3] < 0xFF && q[4] < 0xFF &&
            !(q[6] & 0x80) && !(q[7] & 0x80) && !(q[8] & 0x80) && !(q[9] & 0x80)) {
            long sz = ((long)q[6] << 21) | ((long)q[7] << 14) | ((long)q[8] << 7) | q[9];
            d->skip = 10 + sz + ((q[5] & 0x10) ? 10 : 0);
            continue;
        }
        if (q[0] == 0xFF && (q[1] & 0xF6) == 0xF0) {
            int flen = ((q[3] & 3) << 11) | (q[4] << 3) | (q[5] >> 5);
            int sr = (q[2] >> 2) & 15;
            if (flen >= 7 && sr < 12) {
                if (d->alen - i < flen) break;          /* 나머지는 다음에 */
                /* 다음 프레임 시작도 맞으면 확실 (끝에 있으면 그냥 믿음) */
                if (d->alen - i >= flen + 2) {
                    const unsigned char *n2 = q + flen;
                    if (!(n2[0] == 0xFF && (n2[1] & 0xF6) == 0xF0) && !(n2[0] == 'I' && n2[1] == 'D')) {
                        i++; d->junk++; continue;
                    }
                }
                cb(ctx, q, flen);
                d->frames++;
                i += flen;
                continue;
            }
        }
        i++;
        d->junk++;
    }
    if (i > 0) {
        memmove(d->acc, d->acc + i, (size_t)(d->alen - i));
        d->alen -= i;
    }
}

static void push(Demux *d, const unsigned char *p, int n, DmxFrameCb cb, void *ctx)
{
    while (n > 0) {
        int room = (int)sizeof d->acc - d->alen, take = n < room ? n : room;
        if (take <= 0) {                     /* 쓰레기로 가득: 버리고 다시 */
            d->alen = 0;
            continue;
        }
        memcpy(d->acc + d->alen, p, (size_t)take);
        d->alen += take;
        p += take;
        n -= take;
        extract(d, cb, ctx);
    }
}

/* PES 데이터 (머리말 포함) */
static void pes_data(Demux *d, const unsigned char *p, int n, int start, DmxFrameCb cb, void *ctx)
{
    if (start) {
        d->inPes = 1;
        d->pesLen = 0;
        d->pesNeed = 9;
    }
    if (!d->inPes) return;
    /* 머리말(9 + 추가 길이)을 다 모을 때까지 */
    while (d->pesNeed > 0 && n > 0) {
        int t = d->pesNeed < n ? d->pesNeed : n;
        if (d->pesLen + t <= (int)sizeof d->pes) memcpy(d->pes + d->pesLen, p, (size_t)t);
        d->pesLen += t;
        d->pesNeed -= t;
        p += t;
        n -= t;
        if (d->pesNeed == 0 && d->pesLen == 9) {
            if (d->pes[0] != 0 || d->pes[1] != 0 || d->pes[2] != 1) { d->inPes = 0; return; }
            d->pesNeed = d->pes[8];          /* PES_header_data_length */
        }
    }
    if (d->pesNeed == 0 && n > 0) push(d, p, n, cb, ctx);
}

static void ts_packet(Demux *d, const unsigned char *t, DmxFrameCb cb, void *ctx)
{
    int pid = ((t[1] & 0x1F) << 8) | t[2];
    int pusi = (t[1] & 0x40) != 0;
    int afc = (t[3] >> 4) & 3;
    int off = 4;
    if (t[1] & 0x80) return;                 /* 오류 표시 */
    if (afc == 0 || afc == 2) return;        /* 데이터 없음 */
    if (afc == 3) { off += 1 + t[4]; if (off >= 188) return; }

    if (pid == 0 && pusi) {                  /* PAT */
        const unsigned char *s = t + off + 1 + t[off];
        int slen, i;
        if (s + 8 > t + 188 || s[0] != 0x00) return;
        slen = ((s[1] & 0x0F) << 8) | s[2];
        for (i = 8; i + 4 <= 3 + slen - 4 && s + i + 4 <= t + 188; i += 4) {
            int prog = (s[i] << 8) | s[i + 1];
            if (prog != 0) { d->pmtPid = ((s[i + 2] & 0x1F) << 8) | s[i + 3]; break; }
        }
        return;
    }
    if (pid == d->pmtPid && pusi) {          /* PMT */
        const unsigned char *s = t + off + 1 + t[off];
        int slen, pil, i, end, found = -1, ftype = 0;
        if (s + 12 > t + 188 || s[0] != 0x02) return;
        slen = ((s[1] & 0x0F) << 8) | s[2];
        pil = ((s[10] & 0x0F) << 8) | s[11];
        i = 12 + pil;
        end = 3 + slen - 4;
        while (i + 5 <= end && s + i + 5 <= t + 188) {
            int st = s[i], epid = ((s[i + 1] & 0x1F) << 8) | s[i + 2];
            int esl = ((s[i + 3] & 0x0F) << 8) | s[i + 4];
            if (found < 0 && st == 0x0F) { found = epid; ftype = st; }           /* ADTS AAC */
            if (found < 0 && (st == 0x11 || st == 0x03 || st == 0x04)) ftype = st;
            i += 5 + esl;
        }
        if (found >= 0) {
            if (found != d->aPid) { d->aPid = found; d->inPes = 0; }
            d->aType = ftype;
            d->unsupported = 0;
        } else if (d->aPid < 0 && ftype) {
            d->unsupported = ftype;          /* LATM / MP3 소리 */
        }
        return;
    }
    if (pid == d->aPid && d->aPid >= 0)
        pes_data(d, t + off, 188 - off, pusi, cb, ctx);
}

void dmx_feed(Demux *d, const unsigned char *p, int n, int segment, DmxFrameCb cb, void *ctx)
{
    if (segment && n >= 188 && p[0] == 0x47 && (n < 376 || p[188] == 0x47)) {
        int i = 0;
        while (i + 188 <= n) {
            if (p[i] != 0x47) {              /* 동기 다시 찾기 */
                i++;
                continue;
            }
            ts_packet(d, p + i, cb, ctx);
            i += 188;
        }
        return;
    }
    push(d, p, n, cb, ctx);
}
