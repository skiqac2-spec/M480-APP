/* M480 expanded-ROM mapper test ROM.
 * Checks the 4 x 4MB bank windows at 0x09000000 (and the 0x0B/0x0D mirrors),
 * then keeps cycling banks and copying each window's picture to the screen,
 * so a screenshot shows whether bank switching works.  The CPU never halts
 * (busy-waits on VCOUNT), which is the worst case for interpreter speed.
 *
 * File layout written by make_rom.py:
 *   0x00100000  font, 64 glyphs (ASCII 32..95) x 8 rows, 5 bits per row
 *   0x00100200  u32 number of 4MB blocks in the file
 *   block k (k>=1), every 32KB page p: u32 0xB10C0000|k, u32 (k<<8)|p
 *   block k + 0x100: 120x64 RGB555 picture "BANK k"
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef volatile u8 vu8;
typedef volatile u16 vu16;
typedef volatile u32 vu32;

#define REG_DISPCNT (*(vu16 *)0x04000000)
#define REG_VCOUNT  (*(vu16 *)0x04000006)
#define REG_KEYINPUT (*(vu16 *)0x04000130)
#define REG_WAITCNT (*(vu16 *)0x04000204)
#define VRAM ((vu16 *)0x06000000)
#define SRAM ((vu8 *)0x0E000000)
#define FONT ((const vu8 *)0x08100000)
#define NBLK (*(const vu32 *)0x08100200)
#define BANKREG(w) (*(vu16 *)(0x08FFFFF0 + 2 * (w)))
#define WIN(w) (0x09000000u + (u32)(w) * 0x400000u)
#define TAG(k) (0xB10C0000u | (u32)(k))
#define RGB(r, g, b) ((r) | ((g) << 5) | ((b) << 10))

/* lets gpSP pick SRAM as the save type, like the real game */
const char save_id[] __attribute__((used, aligned(4))) = "SRAM_V113";

static u32 pass, total, first_fail;

static void check(int ok, u32 id)
{
    total++;
    if (ok) pass++;
    else if (!first_fail) first_fail = id;
}

static u32 rd32(u32 addr) { return *(const vu32 *)addr; }

static void put_char(int x, int y, char c, u16 color, int scale)
{
    int row, col, sx, sy;
    if (c >= 'a' && c <= 'z') c -= 32;
    if (c < 32 || c > 95) c = '?';
    for (row = 0; row < 7; row++) {
        u8 bits = FONT[(c - 32) * 8 + row];
        for (col = 0; col < 5; col++) {
            u16 px = (bits & (0x10 >> col)) ? color : RGB(2, 2, 4);
            for (sy = 0; sy < scale; sy++)
                for (sx = 0; sx < scale; sx++)
                    VRAM[(y + row * scale + sy) * 240 + x + col * scale + sx] = px;
        }
    }
}

static void put_str(int x, int y, const char *s, u16 color, int scale)
{
    while (*s) { put_char(x, y, *s++, color, scale); x += 6 * scale; }
}

static char *fmt_u(char *p, u32 v)
{
    char tmp[12]; int n = 0;
    do { tmp[n++] = '0' + v % 10; v /= 10; } while (v);
    while (n) *p++ = tmp[--n];
    return p;
}

static char *fmt_s(char *p, const char *s) { while (*s) *p++ = *s++; return p; }

static void clear_rows(int y0, int y1)
{
    int i;
    for (i = y0 * 240; i < y1 * 240; i++) VRAM[i] = RGB(2, 2, 4);
}

static void wait_vblank(void)
{
    while (REG_VCOUNT >= 160) ;
    while (REG_VCOUNT < 160) ;
}

