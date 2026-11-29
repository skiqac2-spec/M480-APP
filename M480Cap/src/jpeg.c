/*
 * 작은 JPEG 인코더 (정수 연산만 사용 — 부동소수 없는 ARM에서도 빠르게)
 *  - 입력: RGB565 화면 버퍼 (원본 크기 또는 가로세로 절반으로 줄여서)
 *  - 출력: 기본(baseline) JPEG, 4:2:0, 표준 허프만 표
 *  - DCT: IJG jfdctint (LLM, 13비트 고정소수)
 */
#include <string.h>
#include "jpeg.h"

typedef struct {
    unsigned char *p, *end;
    unsigned int acc;
    int nbits;
    int over;
} BitW;

static const unsigned char zz[64] = {
     0, 1, 8,16, 9, 2, 3,10,17,24,32,25,18,11, 4, 5,
    12,19,26,33,40,48,41,34,27,20,13, 6, 7,14,21,28,
    35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,
    58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63
};

static const unsigned char q_lum[64] = {
    16,11,10,16,24,40,51,61, 12,12,14,19,26,58,60,55,
    14,13,16,24,40,57,69,56, 14,17,22,29,51,87,80,62,
    18,22,37,56,68,109,103,77, 24,35,55,64,81,104,113,92,
    49,64,78,87,103,121,120,101, 72,92,95,98,112,100,103,99
};
static const unsigned char q_chr[64] = {
    17,18,24,47,99,99,99,99, 18,21,26,66,99,99,99,99,
    24,26,56,99,99,99,99,99, 47,66,99,99,99,99,99,99,
    99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99,
    99,99,99,99,99,99,99,99, 99,99,99,99,99,99,99,99
};

