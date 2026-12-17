/* M480 확장 롬 매퍼 시험 롬.
 *
 * 파일의 모든 32비트 워드에는 "그 워드의 파일 위치"가 들어 있다 (mkrom.py).
 * 그래서 어떤 주소를 읽어 나온 값이 곧 "지금 그 주소에 보이는 파일 위치"다.
 *
 * 1단계 (자동): 매퍼 동작을 시험하고 결과를 SRAM과 화면에 남긴다.
 * 2단계 (A 버튼): 뱅크를 건드리지 않고 창 4개의 현재 뱅크를 읽어 SRAM에 적는다
 *                 (상태 저장/불러오기 뒤에 뱅크가 되살아났는지 확인용).
 * 3단계 (B 버튼): 쉬지 않고 계산하는 부하 루프 (인터프리터 속도 측정용).
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;

#define REG_DISPCNT  (*(volatile u16 *)0x04000000)
#define REG_VCOUNT   (*(volatile u16 *)0x04000006)
#define REG_KEYINPUT (*(volatile u16 *)0x04000130)
#define REG_WAITCNT  (*(volatile u16 *)0x04000204)
#define DMA3SAD      (*(volatile u32 *)0x040000D4)
#define DMA3DAD      (*(volatile u32 *)0x040000D8)
#define DMA3CNT      (*(volatile u32 *)0x040000DC)
#define VRAM         ((volatile u16 *)0x06000000)
#define SRAM         ((volatile u8 *)0x0E000000)
#define MB4          0x400000u

extern const u32 rom_info[];          /* crt0.s: "M480", file size */

static u32 file_size, nbanks, big;
static u32 model[4] = {4, 5, 6, 7};   /* banks we expect the emulator to have */
static u32 ntests, npass, nfail;
static u32 ewram_buf[16] __attribute__((aligned(4)));

/* ------------------------------------------------------------ drawing */
static void fill(int x0, int y0, int w, int h, u16 c)
{
    int x, y;
    for (y = y0; y < y0 + h; y++)
        for (x = x0; x < x0 + w; x++)
            VRAM[y * 240 + x] = c;
}

static const char *glyph(char c)
{
    static const char *dig[10] = {
        "111101101101111", "010110010010111", "111001111100111", "111001111001111",
        "101101111001001", "111100111001111", "111100111101111", "111001001001001",
        "111101111101111", "111101111001111"};
    static const char *alpha[26] = {
        "010101111101101", "110101110101110", "011100100100011", "110101101101110",
        "111100110100111", "111100110100100", "011100101101011", "101101111101101",
        "111010010010111", "001001001101010", "101101110101101", "100100100100111",
        "101111111101101", "110101101101101", "010101101101010", "110101110100100",
        "010101101110011", "110101110101101", "011100010001110", "111010010010010",
        "101101101101111", "101101101101010", "101101111111101", "101101010101101",
        "101101010010010", "111001010100111"};
    if (c >= '0' && c <= '9') return dig[c - '0'];
    if (c >= 'A' && c <= 'Z') return alpha[c - 'A'];
    switch (c) {
    case '/': return "001001010100100";
    case ':': return "000010000010000";
    case '-': return "000000111000000";
    case '=': return "000111000111000";
    case '.': return "000000000000010";
    }
    return "000000000000000";
}

static int text(int x, int y, const char *s, u16 c)
{
    for (; *s; s++, x += 8) {
        const char *g = glyph(*s);
        int i;
        for (i = 0; i < 15; i++)
            if (g[i] == '1')
                fill(x + (i % 3) * 2, y + (i / 3) * 2, 2, 2, c);
    }
    return x;
}

static char *utoa(u32 v, char *end)   /* writes backwards, returns start */
{
    *--end = 0;
    do { *--end = '0' + v % 10; v /= 10; } while (v);
    return end;
}

static int num(int x, int y, u32 v, u16 c)
{
    char b[12];
    return text(x, y, utoa(v, b + 12), c);
}

/* ------------------------------------------------------------ mapper */
static void set_bank(u32 w, u32 b)
{
    *(volatile u16 *)(0x08FFFFF0 + 2 * w) = (u16)b;
    if (big && b * MB4 < file_size)    /* emulator must ignore anything else */
        model[w] = b;
}

static u32 rd32(u32 a) { return *(volatile u32 *)a; }
static u32 rd16(u32 a) { return *(volatile u16 *)a; }
static u32 rd8(u32 a) { return *(volatile u8 *)a; }

