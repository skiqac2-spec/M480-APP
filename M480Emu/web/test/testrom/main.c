/* M480 확장 롬 매퍼 시험 롬.
 * make_rom.py 가 48MB 파일을 만든다. 모든 32KB 페이지 끝(0x7FF0)에
 * 'M480' 표시, 4MB 블록 번호, 페이지 번호가 들어 있다.
 * 이 프로그램은 뱅크를 바꿔 가며 창 4개가 올바른 블록을 보여 주는지
 * 여러 페이지와 대기 상태 미러(0x0B, 0x0D)에서 확인하고 화면에 표시한다. */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef volatile u16 vu16;
typedef volatile u8 vu8;

#define REG_DISPCNT (*(vu16 *)0x04000000)
#define REG_VCOUNT  (*(vu16 *)0x04000006)
#define REG_KEYS    (*(vu16 *)0x04000130)
#define VRAM        ((vu16 *)0x06000000)
#define SRAM        ((vu8 *)0x0E000000)
#define MB4         0x400000u
#define MAGIC       0x3038344Du   /* "M480" */

static u16 rgb(u32 r, u32 g, u32 b) { return (u16)(r | (g << 5) | (b << 10)); }

static const u16 pal[12] = {
  0x001F, 0x03E0, 0x7C00, 0x03FF, 0x7FE0, 0x7C1F,
  0x2D7F, 0x5EF7, 0x0217, 0x4210, 0x7E10, 0x02BF };

/* 3x5 글꼴: 위쪽 줄부터 3비트씩 */
static u16 glyph(char c)
{
  switch (c) {
  case '0': return 075557; case '1': return 026227; case '2': return 071747;
  case '3': return 071717; case '4': return 055711; case '5': return 074717;
  case '6': return 074757; case '7': return 071111; case '8': return 075757;
  case '9': return 075717; case 'A': return 075755; case 'B': return 065656;
  case 'C': return 074447; case 'D': return 065556; case 'E': return 074647;
  case 'F': return 074644; case 'G': return 074557; case 'H': return 055755;
  case 'I': return 072227; case 'K': return 055655; case 'L': return 044447;
  case 'M': return 057555; case 'N': return 065555; case 'O': return 075557;
  case 'P': return 075744; case 'R': return 075655; case 'S': return 074717;
  case 'T': return 072222; case 'U': return 055557; case 'W': return 055775;
  case 'X': return 055255; case 'Y': return 055222; case '=': return 007070;
  case '-': return 000700; case ':': return 002020;
  default: return 0;
  }
}

static void rect(int x, int y, int w, int h, u16 c)
{
  int i, j;
  for (j = y; j < y + h; j++)
    for (i = x; i < x + w; i++)
      VRAM[j * 240 + i] = c;
}

static int text(int x, int y, const char *s, int sc, u16 c)
{
  for (; *s; s++, x += 4 * sc) {
    u16 g = glyph(*s);
    int r, k;
    for (r = 0; r < 5; r++)
      for (k = 0; k < 3; k++)
        if (g & (1 << ((4 - r) * 3 + (2 - k))))
          rect(x + k * sc, y + r * sc, sc, sc, c);
  }
  return x;
}

static void num2(char *d, u32 v) { d[0] = '0' + (v / 10) % 10; d[1] = '0' + v % 10; d[2] = 0; }

/* 주소 a 가 있는 32KB 페이지의 표시를 읽는다 */
static int check(u32 a, u32 block, u32 page)
{
  volatile u32 *m = (volatile u32 *)((a & ~0x7FFFu) + 0x7FF0);
  return m[0] == MAGIC && m[1] == block && m[2] == page;
}
static u32 block_at(u32 a)
{
  volatile u32 *m = (volatile u32 *)((a & ~0x7FFFu) + 0x7FF0);
  return m[0] == MAGIC ? m[1] : 99;
}

static void set_bank(u32 w, u32 b) { *(vu16 *)(0x08FFFFF0 + 2 * w) = (u16)b; }

static void vsync(void)
{
  while (REG_VCOUNT >= 160);
  while (REG_VCOUNT < 160);
}

static const u8 plan[4][4] = { {4, 5, 6, 7}, {8, 11, 9, 10}, {0, 1, 2, 3}, {11, 10, 9, 8} };

