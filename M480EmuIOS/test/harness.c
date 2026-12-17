/* 코어 단독 시험: M480 확장 롬 매퍼, SRAM, 상태 저장, 리셋, 인터프리터 속도.
 *   harness <xrom48.gba> <xrom32.gba> <출력폴더>
 * 결과는 표준 출력에, 화면은 PNG 로 남긴다. 실패가 있으면 종료 코드 1. */
#include "../src/emu_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static int failures;
static char outdir[1024];

#define CHECK(cond, ...) do { int ok_ = !!(cond); \
    printf("  [%s] ", ok_ ? " OK " : "FAIL"); printf(__VA_ARGS__); printf("\n"); \
    if (!ok_) failures++; } while (0)

static double now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

/* ---------------------------------------------------------- PNG (무압축) */
static unsigned long crc_table[256];
static unsigned long crc(unsigned long c, const unsigned char *b, size_t n)
{
    size_t i;
    if (!crc_table[1]) {
        unsigned long k; int j;
        for (k = 0; k < 256; k++) {
            unsigned long v = k;
            for (j = 0; j < 8; j++) v = v & 1 ? 0xEDB88320UL ^ (v >> 1) : v >> 1;
            crc_table[k] = v;
        }
    }
    c ^= 0xFFFFFFFFUL;
    for (i = 0; i < n; i++) c = crc_table[(c ^ b[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFUL;
}
static void be32(unsigned char *p, unsigned long v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void chunk(FILE *f, const char *type, const unsigned char *d, size_t n)
{
    unsigned char h[8];
    unsigned long c;
    be32(h, n); memcpy(h + 4, type, 4);
    fwrite(h, 1, 8, f); fwrite(d, 1, n, f);
    c = crc(crc(0, (const unsigned char *)type, 4), d, n);
    be32(h, c); fwrite(h, 1, 4, f);
}
static void save_png(const char *name, int scale)
{
    unsigned w, h, x, y;
    const uint16_t *fb = emu_frame(&w, &h);
    unsigned W = w * scale, H = h * scale, row = W * 3 + 1;
    size_t raw_n = (size_t)row * H, z_n, pos = 0, i;
    unsigned char *raw = malloc(raw_n), *z, hdr[13];
    unsigned long a = 1, b = 0;
    char path[1200];
    FILE *f;
    for (y = 0; y < H; y++) {
        raw[y * row] = 0;
        for (x = 0; x < W; x++) {
            uint16_t p = fb[(y / scale) * 240 + x / scale];
            unsigned char *o = raw + y * row + 1 + x * 3;
            o[0] = ((p >> 11) & 31) * 255 / 31;
            o[1] = ((p >> 5) & 63) * 255 / 63;
            o[2] = (p & 31) * 255 / 31;
        }
    }
    z_n = 2 + raw_n + 5 * (raw_n / 65535 + 1) + 4;
    z = malloc(z_n);
    z[pos++] = 0x78; z[pos++] = 0x01;
    for (i = 0; i < raw_n;) {
        size_t n = raw_n - i > 65535 ? 65535 : raw_n - i;
        z[pos++] = (i + n == raw_n);
        z[pos++] = n & 0xFF; z[pos++] = n >> 8;
        z[pos++] = ~n & 0xFF; z[pos++] = (~n >> 8) & 0xFF;
        memcpy(z + pos, raw + i, n); pos += n; i += n;
    }
    for (i = 0; i < raw_n; i++) { a = (a + raw[i]) % 65521; b = (b + a) % 65521; }
    be32(z + pos, (b << 16) | a); pos += 4;
    snprintf(path, sizeof path, "%s/%s", outdir, name);
    f = fopen(path, "wb");
    fwrite("\x89PNG\r\n\x1a\n", 1, 8, f);
    be32(hdr, W); be32(hdr + 4, H); hdr[8] = 8; hdr[9] = 2; hdr[10] = hdr[11] = hdr[12] = 0;
    chunk(f, "IHDR", hdr, 13);
    chunk(f, "IDAT", z, pos);
    chunk(f, "IEND", NULL, 0);
    fclose(f);
    free(raw); free(z);
    printf("  화면 저장: %s\n", path);
}

/* ---------------------------------------------------------- helpers */
static void run(int frames)
{
    int16_t tmp[4096];
    while (frames--) {
        emu_run_frame();
        while (emu_audio_read(tmp, 2048)) ;
    }
}

static const uint8_t *sram(void) { return emu_sram(NULL); }

static void report_phase1(const char *what)
{
    const uint8_t *s = sram();
    printf("  %s: 시험 %u개 중 통과 %u, 실패 %u, 창 뱅크 = %u %u %u %u\n", what,
           s[7], s[5], s[6], s[0x60], s[0x61], s[0x62], s[0x63]);
    if (s[6]) {
        unsigned got = s[0x0C] | s[0x0D] << 8 | s[0x0E] << 16 | (unsigned)s[0x0F] << 24;
        unsigned want = s[0x70] | s[0x71] << 8 | s[0x72] << 16 | (unsigned)s[0x73] << 24;
        printf("  첫 실패: 시험 #%u, 읽은 값 %08X, 기대 값 %08X\n", s[8], got, want);
    }
}

static void report_blocks(const char *what)
{
    uint8_t blk[EMU_MAX_BLOCKS];
    uint64_t n = emu_rom_read_stats(blk);
    int i;
    printf("  %s: 롬에서 읽은 양 %.1f MB, 읽은 4MB 블록:", what, n / 1048576.0);
    for (i = 0; i < EMU_MAX_BLOCKS; i++) if (blk[i]) printf(" %d", i);
    printf("\n");
}

static long file_size(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 ? (long)st.st_size : -1;
}

int main(int argc, char **argv)
{
    char sav[1200], st[1200];
    uint8_t banks[4], blk[EMU_MAX_BLOCKS];
    const uint8_t *s;
    double t0, t1;
    int i, n;

    if (argc < 4) { fprintf(stderr, "usage: harness xrom48.gba xrom32.gba outdir\n"); return 2; }
    snprintf(outdir, sizeof outdir, "%s", argv[3]);
    mkdir(outdir, 0755);
    snprintf(sav, sizeof sav, "%s/xrom48.sav", outdir);
    snprintf(st, sizeof st, "%s/xrom48.st1", outdir);
    remove(sav);

    printf("== 1. 48MB 시험 롬: 매퍼 동작\n");
    CHECK(emu_load(argv[1], outdir, sav), "롬 열기 (%s)", emu_last_error());
    report_blocks("열기 직후");
    run(20);
    s = sram();
    CHECK(!memcmp(s, "M480", 4) && s[4] == 1, "시험 롬이 1단계를 끝냄");
    report_phase1("1단계");
    CHECK(s[6] == 0 && s[5] == s[7] && s[7] > 40, "매퍼 시험 전부 통과");
    memcpy(banks, s + 0x60, 4);
    save_png("xrom48_test.png", 2);
    report_blocks("1단계 뒤");
    emu_rom_read_stats(blk);
    for (i = 0, n = 0; i < 4; i++) n += blk[i];
    CHECK(n == 4, "앞 16MB(블록 0~3)를 읽음");

    printf("== 2. SRAM 자동 저장\n");
    CHECK(emu_sram_flush(false), "바뀐 SRAM 을 파일로 씀");
    CHECK(!emu_sram_flush(false), "바뀌지 않았으면 다시 쓰지 않음");
    CHECK(file_size(sav) == 0x20000, ".sav 크기 %ld 바이트 (M480Emu 와 같은 128KB)", file_size(sav));

    printf("== 3. 상태 저장 (창 뱅크 %u %u %u %u)\n", banks[0], banks[1], banks[2], banks[3]);
    CHECK(emu_state_save(st), "상태 저장");

    printf("== 4. 리셋하면 뱅크가 기본값(4 5 6 7)으로 돌아가고 시험을 다시 통과\n");
    emu_reset();
    run(20);
    report_phase1("리셋 뒤");
    s = sram();
    CHECK(s[6] == 0 && s[5] == s[7], "리셋 뒤 다시 전부 통과");

    printf("== 5. 껐다 켜기: .sav 불러오기, 상태 불러오기 후 뱅크 복원\n");
    emu_unload();
    CHECK(emu_load(argv[1], outdir, sav), "다시 열기");
    s = sram();
    CHECK(!memcmp(s, "M480", 4), "켜자마자 .sav 내용이 SRAM 에 있음");
    CHECK(emu_state_load(st), "상태 불러오기 (%s)", emu_last_error());
    emu_set_buttons(EMU_A);
    run(5);
    emu_set_buttons(0);
    run(5);
    s = sram();
    printf("  게임이 읽은 창 뱅크 = %u %u %u %u\n", s[0x81], s[0x82], s[0x83], s[0x84]);
    CHECK(s[0x80] == 'S' && !memcmp(s + 0x81, banks, 4), "상태 저장 때의 뱅크로 돌아옴");
    save_png("xrom48_after_state.png", 2);

    printf("== 6. 인터프리터 속도 (쉬지 않는 부하 루프)\n");
    emu_set_buttons(EMU_B);
    run(3);
    emu_set_buttons(0);
    run(60);
    n = sram()[0xC1];
    t0 = now();
    run(600);
    t1 = now();
    n = (uint8_t)(sram()[0xC1] - n);
    printf("  부하 루프가 600 프레임 동안 화면 전체를 %d번(256 넘으면 나머지) 다시 그림\n", n);
    printf("  600 프레임 %.2f 초 → %.0f fps (실기 60fps 대비 %.1f배)\n", t1 - t0,
           600 / (t1 - t0), 600 / (t1 - t0) / 59.7275);
    CHECK(sram()[0xC0] == 'B', "부하 루프 실행 중");
    CHECK(600 / (t1 - t0) > 60, "60fps 보다 빠름");
    save_png("xrom48_load.png", 2);
    report_blocks("다시 연 뒤 전체");
    emu_unload();

    printf("== 7. 32MB 롬 (매퍼 없음: 뱅크 쓰기를 모두 무시)\n");
    snprintf(sav, sizeof sav, "%s/xrom32.sav", outdir);
    remove(sav);
    CHECK(emu_load(argv[2], outdir, sav), "롬 열기");
    run(20);
    report_phase1("1단계");
    s = sram();
    CHECK(s[6] == 0 && s[5] == s[7] && !memcmp(s + 0x60, "\x04\x05\x06\x07", 4),
          "전부 통과, 뱅크는 4 5 6 7 그대로");
    save_png("xrom32_test.png", 2);
    emu_unload();

    printf("\n결과: %s (실패 %d)\n", failures ? "실패 있음" : "모두 통과", failures);
    return failures ? 1 : 0;
}