/* value stored at file offset o (each word holds its own offset) */
static u32 fv32(u32 o) { return o & ~3u; }
static u32 fv16(u32 o) { return (fv32(o) >> ((o & 2) * 8)) & 0xFFFF; }
static u32 fv8(u32 o) { return (fv32(o) >> ((o & 3) * 8)) & 0xFF; }

static u32 win_off(u32 w, u32 x) { return model[w] * MB4 + x; }

static void check(u32 got, u32 want)
{
    u32 i = ntests++;
    int ok = (got == want);
    if (i < 96)
        SRAM[0x10 + i] = ok ? 1 : 0xEE;
    if (ok) npass++;
    else {
        if (!nfail) {                 /* remember the first failure */
            int k;
            SRAM[0x08] = (u8)i;
            for (k = 0; k < 4; k++) {
                SRAM[0x0C + k] = (u8)(got >> (k * 8));
                SRAM[0x70 + k] = (u8)(want >> (k * 8));
            }
        }
        nfail++;
    }
    /* small square per test: white = pass, black = fail */
    fill(8 + (i % 32) * 7, 128 + (i / 32) * 7, 5, 5, ok ? 0x7FFF : 0x0000);
}

static u32 call_window(u32 addr)
{
    u32 (*fn)(void) = (u32 (*)(void))addr;   /* ARM code, bit0 = 0 */
    return fn();
}

static void run_tests(void)
{
    u32 w, x, b, i;

    check(rom_info[0], 0x3038344D);                       /* "M480" */
    /* default windows: banks 4..7 */
    for (w = 0; w < 4; w++) {
        x = 0x123450 + w * 0x1000;
        check(rd32(0x09000000 + w * MB4 + x), fv32(win_off(w, x)));
    }
    check(rd32(0x08ABCDE0), 0xABCDE0);                    /* first 16MB as-is */

    /* switch to banks 8..11 (ignored when the file is <= 32MB) */
    for (w = 0; w < 4; w++) set_bank(w, 8 + w);
    for (w = 0; w < 4; w++) {
        x = 0x056780 + w * 0x40;
        check(rd32(0x09000000 + w * MB4 + x), fv32(win_off(w, x)));
        check(rd32(0x0B000000 + w * MB4 + x), fv32(win_off(w, x)));  /* WS1 mirror */
        check(rd32(0x0D000000 + w * MB4 + x), fv32(win_off(w, x)));  /* WS2 mirror */
    }
    check(rd16(0x09400002 + 0x1000), fv16(win_off(1, 0x1002)));
    check(rd8(0x09800003 + 0x2000), fv8(win_off(2, 0x2003)));
    check(rd16(0x0AC00002 + 0x3000), fv16(0xC03002));  /* 0x0A = mirror of 0x08 (front 16MB) */

    /* out-of-range / wrong-width writes must not change anything */
    set_bank(0, nbanks);           check(rd32(0x09000000 + 0x100), fv32(win_off(0, 0x100)));
    set_bank(0, 0xFFFF);           check(rd32(0x09000000 + 0x104), fv32(win_off(0, 0x104)));
    *(volatile u8 *)0x08FFFFF2 = 3;  check(rd32(0x09400000 + 0x108), fv32(win_off(1, 0x108)));
    *(volatile u32 *)0x08FFFFF4 = 0x00020002;
    check(rd32(0x09800000 + 0x10C), fv32(win_off(2, 0x10C)));
    check(rd32(0x09C00000 + 0x10C), fv32(win_off(3, 0x10C)));

    /* bank 0 in a window, and the same bank in two windows */
    set_bank(1, 0);   check(rd32(0x09400000 + 0x200000), fv32(win_off(1, 0x200000)));
    set_bank(2, 11);  check(rd32(0x09800000 + 0x300000), fv32(win_off(2, 0x300000)));
    check(rd32(0x09C00000 + 0x300000), fv32(win_off(3, 0x300000)));

    /* DMA from a switched window */
    DMA3SAD = 0x09C00000 + 0x2A0000;
    DMA3DAD = (u32)ewram_buf;
    DMA3CNT = 16 | 0x84000000;
    for (i = 0, b = 0; i < 16; i++)
        b |= (ewram_buf[i] != fv32(win_off(3, 0x2A0000 + i * 4)));
    check(b, 0);

    /* run code that lives in a window, then switch the window and run again */
    set_bank(3, 9);   check(call_window(0x09C00000 + 0x3F0000), 0x900D0000 | model[3]);
    set_bank(3, 10);  check(call_window(0x09C00000 + 0x3F0000), 0x900D0000 | model[3]);

    /* the bank registers live in ROM space but never change ROM contents */
    check(rd32(0x08FFFFF0), 0xFFFFF0);
    check(rd32(0x08000000 + 0x3F0000 + 8), 0x900D0000);

    /* every bank of the file through window 0 */
    for (b = 0; b < nbanks; b++) {
        u32 bad = 0;
        set_bank(0, b);
        bad |= rd32(0x09000000) != fv32(win_off(0, 0)) && model[0] != 0;
        bad |= rd32(0x09000000 + 0x200000) != fv32(win_off(0, 0x200000));
        bad |= rd32(0x09000000 + MB4 - 4) != fv32(win_off(0, MB4 - 4));
        check(bad, 0);
    }
}

