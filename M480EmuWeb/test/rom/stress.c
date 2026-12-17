/* M480 expanded ROM mapper stress test, for a 315MB file (same size as the real game).
 * Block b (b>=4) of the file holds words (b<<24)|(word index in block); the last
 * block (78) is only 3MB long.  The program switches the four 4MB windows to random
 * banks (4..78, sometimes the same bank in two windows), checks what each window and
 * its wait-state mirrors (0x0B.., 0x0D..) show, and tries out-of-range banks
 * (79, 200, 0x1234) that must be ignored.  Then a "hot" phase flips between two
 * bank sets (cache hits).  Result screen: green = all good, red = errors.
 * Row 1: rounds done (hex)   Row 2: errors (hex)   Row 3: first bad window/bank. */
typedef unsigned int u32; typedef unsigned short u16; typedef volatile u16 vu16;
#define REG(a) (*(vu16*)(a))
#define VRAM ((vu16*)0x06000000)
#define BANKREG(w) (*(vu16*)(0x08FFFFF0 + 2*(w)))
#define RGB(r,g,b) ((r)|((g)<<5)|((b)<<10))
#define LAST_BANK 78
#define LAST_WORDS 0xC0000            /* 3MB of 4MB valid in block 78 */

static const unsigned char font[16][5] = {
 {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},
 {7,5,7,5,7},{7,5,7,1,7},{7,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,7,4,7},{7,4,7,4,4} };
static void rect(int x,int y,int w,int h,u16 c){ int i,j; for(j=y;j<y+h;j++) for(i=x;i<x+w;i++) VRAM[j*240+i]=c; }
static void glyph(int x,int y,int g,int s,u16 c){ int r,b; for(r=0;r<5;r++) for(b=0;b<3;b++) if(font[g][r]&(4>>b)) rect(x+b*s,y+r*s,s,s,c); }
static void hex4(int x,int y,u32 v,int s,u16 c){ int i; for(i=0;i<4;i++) glyph(x+i*4*s,y,(v>>(12-4*i))&15,s,c); }

static u32 seed;   /* crt0 does not copy .data: globals are set in main */
static u32 rnd(void){ seed = seed * 1103515245u + 12345u; return seed >> 8; }

static u16 cur[4];
static u32 errors, rounds, first_bad;

static void check(int w)
{
  volatile u32 *win = (volatile u32*)(0x09000000 + w*0x400000);
  volatile u32 *m1  = (volatile u32*)(0x0B000000 + w*0x400000);
  volatile u32 *m2  = (volatile u32*)(0x0D000000 + w*0x400000);
  u32 b = cur[w], lim = (b == LAST_BANK) ? LAST_WORDS : 0x100000;
  u32 i1 = rnd() % lim, i2 = rnd() % lim, i3 = rnd() % lim, ok;
  ok = win[0] == (b<<24) && win[lim-1] == ((b<<24)|(lim-1)) && win[i1] == ((b<<24)|i1)
    && m1[i2] == ((b<<24)|i2) && m2[i3] == ((b<<24)|i3);
  if (!ok) { if (!errors) first_bad = (w << 8) | b; errors++; }
}

static void progress(void)
{
  rect(0,0,240,40,RGB(2,2,6));
  hex4(8,8,rounds,4,RGB(31,31,31));
  hex4(130,8,errors,4,errors ? RGB(31,8,8) : RGB(8,31,8));
}

int main(void){
  int w;
  seed = 0x480; errors = 0; first_bad = 0;
  for (w = 0; w < 4; w++) cur[w] = 4 + w;
  REG(0x04000000) = 0x0403;           /* mode 3, BG2 */
  REG(0x04000204) = 0x4014;
  rect(0,0,240,160,RGB(2,2,6));
  for (w = 0; w < 4; w++) check(w);   /* defaults 4..7 */
  /* random phase: 120 rounds of 4 window switches */
  for (rounds = 0; rounds < 120; rounds++) {
    for (w = 0; w < 4; w++) {
      u16 b = 4 + rnd() % (LAST_BANK - 3);
      if (w && (rnd() & 3) == 0) b = cur[w-1];       /* same bank in two windows */
      BANKREG(w) = b; cur[w] = b;
    }
    if ((rounds % 10) == 9) {                         /* out of range: ignored */
      static const u16 bad[3] = { LAST_BANK + 1, 200, 0x1234 };
      BANKREG(rounds & 3) = bad[(rounds / 10) % 3];
    }
    for (w = 0; w < 4; w++) check(w);
    progress();
  }
  /* hot phase: flip between two bank sets (should be cache hits, 8 slots) */
  {
    static const u16 set[2][4] = { {10,20,30,LAST_BANK}, {11,21,31,41} };
    int k;
    for (k = 0; k < 200; k++, rounds++) {
      for (w = 0; w < 4; w++) { BANKREG(w) = set[k&1][w]; cur[w] = set[k&1][w]; }
      for (w = 0; w < 4; w++) check(w);
      if ((k & 15) == 0) progress();
    }
  }
  /* back to defaults */
  for (w = 0; w < 4; w++) { BANKREG(w) = 4 + w; cur[w] = 4 + w; check(w); }
  rect(0,0,240,160, errors ? RGB(20,3,3) : RGB(3,18,5));
  hex4(8,8,rounds,5,RGB(31,31,31));
  hex4(8,50,errors,5,RGB(31,31,31));
  hex4(8,92,first_bad,5,RGB(31,31,0));
  for (;;) { while (REG(0x04000006) >= 160); while (REG(0x04000006) < 160); }
}
