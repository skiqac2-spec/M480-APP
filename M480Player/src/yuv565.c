/* M480Player - YUV 4:2:0 -> RGB565 with scaling, rotation (0/90/180/270)
 * and optional crop-to-fill. Plain C (tested on the PC). */
#include "yuv565.h"
#include <string.h>

static unsigned short g_rt[1024], g_gt[1024], g_bt[1024];
static int g_yt[256], g_rv[256], g_gu[256], g_gv[256], g_bu[256];
static int g_done;
#define CLIPOFS 384

void yuv565_init(void)
{
	int i;
	if (g_done) return;
	for (i = 0; i < 1024; i++) {
		int v = i - CLIPOFS;
		if (v < 0) v = 0;
		if (v > 255) v = 255;
		g_rt[i] = (unsigned short)((v >> 3) << 11);
		g_gt[i] = (unsigned short)((v >> 2) << 5);
		g_bt[i] = (unsigned short)(v >> 3);
	}
	for (i = 0; i < 256; i++) {
		g_yt[i] = 298 * (i - 16) + 128 + (CLIPOFS << 8);
		g_rv[i] = 409 * (i - 128);
		g_gu[i] = 100 * (i - 128);
		g_gv[i] = 208 * (i - 128);
		g_bu[i] = 516 * (i - 128);
	}
	g_done = 1;
}

static inline unsigned short px(int y, int u, int v)
{
	int yy = g_yt[y];
	return (unsigned short)(g_rt[(yy + g_rv[v]) >> 8] | g_gt[(yy - g_gu[u] - g_gv[v]) >> 8] | g_bt[(yy + g_bu[u]) >> 8]);
}

#define MAXW 1024
void yuv565_draw(const unsigned char *const data[3], const int ls[3], int fw, int fh,
                 unsigned short *dst, int w, int h, int dstride,
                 int rot, int fill, int aw, int ah)
{
	static int map[MAXW];
	int DW, DH, x, y;
	long cx0, cy0, cw, ch;   /* visible part, display space, 16.16 */
	if (w <= 0 || h <= 0 || w > MAXW || fw <= 0 || fh <= 0) return;
	if (!g_done) yuv565_init();
	if (rot == 90 || rot == 270) { DW = fh; DH = fw; } else { DW = fw; DH = fh; }
	cx0 = cy0 = 0;
	cw = (long)DW << 16;
	ch = (long)DH << 16;
	if (fill && aw > 0 && ah > 0) {
		/* keep the middle part that has the box's shape (aw:ah = true picture shape) */
		if ((long long)aw * h > (long long)ah * w) {
			cw = (long)((((long long)DW << 16) * w * ah) / ((long long)h * aw));
			cx0 = (((long)DW << 16) - cw) / 2;
		} else {
			ch = (long)((((long long)DH << 16) * h * aw) / ((long long)w * ah));
			cy0 = (((long)DH << 16) - ch) / 2;
		}
	}
	if (rot == 0 || rot == 180) {
		for (x = 0; x < w; x++) {
			int u = (int)((cx0 + (long long)cw * x / w) >> 16);
			if (u >= DW) u = DW - 1;
			map[x] = rot ? fw - 1 - u : u;
		}
		for (y = 0; y < h; y++) {
			int v = (int)((cy0 + (long long)ch * y / h) >> 16), sy;
			const unsigned char *py, *pu, *pv;
			unsigned short *o = dst + y * dstride;
			if (v >= DH) v = DH - 1;
			sy = rot ? fh - 1 - v : v;
			py = data[0] + sy * ls[0];
			pu = data[1] + (sy >> 1) * ls[1];
			pv = data[2] + (sy >> 1) * ls[2];
			for (x = 0; x < w; x++) {
				int sx = map[x], cx = sx >> 1;
				o[x] = px(py[sx], pu[cx], pv[cx]);
			}
		}
	} else {
		/* 90: display(u,v) = frame(v, fh-1-u)   270: display(u,v) = frame(fw-1-v, u) */
		for (x = 0; x < w; x++) {
			int u = (int)((cx0 + (long long)cw * x / w) >> 16);
			if (u >= DW) u = DW - 1;
			map[x] = rot == 90 ? fh - 1 - u : u;        /* frame row */
		}
		for (y = 0; y < h; y++) {
			int v = (int)((cy0 + (long long)ch * y / h) >> 16), sx, cx;
			unsigned short *o = dst + y * dstride;
			if (v >= DH) v = DH - 1;
			sx = rot == 90 ? v : fw - 1 - v;              /* frame column */
			cx = sx >> 1;
			for (x = 0; x < w; x++) {
				int sy = map[x];
				o[x] = px(data[0][sy * ls[0] + sx], data[1][(sy >> 1) * ls[1] + cx], data[2][(sy >> 1) * ls[2] + cx]);
			}
		}
	}
}