int main(void)
{
  u32 frame = 0, phase = 0, boots, w, i;
  char buf[24];

  REG_DISPCNT = 3 | (1 << 10);   /* 모드 3, BG2 */

  /* SRAM 부팅 횟수 (0xFFF0: 32KB 위쪽이라 64KB SRAM 이 필요) */
  if (SRAM[0xFFF2] != 'M' || SRAM[0xFFF3] != '4') { SRAM[0xFFF0] = 0; SRAM[0xFFF1] = 0; SRAM[0xFFF2] = 'M'; SRAM[0xFFF3] = '4'; }
  boots = SRAM[0xFFF0] | (SRAM[0xFFF1] << 8);
  boots++;
  SRAM[0xFFF0] = boots & 0xFF; SRAM[0xFFF1] = boots >> 8;

  u32 prev = 0xFFFFFFFF;
  u32 nblk = *(volatile u32 *)(0x08000000 + 0x7FFC);   /* 파일의 4MB 블록 수 */
  for (;;) {
    u32 ok_all = 1, fok = 1, okw[4], got[4], sig;
    u16 k;
    const u8 *exp;
    vsync();
    if (frame % 40 == 0) {
      phase = frame == 0 ? 0 : 1 + ((frame / 40) - 1) % 3;
      if (phase) {
        for (w = 0; w < 4; w++) set_bank(w, plan[phase][w]);
        if (phase == 2) set_bank(3, 99);   /* 파일 밖 번호: 무시되어야 함 */
      }
    }
    frame++;
    exp = plan[phase];
    if (nblk <= 8) exp = plan[0];        /* 32MB 이하 파일: 뱅크 쓰기는 모두 무시되어야 함 */

    /* 앞 16MB: 블록 0~3 이 그대로 (0x0A 미러 포함) */
    for (i = 0; i < 4; i++)
      fok &= check(0x08000000 + i * MB4 + 3 * 0x8000, i, 3) &&
             check(0x0A000000 + i * MB4 + 9 * 0x8000, i, 9);
    ok_all &= fok;
    /* 창 4개: 여러 페이지 + 대기 상태 미러 0x0B, 0x0D */
    for (w = 0; w < 4; w++) {
      u32 base = 0x09000000 + w * MB4;
      got[w] = block_at(base);
      okw[w] = check(base, exp[w], 0) && check(base + 1 * 0x8000, exp[w], 1) &&
               check(base + 64 * 0x8000, exp[w], 64) && check(base + 127 * 0x8000, exp[w], 127) &&
               check(0x0B000000 + w * MB4 + 5 * 0x8000, exp[w], 5) &&
               check(0x0D000000 + w * MB4 + 6 * 0x8000, exp[w], 6);
      ok_all &= okw[w];
    }
    k = ~REG_KEYS & 0x3FF;
    sig = phase | (fok << 3) | (k << 4) | (okw[0] << 14) | (okw[1] << 15) | (okw[2] << 16) | (okw[3] << 17) |
          ((got[0] + got[1] * 3 + got[2] * 7 + got[3] * 13) << 18);
    if (sig == prev) continue;            /* 바뀐 것이 없으면 다시 그리지 않음 (깜빡임 방지) */
    prev = sig;

    rect(0, 0, 240, 160, rgb(2, 2, 5));
    text(4, 3, "PHASE", 2, 0x7FFF);
    buf[0] = '0' + phase; buf[1] = 0; text(48, 3, buf, 2, 0x7FFF);
    text(62, 3, "BOOT", 2, 0x7FFF);
    num2(buf, boots); text(96, 3, buf, 2, 0x7FFF);
    num2(buf, nblk * 4); text(116, 3, buf, 1, 0x5294);
    text(136, 3, fok ? "FRONT OK" : "FRONT NG", 2, fok ? 0x03E0 : 0x001F);
    for (w = 0; w < 4; w++) {
      int y = 18 + w * 26;
      rect(4, y, 36, 22, got[w] < 12 ? pal[got[w]] : 0);
      buf[0] = 'W'; buf[1] = '0' + w; buf[2] = 0;
      text(46, y + 4, buf, 3, 0x7FFF);
      text(76, y + 4, "B", 3, 0x7FFF);
      num2(buf, got[w]); text(90, y + 4, buf, 3, 0x7FFF);
      text(118, y + 4, "WANT", 2, 0x5294);
      num2(buf, exp[w]); text(152, y + 4, buf, 2, 0x5294);
      text(180, y + 4, okw[w] ? "OK" : "NG", 3, okw[w] ? 0x03E0 : 0x001F);
    }
    {
      static const char *nm[10] = { "A", "B", "SE", "ST", "RT", "LT", "UP", "DN", "R", "L" };
      int x = text(4, 124, "KEY", 2, 0x5294) + 4;
      for (i = 0; i < 10; i++)
        if (k & (1 << i)) x = text(x, 124, nm[i], 2, 0x7FE0) + 4;
    }
    rect(148, 120, 90, 36, ok_all ? 0x02E0 : 0x0018);
    text(156, 128, ok_all ? "PASS" : "FAIL", 5, 0x7FFF);
  }
}
