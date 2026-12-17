/* Core-only test for the M480 mapper: runs the test ROM through the same
 * frontend.c the Android app uses and checks the results.
 *
 *   harness ROM OUTDIR [drc|interp]
 *
 * Writes OUTDIR/default.png-ready PPMs (default.ppm, switched.ppm, state.ppm)
 * and prints a report.  Exit code 0 = all checks passed. */
#include "frontend.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static int fails;
#define CHECK(cond, ...) do { if (cond) printf("  ok   "); else { printf("  FAIL "); fails++; } \
                              printf(__VA_ARGS__); printf("\n"); } while (0)

static void shot(const char *dir, const char *name)
{
  char p[1024];
  FILE *f;
  const uint16_t *fb = fe_frame();
  int i;
  snprintf(p, sizeof p, "%s/%s", dir, name);
  f = fopen(p, "wb");
  if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", FE_W, FE_H);
  for (i = 0; i < FE_W * FE_H; i++) {
    unsigned c = fb[i];
    unsigned char rgb[3] = {(unsigned char)(((c >> 11) & 31) * 255 / 31),
                            (unsigned char)(((c >> 5) & 63) * 255 / 63),
                            (unsigned char)((c & 31) * 255 / 31)};
    fwrite(rgb, 1, 3, f);
  }
  fclose(f);
}

static void run(int n) { while (n--) { fe_run_frame(); { int16_t a[4096]; while (fe_audio_take(a, 2048)); } } }

/* SRAM layout written by the test ROM: "M480TEST" + 'P'/'F' per test + ';', banks at 16..19,
 * blocks at 20 */
static int sram_report(const char *when, int nb, const int *want)
{
  size_t n;
  const unsigned char *s = (const unsigned char *)fe_sram(&n);
  int i, ok = 1, ntests = 0;
  if (memcmp(s, "M480TEST", 8)) { CHECK(0, "%s: test ROM wrote no results to SRAM", when); return 0; }
  for (i = 8; i < 16 && s[i] != ';'; i++) { ntests++; if (s[i] != 'P') ok = 0; }
  CHECK(ok && ntests == 7, "%s: %d ROM self-tests: %.*s", when, ntests, ntests, (const char *)s + 8);
  CHECK(s[20] == nb, "%s: ROM sees %d blocks", when, s[20]);
  CHECK(s[16] == want[0] && s[17] == want[1] && s[18] == want[2] && s[19] == want[3],
        "%s: banks = {%d,%d,%d,%d}", when, s[16], s[17], s[18], s[19]);
  return ok;
}

int main(int argc, char **argv)
{
  const char *rom, *out, *mode;
  char st[1024];
  struct stat sb;
  int nb, i;
  int want_exp[4] = {15, 8, 13, 10}, want_def[4] = {4, 5, 6, 7};
  const int *want;
  uint16_t sw[FE_W * FE_H];

  if (argc < 3) { fprintf(stderr, "usage: harness ROM OUTDIR [drc|interp]\n"); return 2; }
  rom = argv[1]; out = argv[2]; mode = argc > 3 ? argv[3] : "drc";
  mkdir(out, 0755);
  if (stat(rom, &sb) != 0) { perror(rom); return 2; }
  nb = (int)(sb.st_size >> 22);
  want = nb > 8 ? want_exp : want_def;
  printf("ROM %s: %lld bytes (%d x 4MB), core mode %s\n", rom, (long long)sb.st_size, nb, mode);

  fe_init(out);
  fe_set_option("gpsp_drc", strcmp(mode, "interp") ? "enabled" : "disabled");
  if (fe_load(-1, rom) != 0) { printf("load failed: %s\n", fe_last_message()); return 1; }
  printf("loaded: %.0f fps, %.0f Hz, read %llu MB at load\n", fe_fps(), fe_sample_rate(),
         (unsigned long long)(fe_rom_bytes_read() >> 20));
  CHECK(fe_rom_bytes_read() <= (32u << 20), "load reads at most the first 32MB (16MB + 4 default windows)");

  run(10);
  shot(out, "default.ppm");
  run(50);
  shot(out, "switched.ppm");
  memcpy(sw, fe_frame(), sizeof sw);
  sram_report("after bank writes", nb, want);

  printf("  ROM blocks read from the file:");
  for (i = 0; i < nb; i++) if (fe_rom_block_was_read(i)) printf(" %d", i);
  printf("  (%llu MB total)\n", (unsigned long long)(fe_rom_bytes_read() >> 20));
  if (nb > 8) {
    int bad = 0;
    for (i = 0; i < nb; i++) {
      int needed = i < 8 || i == 15 || i == 8 || i == 13 || i == 10;
      if (!needed && fe_rom_block_was_read(i)) bad = 1;
    }
    CHECK(!bad, "only the first 32MB and the selected blocks were read");
  }

  /* state save -> reload -> state load must bring the banks back */
  snprintf(st, sizeof st, "%s/test.state", out);
  CHECK(fe_state_save(st) == 0, "state saved");
  fe_unload();
  if (fe_load(-1, rom) != 0) { printf("reload failed\n"); return 1; }
  run(5);
  shot(out, "reloaded.ppm");
  CHECK(memcmp(sw, fe_frame(), sizeof sw) != 0 || nb <= 8, "after reload the windows show the defaults again");
  CHECK(fe_state_load(st) == 0, "state loaded");
  run(2);
  shot(out, "state.ppm");
  CHECK(memcmp(sw, fe_frame(), sizeof sw) == 0, "after state load the screen matches the switched view");
  sram_report("after state load", nb, want);

  fe_unload();
  printf("%s\n", fails ? "RESULT: FAIL" : "RESULT: PASS");
  return fails ? 1 : 0;
}