static void wait_vblank(void)
{
    while (REG_VCOUNT >= 160) ;
    while (REG_VCOUNT < 160) ;
}

static void show_banks(int y, u16 c)
{
    int x = text(8, y, "BANK", c) + 8, w;
    for (w = 0; w < 4; w++) x = num(x, y, model[w], c) + 8;
}

int main(void)
{
    u32 i, w;
    u16 bg;

    REG_WAITCNT = 0x4317;          /* typical game setting: WS0 3/1, prefetch */
    REG_DISPCNT = 3 | (1 << 10);   /* mode 3, BG2 */
    file_size = rom_info[1];
    nbanks = file_size / MB4;
    big = file_size > 32u * 1024 * 1024;

    for (i = 0; i < 0x100; i++) SRAM[i] = 0;
    fill(0, 0, 240, 160, 0x0842);
    run_tests();

    bg = nfail ? 0x001A : 0x0280;  /* red / green (BGR555) */
    fill(0, 0, 240, 120, bg);
    text(8, 8, "M480 XROM TEST", 0x7FFF);
    i = text(8, 24, "FILE", 0x7FFF) + 8;
    i = num(i, 24, file_size >> 20, 0x7FFF);
    text(i + 2, 24, "MB", 0x7FFF);
    text(8, 40, big ? "MAPPER ON" : "MAPPER OFF - 32MB OR LESS", 0x7FFF);
    i = text(8, 56, nfail ? "FAIL" : "PASS", 0x7FFF) + 8;
    i = num(i, 56, npass, 0x7FFF);
    i = text(i, 56, "/", 0x7FFF);
    num(i, 56, ntests, 0x7FFF);
    show_banks(72, 0x7FFF);
    text(8, 96, "A=READ BANKS  B=LOAD TEST", 0x5EF7);

    SRAM[0] = 'M'; SRAM[1] = '4'; SRAM[2] = '8'; SRAM[3] = '0';
    SRAM[5] = (u8)npass; SRAM[6] = (u8)nfail; SRAM[7] = (u8)ntests;
    for (w = 0; w < 4; w++) SRAM[0x60 + w] = (u8)model[w];
    SRAM[4] = 1;                   /* phase 1 done */

    for (;;) {
        u16 k = ~REG_KEYINPUT;
        if (k & 1) {                                   /* A: read current banks */
            for (w = 0; w < 4; w++) {
                u32 v = rd32(0x09000000 + w * MB4 + 0x200000);
                SRAM[0x81 + w] = (u8)((v - 0x200000) / MB4);
                model[w] = (v - 0x200000) / MB4;
            }
            SRAM[0x80] = 'S';
            fill(0, 72, 240, 14, bg);
            show_banks(72, 0x7FE0);
            while (~REG_KEYINPUT & 1) ;
        }
        if (k & 2) break;                              /* B: load test */
        wait_vblank();
    }

    /* busy loop: never halts, reads ROM windows, writes VRAM */
    {
        u32 seed = 1, n = 0, acc = 0;
        SRAM[0xC0] = 'B';
        for (;;) {
            u32 p;
            for (p = 0; p < 240 * 160; p += 7) {
                seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5;
                acc += rd32(0x09000000 + (seed & 0x3FFFFC)) + (seed >> 7) * 3;
                VRAM[p] = (u16)(acc ^ (seed >> 16));
            }
            n++;
            SRAM[0xC1] = (u8)n;
        }
    }
    return 0;
}