static const unsigned char dc_lum_bits[16] = {0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0};
static const unsigned char dc_chr_bits[16] = {0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0};
static const unsigned char dc_vals[12] = {0,1,2,3,4,5,6,7,8,9,10,11};
static const unsigned char ac_lum_bits[16] = {0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,0x7d};
static const unsigned char ac_lum_vals[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};
static const unsigned char ac_chr_bits[16] = {0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,0x77};
static const unsigned char ac_chr_vals[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

typedef struct { unsigned short code[256]; unsigned char len[256]; } Huff;
static Huff h_dcl, h_dcc, h_acl, h_acc;
static int g_tables_ready;

static void build_huff(Huff *h, const unsigned char *bits, const unsigned char *vals)
{
    int i, j, k = 0, code = 0;
    memset(h, 0, sizeof(*h));
    for (i = 0; i < 16; i++) {
        for (j = 0; j < bits[i]; j++) {
            h->code[vals[k]] = (unsigned short)code;
            h->len[vals[k]] = (unsigned char)(i + 1);
            k++; code++;
        }
        code <<= 1;
    }
}

/* 양자화 표 (품질별), 역수 곱셈용 */
typedef struct {
    int quality;
    unsigned char ql[64], qc[64];          /* 지그재그 순서, 파일에 쓰는 값 */
    unsigned int rl[64], rc[64];           /* 자연 순서, 65536/(8q) */
} QSet;
static QSet g_q;

static void make_q(int quality)
{
    int i, s;
    if (g_q.quality == quality) return;
    if (quality < 5) quality = 5;
    if (quality > 98) quality = 98;
    s = quality < 50 ? 5000 / quality : 200 - quality * 2;
    for (i = 0; i < 64; i++) {
        int a = (q_lum[i] * s + 50) / 100, b = (q_chr[i] * s + 50) / 100;
        if (a < 1) a = 1;
        if (a > 255) a = 255;
        if (b < 1) b = 1;
        if (b > 255) b = 255;
        g_q.rl[i] = (65536u + (unsigned)a * 4) / ((unsigned)a * 8);
        g_q.rc[i] = (65536u + (unsigned)b * 4) / ((unsigned)b * 8);
    }
    for (i = 0; i < 64; i++) {
        int a = (q_lum[zz[i]] * s + 50) / 100, b = (q_chr[zz[i]] * s + 50) / 100;
        if (a < 1) a = 1;
        if (a > 255) a = 255;
        if (b < 1) b = 1;
        if (b > 255) b = 255;
        g_q.ql[i] = (unsigned char)a;
        g_q.qc[i] = (unsigned char)b;
    }
    g_q.quality = quality;
}

/* ---------------- 비트 쓰기 ---------------- */
static void put_byte(BitW *w, int b)
{
    if (w->p < w->end) *w->p++ = (unsigned char)b;
    else w->over = 1;
}
static void put_bits(BitW *w, unsigned int v, int n)
{
    w->acc = (w->acc << n) | (v & ((1u << n) - 1));
    w->nbits += n;
    while (w->nbits >= 8) {
        int b = (int)((w->acc >> (w->nbits - 8)) & 0xFF);
        put_byte(w, b);
        if (b == 0xFF) put_byte(w, 0);
        w->nbits -= 8;
    }
}
static void flush_bits(BitW *w)
{
    if (w->nbits > 0) put_bits(w, 0x7F, 8 - w->nbits);
}

/* ---------------- DCT ---------------- */
#define CB 13
#define P1 2
#define DS(x, n) (((x) + (1 << ((n) - 1))) >> (n))
#define F0298 2446
#define F0390 3196
#define F0541 4433
#define F0765 6270
#define F0899 7373
#define F1175 9633
#define F1501 12299
#define F1847 15137
#define F1961 16069
#define F2053 16819
#define F2562 20995
#define F3072 25172

static void fdct(int *d)
{
    int t0, t1, t2, t3, t4, t5, t6, t7, t10, t11, t12, t13, z1, z2, z3, z4, z5;
    int i, *p;
    for (i = 0, p = d; i < 8; i++, p += 8) {
        t0 = p[0] + p[7]; t7 = p[0] - p[7];
        t1 = p[1] + p[6]; t6 = p[1] - p[6];
        t2 = p[2] + p[5]; t5 = p[2] - p[5];
        t3 = p[3] + p[4]; t4 = p[3] - p[4];
        t10 = t0 + t3; t13 = t0 - t3; t11 = t1 + t2; t12 = t1 - t2;
        p[0] = (t10 + t11) << P1;
        p[4] = (t10 - t11) << P1;
        z1 = (t12 + t13) * F0541;
        p[2] = DS(z1 + t13 * F0765, CB - P1);
        p[6] = DS(z1 - t12 * F1847, CB - P1);
        z1 = t4 + t7; z2 = t5 + t6; z3 = t4 + t6; z4 = t5 + t7;
        z5 = (z3 + z4) * F1175;
        t4 *= F0298; t5 *= F2053; t6 *= F3072; t7 *= F1501;
        z1 *= -F0899; z2 *= -F2562; z3 *= -F1961; z4 *= -F0390;
        z3 += z5; z4 += z5;
        p[7] = DS(t4 + z1 + z3, CB - P1);
        p[5] = DS(t5 + z2 + z4, CB - P1);
        p[3] = DS(t6 + z2 + z3, CB - P1);
        p[1] = DS(t7 + z1 + z4, CB - P1);
    }
    for (i = 0, p = d; i < 8; i++, p++) {
        t0 = p[0] + p[56]; t7 = p[0] - p[56];
        t1 = p[8] + p[48]; t6 = p[8] - p[48];
        t2 = p[16] + p[40]; t5 = p[16] - p[40];
        t3 = p[24] + p[32]; t4 = p[24] - p[32];
        t10 = t0 + t3; t13 = t0 - t3; t11 = t1 + t2; t12 = t1 - t2;
        p[0] = DS(t10 + t11, P1);
        p[32] = DS(t10 - t11, P1);
        z1 = (t12 + t13) * F0541;
        p[16] = DS(z1 + t13 * F0765, CB + P1);
        p[48] = DS(z1 - t12 * F1847, CB + P1);
        z1 = t4 + t7; z2 = t5 + t6; z3 = t4 + t6; z4 = t5 + t7;
        z5 = (z3 + z4) * F1175;
        t4 *= F0298; t5 *= F2053; t6 *= F3072; t7 *= F1501;
        z1 *= -F0899; z2 *= -F2562; z3 *= -F1961; z4 *= -F0390;
        z3 += z5; z4 += z5;
        p[56] = DS(t4 + z1 + z3, CB + P1);
        p[40] = DS(t5 + z2 + z4, CB + P1);
        p[24] = DS(t6 + z2 + z3, CB + P1);
        p[8] = DS(t7 + z1 + z4, CB + P1);
    }
}

static int nbits_of(int v)
{
    int n = 0;
    if (v < 0) v = -v;
    while (v) { n++; v >>= 1; }
    return n;
}

/* 블록 하나: DCT → 양자화 → 허프만 */
static void code_block(BitW *w, int *blk, const unsigned int *recip, int *pred, const Huff *dc, const Huff *ac)
{
    int q[64], i, diff, n, run, last = 0;
    fdct(blk);
    for (i = 0; i < 64; i++) {
        int c = blk[zz[i]];
        unsigned int r = recip[zz[i]];
        if (c >= 0) q[i] = (int)(((unsigned)c * r + 32768u) >> 16);
        else q[i] = -(int)(((unsigned)(-c) * r + 32768u) >> 16);
        if (q[i]) last = i;
    }
    diff = q[0] - *pred;
    *pred = q[0];
    n = nbits_of(diff);
    put_bits(w, dc->code[n], dc->len[n]);
    if (n) put_bits(w, diff < 0 ? (unsigned)(diff - 1) : (unsigned)diff, n);
    run = 0;
    for (i = 1; i <= last; i++) {
        int v = q[i];
        if (!v) { run++; continue; }
        while (run >= 16) { put_bits(w, ac->code[0xF0], ac->len[0xF0]); run -= 16; }
        n = nbits_of(v);
        put_bits(w, ac->code[(run << 4) | n], ac->len[(run << 4) | n]);
        put_bits(w, v < 0 ? (unsigned)(v - 1) : (unsigned)v, n);
        run = 0;
    }
    if (last < 63) put_bits(w, ac->code[0], ac->len[0]);
}

/* ---------------- 머리말 ---------------- */
static void put16(BitW *w, int v) { put_byte(w, v >> 8); put_byte(w, v & 0xFF); }

static void put_dht(BitW *w, int cls_id, const unsigned char *bits, const unsigned char *vals, int nv)
{
    int i;
    put_byte(w, 0xFF); put_byte(w, 0xC4);
    put16(w, 2 + 1 + 16 + nv);
    put_byte(w, cls_id);
    for (i = 0; i < 16; i++) put_byte(w, bits[i]);
    for (i = 0; i < nv; i++) put_byte(w, vals[i]);
}

static void write_header(BitW *w, int ow, int oh)
{
    int i;
    put_byte(w, 0xFF); put_byte(w, 0xD8);
    /* JFIF */
    put_byte(w, 0xFF); put_byte(w, 0xE0); put16(w, 16);
    put_byte(w, 'J'); put_byte(w, 'F'); put_byte(w, 'I'); put_byte(w, 'F'); put_byte(w, 0);
    put16(w, 0x0101); put_byte(w, 0); put16(w, 1); put16(w, 1); put_byte(w, 0); put_byte(w, 0);
    /* DQT */
    put_byte(w, 0xFF); put_byte(w, 0xDB); put16(w, 2 + 65 * 2);
    put_byte(w, 0); for (i = 0; i < 64; i++) put_byte(w, g_q.ql[i]);
    put_byte(w, 1); for (i = 0; i < 64; i++) put_byte(w, g_q.qc[i]);
    /* SOF0 */
    put_byte(w, 0xFF); put_byte(w, 0xC0); put16(w, 17);
    put_byte(w, 8); put16(w, oh); put16(w, ow); put_byte(w, 3);
    put_byte(w, 1); put_byte(w, 0x22); put_byte(w, 0);
    put_byte(w, 2); put_byte(w, 0x11); put_byte(w, 1);
    put_byte(w, 3); put_byte(w, 0x11); put_byte(w, 1);
    /* DHT */
    put_dht(w, 0x00, dc_lum_bits, dc_vals, 12);
    put_dht(w, 0x10, ac_lum_bits, ac_lum_vals, 162);
    put_dht(w, 0x01, dc_chr_bits, dc_vals, 12);
    put_dht(w, 0x11, ac_chr_bits, ac_chr_vals, 162);
    /* SOS */
    put_byte(w, 0xFF); put_byte(w, 0xDA); put16(w, 12);
    put_byte(w, 3);
    put_byte(w, 1); put_byte(w, 0x00);
    put_byte(w, 2); put_byte(w, 0x11);
    put_byte(w, 3); put_byte(w, 0x11);
    put_byte(w, 0); put_byte(w, 63); put_byte(w, 0);
}

/* RGB565 한 점 → r,g,b (0..255) */
#define R5(p) (((((p) >> 11) & 31) * 527 + 23) >> 6)
#define G6(p) (((((p) >> 5) & 63) * 259 + 33) >> 6)
#define B5(p) ((((p) & 31) * 527 + 23) >> 6)

int jpeg_encode565(const unsigned short *src, int sw, int sh, int stride,
                   int half, int quality, unsigned char *out, int cap)
{
    BitW w;
    int ow = half ? sw / 2 : sw, oh = half ? sh / 2 : sh;
    int mx, my, x, y, pY = 0, pB = 0, pR = 0;
    int Y[4][64], Cb[64], Cr[64];
    if (ow < 1 || oh < 1) return 0;
    if (!g_tables_ready) {
        build_huff(&h_dcl, dc_lum_bits, dc_vals);
        build_huff(&h_dcc, dc_chr_bits, dc_vals);
        build_huff(&h_acl, ac_lum_bits, ac_lum_vals);
        build_huff(&h_acc, ac_chr_bits, ac_chr_vals);
        g_tables_ready = 1;
    }
    make_q(quality);
    w.p = out; w.end = out + cap; w.acc = 0; w.nbits = 0; w.over = 0;
    write_header(&w, ow, oh);

    for (my = 0; my < oh; my += 16) {
        for (mx = 0; mx < ow; mx += 16) {
            int sr[64], sg[64], sb[64];
            memset(sr, 0, sizeof(sr)); memset(sg, 0, sizeof(sg)); memset(sb, 0, sizeof(sb));
            for (y = 0; y < 16; y++) {
                int oy = my + y;
                if (oy >= oh) oy = oh - 1;
                for (x = 0; x < 16; x++) {
                    int ox = mx + x, r, g, b, yy;
                    if (ox >= ow) ox = ow - 1;
                    if (half) {
                        const unsigned short *s0 = src + (oy * 2) * stride + ox * 2, *s1 = s0 + stride;
                        unsigned a = s0[0], c = s0[1], d = s1[0], e = s1[1];
                        r = (R5(a) + R5(c) + R5(d) + R5(e) + 2) >> 2;
                        g = (G6(a) + G6(c) + G6(d) + G6(e) + 2) >> 2;
                        b = (B5(a) + B5(c) + B5(d) + B5(e) + 2) >> 2;
                    } else {
                        unsigned a = src[oy * stride + ox];
                        r = R5(a); g = G6(a); b = B5(a);
                    }
                    yy = (77 * r + 150 * g + 29 * b + 128) >> 8;
                    Y[(y >> 3) * 2 + (x >> 3)][(y & 7) * 8 + (x & 7)] = yy - 128;
                    {
                        int ci = (y >> 1) * 8 + (x >> 1);
                        sr[ci] += r; sg[ci] += g; sb[ci] += b;
                    }
                }
            }
            for (x = 0; x < 64; x++) {
                int r = sr[x], g = sg[x], b = sb[x];   /* 4점 합 */
                Cb[x] = (-43 * r - 85 * g + 128 * b + 512) >> 10;
                Cr[x] = (128 * r - 107 * g - 21 * b + 512) >> 10;
            }
            code_block(&w, Y[0], g_q.rl, &pY, &h_dcl, &h_acl);
            code_block(&w, Y[1], g_q.rl, &pY, &h_dcl, &h_acl);
            code_block(&w, Y[2], g_q.rl, &pY, &h_dcl, &h_acl);
            code_block(&w, Y[3], g_q.rl, &pY, &h_dcl, &h_acl);
            code_block(&w, Cb, g_q.rc, &pB, &h_dcc, &h_acc);
            code_block(&w, Cr, g_q.rc, &pR, &h_dcc, &h_acc);
            if (w.over) return 0;
        }
    }
    flush_bits(&w);
    put_byte(&w, 0xFF); put_byte(&w, 0xD9);
    if (w.over) return 0;
    return (int)(w.p - out);
}
