/* Core-only test for the M480 expanded-ROM mapper (gpSP interpreter build, no JIT).
 *   coretest <expanded.gba> <32mb.gba> <8mb.gba> [frame.raw]
 * Checks: test ROM self-check results, direct bank reads, save-state round trip
 * of the 4 banks, SRAM contents, and measures interpreter speed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <stdbool.h>
#include <time.h>
#include "libretro.h"

extern unsigned short xrom_bank[4];
unsigned int read_memory32(unsigned int address);
void write_memory16(unsigned int address, unsigned int value);

static const unsigned short *last_frame;
static size_t last_pitch;
static unsigned short frame_copy[240 * 160];
static unsigned long audio_frames;
static int failures;

#define CHECK(cond, ...) do { if (cond) printf("  ok   "); else { printf("  FAIL "); failures++; } \
                              printf(__VA_ARGS__); printf("\n"); } while (0)

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
    va_list ap;
    if (level < RETRO_LOG_WARN) return;
    va_start(ap, fmt); vfprintf(stderr, fmt, ap); va_end(ap);
}

static bool env_cb(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = log_cb; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = "."; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data;
        static const char *kv[][2] = {
            { "gpsp_bios", "builtin" }, { "gpsp_boot_mode", "game" }, { "gpsp_sound_rate", "32768" },
            { "gpsp_color_correction", "disabled" }, { "gpsp_frame_mixing", "disabled" },
            { "gpsp_sprlim", "disabled" }, { "gpsp_frameskip", "disabled" },
        };
        size_t i;
        for (i = 0; i < sizeof(kv) / sizeof(kv[0]); i++)
            if (!strcmp(v->key, kv[i][0])) { v->value = kv[i][1]; return true; }
        return false;
    }
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true; return true;
    default:
        return false;
    }
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
    unsigned y;
    if (!data) return;
    last_frame = data; last_pitch = pitch;
    for (y = 0; y < h && y < 160; y++)
        memcpy(&frame_copy[y * 240], (const char *)data + y * pitch, 240 * 2);
}
static void audio_cb(int16_t l, int16_t r) { (void)l; (void)r; audio_frames++; }
static size_t audio_batch_cb(const int16_t *d, size_t f) { (void)d; audio_frames += f; return f; }
static void input_poll_cb(void) {}
static int16_t input_state_cb(unsigned port, unsigned dev, unsigned idx, unsigned id)
{ (void)port; (void)dev; (void)idx; (void)id; return 0; }

static double now(void)
{
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec / 1e9;
}

static bool load(const char *path)
{
    struct retro_game_info gi = { path, NULL, 0, NULL };
    return retro_load_game(&gi);
}

static void run(int n) { while (n--) retro_run(); }

static void check_selftest(const char *name, int min_tests)
{
    unsigned magic = read_memory32(0x03007E00), pass = read_memory32(0x03007E04);
    unsigned total = read_memory32(0x03007E08), ff = read_memory32(0x03007E0C);
    CHECK(magic == 0x4D343830 && pass == total && (int)total >= min_tests,
          "%s: test ROM self-check %u/%u passed (first failing id %u)", name, pass, total, ff);
}

int main(int argc, char **argv)
{
    unsigned char *state;
    size_t ssize;
    unsigned w, b0[4];
    double t0, t1;
    int n;

    if (argc < 4) { fprintf(stderr, "usage: coretest big.gba 32mb.gba 8mb.gba [frame.raw]\n"); return 2; }
    retro_set_environment(env_cb);
    retro_set_video_refresh(video_cb);
    retro_set_audio_sample(audio_cb);
    retro_set_audio_sample_batch(audio_batch_cb);
    retro_set_input_poll(input_poll_cb);
    retro_set_input_state(input_state_cb);
    retro_init();

    /* ---------- expanded ROM ---------- */
    printf("[1] expanded ROM %s\n", argv[1]);
    CHECK(load(argv[1]), "load_game");
    run(10);
    check_selftest("expanded", 150);
    CHECK(xrom_bank[0] == 4 && xrom_bank[1] == 5 && xrom_bank[2] == 6 && xrom_bank[3] == 7,
          "banks after self-test back to 4,5,6,7 (then rotate): %u %u %u %u",
          xrom_bank[0], xrom_bank[1], xrom_bank[2], xrom_bank[3]);

    /* direct writes through the core's own memory handler */
    write_memory16(0x08FFFFF0, 11); write_memory16(0x08FFFFF2, 9);
    write_memory16(0x08FFFFF4, 1);  write_memory16(0x08FFFFF6, 4);
    CHECK(read_memory32(0x09000000) == (0xB10C0000u | 11) && read_memory32(0x09400000) == (0xB10C0000u | 9) &&
          read_memory32(0x09800000) == (0xB10C0000u | 1) && read_memory32(0x09C00000) == (0xB10C0000u | 4),
          "write16 0x08FFFFF0/2/4/6 = 11,9,1,4 -> windows show those 4MB blocks");
    CHECK(read_memory32(0x093FFFF8 - 0x7FF8 + 4) == ((11u << 8) | 127), "last 32KB page of window 0 = block 11 page 127");
    CHECK(read_memory32(0x0B000000) == (0xB10C0000u | 11) && read_memory32(0x0D400000) == (0xB10C0000u | 9),
          "wait-state mirrors 0x0B/0x0D follow the same banks");
    CHECK(read_memory32(0x08000000) != 0 && read_memory32(0x08400000) == (0xB10C0000u | 1),
          "0x08000000-0x08FFFFFF is the file's first 16MB unchanged");
    write_memory16(0x08FFFFF0, 12);
    CHECK(xrom_bank[0] == 11, "bank 12 (past end of 48MB file) ignored");

    /* save state keeps the banks */
    ssize = retro_serialize_size();
    state = malloc(ssize);
    for (w = 0; w < 4; w++) b0[w] = xrom_bank[w];
    CHECK(retro_serialize(state, ssize), "serialize (%zu bytes)", ssize);
    write_memory16(0x08FFFFF0, 5); write_memory16(0x08FFFFF2, 6);
    write_memory16(0x08FFFFF4, 7); write_memory16(0x08FFFFF6, 8);
    CHECK(xrom_bank[0] == 5 && read_memory32(0x09000000) == (0xB10C0000u | 5), "banks changed to 5,6,7,8");
    CHECK(retro_unserialize(state, ssize), "unserialize");
    CHECK(xrom_bank[0] == b0[0] && xrom_bank[1] == b0[1] && xrom_bank[2] == b0[2] && xrom_bank[3] == b0[3] &&
          read_memory32(0x09000000) == (0xB10C0000u | b0[0]) && read_memory32(0x09C00000) == (0xB10C0000u | b0[3]),
          "state load restored banks %u,%u,%u,%u and the windows show them", b0[0], b0[1], b0[2], b0[3]);
    run(5);

    /* SRAM */
    {
        unsigned char *sram = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        size_t sz = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
        CHECK(sram && sz >= 0x10000 && !memcmp(sram, "M480", 4) && sram[4] == 1 && sram[0xFFFF] == 0x5A,
              "SRAM (64KB at 0x0E000000) written by game: magic, boot count 1, last byte 0x5A");
    }

    /* speed: interpreter, CPU never halts in this ROM (worst case) */
    t0 = now(); n = 1800; run(n); t1 = now();
    printf("  info interpreter speed: %d frames in %.2fs = %.0f fps (%.0f%% of real time), audio %lu frames\n",
           n, t1 - t0, n / (t1 - t0), 100.0 * n / (t1 - t0) / 59.7275, audio_frames);
    if (argc > 4) {
        FILE *f = fopen(argv[4], "wb");
        if (f) { fwrite(frame_copy, 2, 240 * 160, f); fclose(f); }
    }
    free(state);
    retro_unload_game();

    /* ---------- 32MB ROM: mapper must stay off ---------- */
    printf("[2] 32MB ROM %s\n", argv[2]);
    CHECK(load(argv[2]), "load_game");
    run(10);
    check_selftest("32MB", 5);
    write_memory16(0x08FFFFF0, 2);
    CHECK(xrom_bank[0] == 4 && read_memory32(0x09000000) == (0xB10C0000u | 4), "bank write ignored, window 0 = block 4");
    retro_unload_game();

    /* ---------- ordinary small ROM ---------- */
    printf("[3] 8MB ROM %s\n", argv[3]);
    CHECK(load(argv[3]), "load_game");
    run(10);
    check_selftest("8MB", 5);
    retro_unload_game();

    /* ---------- expanded ROM again: banks reset on load ---------- */
    printf("[4] reload expanded ROM\n");
    CHECK(load(argv[1]), "load_game");
    CHECK(xrom_bank[0] == 4 && xrom_bank[3] == 7, "banks reset to defaults on new load");
    retro_unload_game();
    retro_deinit();

    printf(failures ? "RESULT: %d FAILED\n" : "RESULT: ALL PASSED\n", failures);
    return failures ? 1 : 0;
}
