/* M480 expanded ROM mapper test (48MB).  Each 4MB block b (b>=4) of the file is
 * filled with words (b<<24)|(offset_in_block/4).  The program switches the four
 * 4MB windows at 0x09000000 between blocks and checks what each window shows,
 * also through the wait-state mirrors (0x0B..., 0x0D...). Press A for the next step. */
typedef unsigned int u32; typedef unsigned short u16; typedef volatile u16 vu16;
#define REG(a) (*(vu16*)(a))
#define VRAM ((vu16*)0x06000000)
#define KEYS REG(0x04000130)
#define BANKREG(w) (*(vu16*)(0x08FFFFF0 + 2*(w)))
#define RGB(r,g,b) ((r)|((g)<<5)|((b)<<10))

static const unsigned char font[16+6][5] = {
 {7,5,5,5,7},{2,6,2,2,7},{7,1,7,4,7},{7,1,7,1,7},{5,5,7,1,1},{7,4,7,1,7},{7,4,7,5,7},{7,1,1,1,1},
 {7,5,7,5,7},{7,5,7,1,7},{7,5,7,5,5},{6,5,6,5,6},{7,4,4,4,7},{6,5,5,5,6},{7,4,7,4,7},{7,4,7,4,4},
 {0,0,0,0,0}, /*16 space*/ {5,5,7,5,5} /*17 H? unused*/, {7,4,7,1,7} /*18 S*/, {4,4,4,4,7}/*19 L*/,
 {5,7,7,5,5} /*20 M*/, {1,1,1,5,2} /*21 check*/ };

static void rect(int x,int y,int w,int h,u16 c){ int i,j; for(j=y;j<y+h;j++) for(i=x;i<x+w;i++) VRAM[j*240+i]=c; }
static void glyph(int x,int y,int g,int s,u16 c){ int r,b; for(r=0;r<5;r++) for(b=0;b<3;b++) if(font[g][r]&(4>>b)) rect(x+b*s,y+r*s,s,s,c); }
static void hex2(int x,int y,u32 v,int s,u16 c){ glyph(x,y,(v>>4)&15,s,c); glyph(x+4*s,y,v&15,s,c); }

static void vsync(void){ while(REG(0x04000006)>=160); while(REG(0x04000006)<160); }

static void beep(int f){ REG(0x04000084)=0x80; REG(0x04000080)=0x1177; REG(0x04000082)=2;
  REG(0x04000060)=0; REG(0x04000062)=0xF780; REG(0x04000064)=0x8000|f; }

static const u16 steps[][4] = { {4,5,6,7}, {8,9,10,11}, {11,8,4,9}, {12,40,3,10} };
/* step 3: bank 12 and 40 are past the end of a 48MB file -> ignored (keep 11 and 8);
 * bank 3 is valid (file 12MB..16MB, front area: no pattern, shows code/zeros) */
static const u16 expect[][4] = { {4,5,6,7}, {8,9,10,11}, {11,8,4,9}, {11,8,3,10} };

int main(void){
  int step = 0, w, prev = 0x3FF;
  volatile unsigned char *sram = (volatile unsigned char*)0x0E000000;
  int boots;
  /* SRAM boot counter: proves the battery save survives a reload */
  if (sram[1] != 0x48 || sram[2] != 0x80) { sram[0] = 0; sram[1] = 0x48; sram[2] = 0x80; }
  boots = sram[0] + 1; sram[0] = boots;
  REG(0x04000000) = 0x0403;           /* mode 3, BG2 */
  REG(0x04000204) = 0x4014;           /* WAITCNT like most games */
  for(;;){
    int ok_all = 1;
    if (step > 0) for(w=0;w<4;w++) BANKREG(w) = steps[step][w];
    rect(0,0,240,160,RGB(2,2,6));
    glyph(4,4,18,3,RGB(31,31,31)); hex2(16,4,step,3,RGB(31,31,0));      /* S<step> */
    for(w=0;w<4;w++){
      volatile u32 *win = (volatile u32*)(0x09000000 + w*0x400000);
      volatile u32 *m1 = (volatile u32*)(0x0B000000 + w*0x400000);
      volatile u32 *m2 = (volatile u32*)(0x0D000000 + w*0x400000);
      u32 e = expect[step][w];
      u32 a = win[0], b = win[0x80000], c = win[0xFFFFF];
      u32 seen = a >> 24;
      int ok;
      if (e >= 4)
        ok = a==((e<<24)|0) && b==((e<<24)|0x80000) && c==((e<<24)|0xFFFFF) && m1[0x1234]==win[0x1234] && m2[0xABCDE]==win[0xABCDE];
      else { /* front block: compare with the 0x08 mapping of the same file area */
        volatile u32 *f = (volatile u32*)(0x08000000 + e*0x400000);
        ok = win[0]==f[0] && win[0x5555]==f[0x5555] && win[0xFFFFF]==f[0xFFFFF]; seen = ok ? e : 0xEE; }
      if(!ok) ok_all = 0;
      int y = 26 + w*32;
      rect(0,y,240,28, ok ? RGB(2,14,4) : RGB(18,2,2));
      glyph(6,y+4,w,4,RGB(31,31,31));                   /* window number */
      hex2(30,y+4,e,4,RGB(20,20,31));                   /* expected bank */
      hex2(80,y+4,seen,4,RGB(31,31,31));                /* bank seen at window start */
      hex2(130,y+4,(e>=4? (c>>24):seen),4,RGB(31,31,31)); /* bank seen at window end */
      if (ok) glyph(200,y+4,21,4,RGB(31,31,31)); else glyph(200,y+4,14,4,RGB(31,31,31));
    }
    rect(60,4,120,15, ok_all ? RGB(4,20,6) : RGB(20,4,4));
    glyph(190,4,18,3,RGB(31,31,31)); hex2(202,4,boots,3,RGB(120>>3,214>>3,190>>3));   /* boot count from SRAM */
    beep(ok_all ? 1900 : 1200);
    /* wait for A press (release then press) */
    for(;;){ u16 k = KEYS; vsync(); if(!(k&1) && (prev&1)) { prev=k; break; } prev=k; }
    step = (step + 1) & 3;
    if (step == 0) for(w=0;w<4;w++) BANKREG(w) = 4 + w;
  }
}
