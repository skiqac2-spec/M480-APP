/* 작은 MD5 (RFC 1321) */
#ifndef M480_MD5_H
#define M480_MD5_H
#include <string.h>
typedef struct { unsigned int s[4]; unsigned int lo, hi; unsigned char buf[64]; } Md5;

static const unsigned int md5_K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391 };
static const unsigned char md5_R[64] = {
    7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
    5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
    4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
    6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };

static void md5_block(Md5 *m, const unsigned char *p)
{
    unsigned int w[16], a = m->s[0], b = m->s[1], c = m->s[2], d = m->s[3], f, t;
    int i, g;
    for (i = 0; i < 16; i++) w[i] = p[i * 4] | (p[i * 4 + 1] << 8) | (p[i * 4 + 2] << 16) | ((unsigned int)p[i * 4 + 3] << 24);
    for (i = 0; i < 64; i++) {
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) & 15; }
        else { f = c ^ (b | ~d); g = (7 * i) & 15; }
        t = d; d = c; c = b;
        f = a + f + md5_K[i] + w[g];
        b = b + ((f << md5_R[i]) | (f >> (32 - md5_R[i])));
        a = t;
    }
    m->s[0] += a; m->s[1] += b; m->s[2] += c; m->s[3] += d;
}
static void md5_init(Md5 *m)
{
    m->s[0] = 0x67452301; m->s[1] = 0xefcdab89; m->s[2] = 0x98badcfe; m->s[3] = 0x10325476;
    m->lo = m->hi = 0;
}
static void md5_update(Md5 *m, const void *data, unsigned int n)
{
    const unsigned char *p = (const unsigned char *)data;
    unsigned int used = m->lo & 63;
    if ((m->lo += n) < n) m->hi++;
    if (used) {
        unsigned int fr = 64 - used;
        if (n < fr) { memcpy(m->buf + used, p, n); return; }
        memcpy(m->buf + used, p, fr); md5_block(m, m->buf); p += fr; n -= fr;
    }
    while (n >= 64) { md5_block(m, p); p += 64; n -= 64; }
    memcpy(m->buf, p, n);
}
static void md5_final(Md5 *m, unsigned char out[16])
{
    unsigned int used = m->lo & 63, i;
    unsigned int bl = m->lo << 3, bh = (m->hi << 3) | (m->lo >> 29);
    m->buf[used++] = 0x80;
    if (used > 56) { memset(m->buf + used, 0, 64 - used); md5_block(m, m->buf); used = 0; }
    memset(m->buf + used, 0, 56 - used);
    for (i = 0; i < 4; i++) { m->buf[56 + i] = (unsigned char)(bl >> (i * 8)); m->buf[60 + i] = (unsigned char)(bh >> (i * 8)); }
    md5_block(m, m->buf);
    for (i = 0; i < 16; i++) out[i] = (unsigned char)(m->s[i / 4] >> ((i % 4) * 8));
}
#endif
