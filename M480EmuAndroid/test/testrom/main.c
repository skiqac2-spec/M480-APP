/* M480 expanded-ROM mapper test ROM.
 *
 * The file is built by make_rom.py.  Every 4MB block k of the file carries,
 * at offset k*4MB + 0x100000, a 16-byte tag {'M480', k, ~k, 0} followed by a
 * 240x32 RGB565 picture that reads "BLOCK k", and at k*4MB + 4MB - 4 the word
 * 0xE0D00000 | k.  The program shows the picture seen through each of the four
 * 4MB windows at 0x09000000 + w*4MB, one per 32-line strip, and a PASS/FAIL
 * strip at the bottom.  Results also go to SRAM (0x0E000000) as text so the
 * host harness can read them.
 *
 * Frames 0..29: default banks (window w shows block 4+w).
 * Frame 30    : bank writes (see run_switch_tests), then the new view stays.
 */
typedef unsigned int u32;
typedef unsigned short u16;
typedef unsigned char u8;
typedef volatile u32 vu32;
typedef volatile u16 vu16;
typedef volatile u8 vu8;

#define REG_DISPCNT (*(vu16 *)0x04000000)
#define REG_VCOUNT (*(vu16 *)0x04000006)
#define VRAM ((vu16 *)0x06000000)
#define SRAM ((vu8 *)0x0E000000)
#define MB4 0x400000u
#define TAG_OFS 0x100000u
#define BANK_REG(w) (*(vu16 *)(0x08FFFFF0u + 2u * (w)))

/* filled in by make_rom.py (see ROMINFO in crt0.s) */
extern const u32 rominfo_blocks;                         /* file size / 4MB */
extern const u8 pass_strip[], fail_strip[], wait_strip[]; /* 240x32 each */

static const u16 want_banks[4] = {15, 8, 13, 10};

static u32 tag_block(u32 base)
{
  const vu32 *t = (const vu32 *)(base + TAG_OFS);
  if (t[0] != 0x3038344Du || t[2] != ~t[1])
    return 0xFFFF; /* no tag here */
  return t[1];
}

static u32 end_word(u32 base)
{
  return *(const vu32 *)(base + MB4 - 4);
}

static void copy_strip(int row, const void *src)
{
  const vu32 *s = (const vu32 *)src;
  vu32 *d = (vu32 *)(VRAM + row * 32 * 240);
  int i;
  for (i = 0; i < 240 * 32 / 2; i++)
    d[i] = s[i];
}

static void fill_strip(int row, u16 color)
{
  vu16 *d = VRAM + row * 32 * 240;
  int i;
  for (i = 0; i < 240 * 32; i++)
    d[i] = color;
}

static void wait_vblank(void)
{
  while (REG_VCOUNT >= 160) ;
  while (REG_VCOUNT < 160) ;
}

static char result[16]; /* per-test 'P' or 'F' */
static int nres;

static void check(int ok) { result[nres++] = ok ? 'P' : 'F'; }

/* expected block for each window given the current banks */
static int windows_show(const u16 *banks)
{
  int w, ok = 1;
  for (w = 0; w < 4; w++)
  {
    u32 base = 0x09000000u + w * MB4;
    if (tag_block(base) != banks[w]) ok = 0;
    if (end_word(base) != (0xE0D00000u | banks[w])) ok = 0;
  }
  return ok;
}

static int mirrors_show(const u16 *banks)
{
  int w, ok = 1;
  for (w = 0; w < 4; w++)
  {
    /* wait-state mirrors: 0x0B000000 and 0x0D000000 follow the same windows */
    if (tag_block(0x0B000000u + w * MB4) != banks[w]) ok = 0;
    if (tag_block(0x0D000000u + w * MB4) != banks[w]) ok = 0;
  }
  return ok;
}

static int low_half_ok(void)
{
  int k, ok = 1;
  for (k = 0; k < 4; k++)
  {
    if (tag_block(0x08000000u + k * MB4) != (u32)k) ok = 0;
    if (tag_block(0x0A000000u + k * MB4) != (u32)k) ok = 0;
    if (tag_block(0x0C000000u + k * MB4) != (u32)k) ok = 0;
  }
  return ok;
}

static u16 cur[4] = {4, 5, 6, 7};
static u32 shown[5] = {0x10000, 0x10000, 0x10000, 0x10000, 0x10000};

static void run_switch_tests(void)
{
  int expanded = rominfo_blocks > 8;
  int w;

  /* 1: defaults are the plain mapping */
  check(windows_show(cur) && mirrors_show(cur) && low_half_ok());

  /* 2: bank number beyond the file is ignored (bank == size/4MB) */
  BANK_REG(0) = (u16)rominfo_blocks;
  check(windows_show(cur));

  /* 3: select new banks.  Ignored entirely when the file is <= 32MB. */
  for (w = 0; w < 4; w++)
    BANK_REG(w) = want_banks[w];
  if (expanded)
    for (w = 0; w < 4; w++) cur[w] = want_banks[w];
  check(windows_show(cur));

  /* 4: wait-state mirrors follow the windows */
  check(mirrors_show(cur));

  /* 5: 0x08000000-0x08FFFFFF still shows the first 16MB */
  check(low_half_ok());

  /* 6: 32-bit and 8-bit writes are not bank writes */
  *(vu32 *)0x08FFFFF0u = 3;
  *(vu8 *)0x08FFFFF2u = 3;
  check(windows_show(cur));

  /* 7: a window can show a block from the first 32MB as well */
  if (expanded)
  {
    BANK_REG(3) = 1;
    cur[3] = 1;
  }
  check(windows_show(cur));
  if (expanded)
  {
    BANK_REG(3) = want_banks[3];
    cur[3] = want_banks[3];
  }
}

static void save_results(int frame)
{
  int i;
  const char *hdr = "M480TEST";
  for (i = 0; i < 8; i++) SRAM[i] = hdr[i];
  for (i = 0; i < nres; i++) SRAM[8 + i] = result[i];
  SRAM[8 + nres] = ';';
  for (i = 0; i < 4; i++) SRAM[16 + i] = (u8)cur[i];
  SRAM[20] = (u8)rominfo_blocks;
  SRAM[21] = (u8)(frame > 255 ? 255 : frame);
}

int main(void)
{
  int frame = 0, w, all = 0;

  *(vu16 *)0x04000204 = 0x4317; /* WAITCNT: usual fast ROM timing */
  REG_DISPCNT = 3 | (1 << 10); /* mode 3, BG2 */
  fill_strip(4, 0);

  for (;;)
  {
    wait_vblank();

    if (frame == 30)
    {
      nres = 0;
      run_switch_tests();
      all = 1;
      for (w = 0; w < nres; w++)
        if (result[w] != 'P') all = 0;
    }

    /* every frame: show what each window currently holds (redrawn when it changes) */
    for (w = 0; w < 4; w++)
    {
      u32 base = 0x09000000u + w * MB4;
      u32 t = tag_block(base);
      if (t == shown[w]) continue;
      shown[w] = t;
      if (t == 0xFFFF)
        fill_strip(w, 0x001F); /* red: no valid tag visible */
      else
        copy_strip(w, (const void *)(base + TAG_OFS + 16));
    }

    if (frame >= 30)
    {
      /* keep re-checking (also after a state load) */
      if (!windows_show(cur)) all = 0;
      if (shown[4] != (u32)all) { shown[4] = all; copy_strip(4, all ? pass_strip : fail_strip); }
      save_results(frame);
    }
    else if (shown[4] != 2) { shown[4] = 2; copy_strip(4, wait_strip); }

    if (frame < 100000) frame++;
  }
}