static void run_tests(u32 nblk)
{
    u32 w, b;
    if (nblk > 8) {
        /* 1. default banks 4,5,6,7 */
        for (w = 0; w < 4; w++)
            check(rd32(WIN(w)) == TAG(4 + w), 100 + w);
        /* 2. every bank in every window, plus mirrors */
        for (b = 0; b < nblk; b++) {
            for (w = 0; w < 4; w++) {
                u32 base = WIN(w), expect;
                BANKREG(w) = (u16)b;
                expect = b ? TAG(b) : rd32(0x08000000);
                check(rd32(base) == expect, 200 + b * 4 + w);
                if (b)
                    check(rd32(base + 77 * 0x8000 + 4) == ((b << 8) | 77), 400 + b * 4 + w);
                check(rd32(base - 0x09000000 + 0x0B000000) == expect, 600 + b * 4 + w);
                check(rd32(base - 0x09000000 + 0x0D000000) == expect, 800 + b * 4 + w);
            }
        }
        /* 3. out-of-range bank numbers are ignored */
        BANKREG(0) = 5;
        BANKREG(0) = (u16)nblk;
        check(rd32(WIN(0)) == TAG(5), 1000);
        BANKREG(0) = 0xFFFF;
        check(rd32(WIN(0)) == TAG(5), 1001);
        /* 4. writes that are not 16-bit writes to 0x08FFFFF0..F6 are ignored */
        *(vu16 *)0x08FFFFF8 = 9;
        check(rd32(WIN(0)) == TAG(5), 1002);
        *(vu16 *)0x0AFFFFF0 = 9;               /* same as M480Emu: only 0x08 region */
        check(rd32(WIN(0)) == TAG(5), 1003);
        *(vu32 *)0x08FFFFF0 = 9;
        check(rd32(WIN(0)) == TAG(5), 1004);
        *(vu8 *)0x08FFFFF0 = 9;
        check(rd32(WIN(0)) == TAG(5), 1005);
        /* 5. back to defaults */
        for (w = 0; w < 4; w++) BANKREG(w) = (u16)(4 + w);
        for (w = 0; w < 4; w++)
            check(rd32(WIN(w)) == TAG(4 + w), 1100 + w);
    } else {
        /* file of 32MB or less: bank writes must do nothing */
        u32 before[4];
        for (w = 0; w < 4; w++) before[w] = rd32(WIN(w));
        for (w = 0; w < 4; w++) BANKREG(w) = (u16)(1 + w);
        for (w = 0; w < 4; w++)
            check(rd32(WIN(w)) == before[w], 1200 + w);
        if (nblk == 8)
            for (w = 0; w < 4; w++)
                check(rd32(WIN(w)) == TAG(4 + w), 1300 + w);
    }
    /* 6. 64KB SRAM, last byte */
    SRAM[0xFFFF] = 0x5A;
    check(SRAM[0xFFFF] == 0x5A, 1400);
}

static u32 boot_count(void)
{
    u32 n;
    if (SRAM[0] != 'M' || SRAM[1] != '4' || SRAM[2] != '8' || SRAM[3] != '0') {
        SRAM[0] = 'M'; SRAM[1] = '4'; SRAM[2] = '8'; SRAM[3] = '0';
        SRAM[4] = 0;
    }
    n = SRAM[4] + 1;
    SRAM[4] = (u8)n;
    return n;
}

int main(void)
{
    u32 nblk = NBLK, frame = 0, boots, t = 0, w, x, y;
    char line[48], *p;

    REG_WAITCNT = 0x4317;
    REG_DISPCNT = 3 | (1 << 10);       /* mode 3, BG2 */
    clear_rows(0, 160);

    boots = boot_count();
    run_tests(nblk);
    /* result block for the automated core test (tests/coretest.c) */
    ((vu32 *)0x03007E00)[1] = pass;
    ((vu32 *)0x03007E00)[2] = total;
    ((vu32 *)0x03007E00)[3] = first_fail;
    ((vu32 *)0x03007E00)[0] = 0x4D343830;   /* 'M480' */

    for (;;) {
        /* every second: window w shows bank 4 + ((t + w) mod (nblk - 4)) */
        if (frame % 60 == 0) {
            if (nblk > 8) {
                for (w = 0; w < 4; w++)
                    BANKREG(w) = (u16)(4 + (t + w) % (nblk - 4));
                t++;
            }
            for (w = 0; w < 4; w++) {
                const vu16 *src = (const vu16 *)(WIN(w) + 0x100);
                int ox = (w & 1) * 120, oy = (w >> 1) * 64;
                for (y = 0; y < 64; y++)
                    for (x = 0; x < 120; x++)
                        VRAM[(oy + y) * 240 + ox + x] = src[y * 120 + x];
            }
            clear_rows(128, 160);
            p = line;
            if (pass == total) p = fmt_s(p, "MAPPER OK ");
            else p = fmt_s(p, "FAIL ");
            p = fmt_u(p, pass); *p++ = '/'; p = fmt_u(p, total);
            *p = 0;
            put_str(2, 129, line, pass == total ? RGB(8, 31, 8) : RGB(31, 6, 6), 2);
            p = fmt_s(line, "FILE "); p = fmt_u(p, nblk * 4); p = fmt_s(p, "MB  BOOT "); p = fmt_u(p, boots);
            if (first_fail) { p = fmt_s(p, "  ERR "); p = fmt_u(p, first_fail); }
            *p = 0;
            put_str(2, 145, line, RGB(28, 28, 31), 1);
        }
        /* key line, frame counter */
        {
            u16 keys = ~REG_KEYINPUT & 0x3FF;
            static const char *names[10] = { "A", "B", "SEL", "STA", "RT", "LT", "UP", "DN", "R", "L" };
            p = fmt_s(line, "KEY");
            for (w = 0; w < 10; w++)
                if (keys & (1 << w)) { *p++ = ' '; p = fmt_s(p, names[w]); }
            while (p < line + 30) *p++ = ' ';
            p = fmt_u(p, frame);
            *p = 0;
            put_str(2, 153, line, RGB(31, 26, 10), 1);
        }
        wait_vblank();
        frame++;
    }
    return 0;
}
