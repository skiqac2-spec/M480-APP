/* M480Player - player: file -> FFmpeg (any container/codec) -> waveOut (sound
 * is the clock) + RGB565 GDI picture with rotation for landscape viewing,
 * automatic picture shape, picture-in-picture.  Based on the M480Tube player. */
#include "util.h"
#include "player.h"
#include "media.h"
#include "yuv565.h"
#include <stdio.h>
#include <stdarg.h>
#include <mmsystem.h>
#include <libavutil/cpu.h>

#ifdef _WIN32_WCE
#define GDIFLUSH()
#define THREAD_FLAGS 0x00010000 /* STACK_SIZE_PARAM_IS_A_RESERVATION */
#define TXT_ELLIPSIS 0
#else
#define GDIFLUSH() GdiFlush()
#define THREAD_FLAGS 0
#define TXT_ELLIPSIS DT_END_ELLIPSIS
#endif

#define OUT_RATE 22050
#define NBUF 8
#define BUFSAMP 2048

/* ------------------------------------------------------------------ */
/* log file next to the exe                                            */
/* ------------------------------------------------------------------ */
static CRITICAL_SECTION g_lcs;
static int g_linit;
static long g_lsize;

void plog_init(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	InitializeCriticalSection(&g_lcs);
	g_linit = 1;
	app_path(p, L"m480player_log.txt");
	f = _wfopen(p, L"wb");
	if (f) { fputs("M480Player log\r\n", f); fclose(f); }
}

void plog(const char *fmt, ...)
{
	char line[512];
	va_list ap;
	WCHAR p[MAX_PATH];
	FILE *f;
	int n;
	if (!g_linit) return;
	n = _snprintf(line, 20, "[%lu] ", (unsigned long)(GetTickCount() / 100));
	if (n < 0) n = 0;
	va_start(ap, fmt);
	_vsnprintf(line + n, sizeof line - n - 3, fmt, ap);
	va_end(ap);
	line[sizeof line - 3] = 0;
	strcat(line, "\r\n");
	EnterCriticalSection(&g_lcs);
	if (g_lsize < 200000) {
		app_path(p, L"m480player_log.txt");
		f = _wfopen(p, L"ab");
		if (f) { fputs(line, f); fclose(f); g_lsize += (long)strlen(line); }
	}
	LeaveCriticalSection(&g_lcs);
}

/* ------------------------------------------------------------------ */
/* Player                                                              */
/* ------------------------------------------------------------------ */
struct Player {
	HWND hwnd;
	char *title;
	WCHAR *vpath, *apath;
	volatile long dur_ms;
	int srcw, srch;               /* shape of the picture as shown */
	int rot;
	char info[160];               /* "h264 640x360 · aac 44kHz" */
	char vinfo[80], ainfo[80];
	int has_audio;
	volatile int novideo;         /* nothing to show: sound only */
	char vmsg[200];               /* why there is no picture */
	HANDLE vth, ath;
	volatile int quit;
	volatile int state;
	char msg[600];
	volatile int paused;
	long resume_note;
	volatile int bg;              /* screen off / PiP tucked away: sound only */
	int pip, pip_hidden, pip_ori;
	DWORD idle_tick;
	volatile LONG seek_gen;
	volatile long seek_ms;
	CRITICAL_SECTION cs;          /* drawing + shared state */

	/* clock */
	HWAVEOUT hwo;
	volatile int audio_dead, audio_started, aeof_done, noaudio;
	volatile long abase_ms;
	long sbase_ms;
	DWORD sbase_tick;
	int sclock_on;
	volatile long vpos_ms;
	volatile int veof;

	/* display */
	int ori, ori_mode, land_ori, ori_user;
	int SW, SH, LW, LH;
	HBITMAP sdib, ldib, sold, lold;
	unsigned short *sbits, *lbits;
	HDC sdc, ldc;
	int sstride, lstride;
	HFONT font, fontb, fontbig;
	RECT vrect;
	unsigned short *vframe;
	int vfw, vfh;
	int have_frame;
	AVFrame *last;                /* last picture (YUV 4:2:0), redrawn after a layout change */
	int ovl, need_clear;
	DWORD ovl_tick;
	int drag;
	long drag_ms;
	int show_stats;
	int fps, fcount, dropped;
	DWORD ftick;
	int frames_since_seek;
	int fill;
	int has_next;
	char toast[80];
	DWORD toast_tick;
};

#define TB 30
#define BB 74

static long clock_ms(Player *p)
{
	if (p->has_audio && !p->audio_dead) {
		MMTIME mt;
		if (!p->audio_started) return p->abase_ms;
		mt.wType = TIME_BYTES;
		if (waveOutGetPosition(p->hwo, &mt, sizeof mt) != MMSYSERR_NOERROR) return p->abase_ms;
		return p->abase_ms + (long)((long long)(mt.u.cb / 4) * 1000 / OUT_RATE);
	}
	if (!p->sclock_on) return p->sbase_ms;
	return p->sbase_ms + (long)(GetTickCount() - p->sbase_tick);
}

static void sclock_set(Player *p, long ms, int run)
{
	p->sbase_ms = ms;
	p->sbase_tick = GetTickCount();
	p->sclock_on = run;
}

static void set_error(Player *p, const char *m)
{
	EnterCriticalSection(&p->cs);
	if (p->state != PS_ERROR) {
		strncpy(p->msg, m, sizeof p->msg - 1);
		p->state = PS_ERROR;
		plog("error: %s", m);
	}
	LeaveCriticalSection(&p->cs);
	InvalidateRect(p->hwnd, NULL, FALSE);
}

/* ---------------- layout ---------------- */
/* landscape, PiP and tall pictures use the whole screen with the controls floating
   on top; a wide picture held upright sits above the controls */
static int floating(Player *p)
{
	if (p->pip) return 1;
	if (p->novideo) return 0;
	return p->ori != ORI_PORTRAIT || p->srch > p->srcw;
}

static void draw_last(Player *p)
{
	const AVFrame *f = p->last;
	if (!f || !p->vframe) return;
	yuv565_draw((const unsigned char *const *)f->data, f->linesize, f->width, f->height,
	            p->vframe, p->vfw, p->vfh, p->vfw, p->rot, p->fill && floating(p) && !p->pip, p->srcw, p->srch);
	p->have_frame = 1;
}

static void layout(Player *p)
{
	int aw = p->srcw > 0 ? p->srcw : 16, ah = p->srch > 0 ? p->srch : 9;
	int ax, ay, AW, AH, vw, vh;
	if (floating(p)) { ax = 0; ay = 0; AW = p->LW; AH = p->LH; }
	else { ax = 0; ay = TB; AW = p->LW; AH = p->LH - TB - BB; }
	if (AW < 16) AW = 16;
	if (AH < 16) AH = 16;
	if (p->fill && floating(p) && !p->pip) { vw = AW; vh = AH; }
	else {
		/* the largest box with the picture's own shape that fits */
		vw = AW;
		vh = (int)((long)AW * ah / aw);
		if (vh > AH) { vh = AH; vw = (int)((long)AH * aw / ah); }
	}
	if (vw > 1024) vw = 1024;
	if (vw < 2) vw = 2;
	if (vh < 2) vh = 2;
	if (floating(p)) SetRect(&p->vrect, ax + (AW - vw) / 2, ay + (AH - vh) / 2, ax + (AW - vw) / 2 + vw, ay + (AH - vh) / 2 + vh);
	else SetRect(&p->vrect, ax + (AW - vw) / 2, ay, ax + (AW - vw) / 2 + vw, ay + vh);
	if (vw != p->vfw || vh != p->vfh || !p->vframe) {
		free(p->vframe);
		p->vframe = (unsigned short *)calloc((size_t)vw * vh, 2);
		p->vfw = vw;
		p->vfh = vh;
		p->have_frame = 0;
	}
	draw_last(p);
	p->need_clear = 1;
}

static int bottom_y(Player *p)
{
	return floating(p) ? p->LH - BB : (p->novideo ? p->LH / 2 - BB / 2 : p->vrect.bottom);
}

static HBITMAP make_dib(HDC ref, int w, int h, unsigned short **bits)
{
	struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
	memset(&bi, 0, sizeof bi);
	bi.h.biSize = sizeof(BITMAPINFOHEADER);
	bi.h.biWidth = w;
	bi.h.biHeight = -h;
	bi.h.biPlanes = 1;
	bi.h.biBitCount = 16;
	bi.h.biCompression = BI_BITFIELDS;
	bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
	return CreateDIBSection(ref, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)bits, NULL, 0);
}

static void free_surfaces(Player *p)
{
	if (p->sdc) { SelectObject(p->sdc, p->sold); DeleteDC(p->sdc); p->sdc = NULL; }
	if (p->sdib) { DeleteObject(p->sdib); p->sdib = NULL; }
	if (p->ldc) { SelectObject(p->ldc, p->lold); DeleteDC(p->ldc); p->ldc = NULL; }
	if (p->ldib) { DeleteObject(p->ldib); p->ldib = NULL; }
	p->sbits = p->lbits = NULL;
}

/* must be called with p->cs held */
static void make_surfaces(Player *p)
{
	RECT r;
	HDC dc;
	free_surfaces(p);
	GetClientRect(p->hwnd, &r);
	p->SW = r.right > 0 ? r.right : 1;
	p->SH = r.bottom > 0 ? r.bottom : 1;
	dc = GetDC(p->hwnd);
	p->sdib = make_dib(dc, p->SW, p->SH, &p->sbits);
	p->sdc = CreateCompatibleDC(dc);
	p->sold = (HBITMAP)SelectObject(p->sdc, p->sdib);
	p->sstride = ((p->SW * 2 + 3) & ~3) / 2;
	if (p->ori == ORI_PORTRAIT) {
		p->LW = p->SW; p->LH = p->SH;
	} else {
		p->LW = p->SH; p->LH = p->SW;
		p->ldib = make_dib(dc, p->LW, p->LH, &p->lbits);
		p->ldc = CreateCompatibleDC(dc);
		p->lold = (HBITMAP)SelectObject(p->ldc, p->ldib);
		p->lstride = ((p->LW * 2 + 3) & ~3) / 2;
	}
	ReleaseDC(p->hwnd, dc);
	layout(p);
}

/* ---------------- overlay drawing ---------------- */
static void fill(HDC dc, int l, int t, int r, int b, COLORREF c)
{
	RECT rc;
	HBRUSH br = CreateSolidBrush(c);
	SetRect(&rc, l, t, r, b);
	FillRect(dc, &rc, br);
	DeleteObject(br);
}

static void text_u8(HDC dc, const char *s, RECT *r, UINT fmt)
{
	WCHAR *w = utf8_to_w(s, -1, NULL);
	if (!w) return;
	glyph_fix(w);
	DrawTextW(dc, w, -1, r, fmt);
	free(w);
}

static void fmt_time(char *o, long ms)
{
	long s = ms / 1000;
	if (s < 0) s = 0;
	if (s >= 3600) sprintf(o, "%ld:%02ld:%02ld", s / 3600, (s / 60) % 60, s % 60);
	else sprintf(o, "%ld:%02ld", s / 60, s % 60);
}

static void draw_button(HDC dc, const RECT *r, const char *label, int hi)
{
	RECT rc = *r;
	fill(dc, r->left, r->top, r->right, r->bottom, hi ? RGB(200, 40, 40) : RGB(60, 60, 60));
	text_u8(dc, label, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* top bar: [< 목록] title ... [PIP] [비율] [회전] */
static void top_rects(Player *p, RECT *back, RECT *pip, RECT *fit, RECT *rot)
{
	SetRect(back, 2, 2, 58, TB - 2);
	SetRect(rot, p->LW - 50, 2, p->LW - 2, TB - 2);
	SetRect(fit, p->LW - 100, 2, p->LW - 54, TB - 2);
	SetRect(pip, p->LW - 146, 2, p->LW - 104, TB - 2);
}

/* bottom bar: track, then [-10초] [play] [+10초] ([다음]) */
static void play_rects(Player *p, RECT *rew, RECT *play, RECT *fwd, RECT *next, RECT *track)
{
	int y = bottom_y(p), n = p->has_next ? 4 : 3, bw, gap = 6, x;
	bw = (p->LW - 16 - (n - 1) * gap) / n;
	if (bw > 62) bw = 62;
	x = (p->LW - (n * bw + (n - 1) * gap)) / 2;
	SetRect(track, 8, y + 22, p->LW - 8, y + 38);
	SetRect(rew, x, y + 42, x + bw, y + BB - 4); x += bw + gap;
	SetRect(play, x, y + 42, x + bw, y + BB - 4); x += bw + gap;
	SetRect(fwd, x, y + 42, x + bw, y + BB - 4); x += bw + gap;
	if (p->has_next) SetRect(next, x, y + 42, x + bw, y + BB - 4);
	else SetRect(next, -100, -100, -100, -100);
}

static long cur_pos(Player *p)
{
	long pos = p->drag ? p->drag_ms : clock_ms(p);
	if (p->state == PS_LOADING) pos = p->seek_ms;
	if (pos < 0) pos = 0;
	if (p->dur_ms > 0 && pos > p->dur_ms) pos = p->dur_ms;
	return pos;
}

static void draw_music(Player *p, HDC dc)
{
	/* sound-only file: a big note and the title in the picture area */
	RECT rc;
	int top = TB, bot = bottom_y(p);
	fill(dc, 0, top, p->LW, bot, RGB(16, 16, 24));
	SelectObject(dc, p->fontbig);
	SetTextColor(dc, RGB(230, 60, 60));
	SetRect(&rc, 0, top + 6, p->LW, bot - 40);
	DrawTextW(dc, p->vmsg[0] ? L"!" : L"\x266A", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	SelectObject(dc, p->font);
	SetTextColor(dc, RGB(220, 220, 220));
	SetRect(&rc, 8, bot - 40, p->LW - 8, bot - 4);
	text_u8(dc, p->vmsg[0] ? p->vmsg : "소리만 있는 파일", &rc, DT_CENTER | DT_WORDBREAK | DT_NOPREFIX);
}

static void draw_overlay(Player *p, HDC dc)
{
	RECT rc, rew, play, fwd, next, track, back, pip, fit, rot;
	char t1[24], t2[24], line[900];
	int y = bottom_y(p);
	long pos = cur_pos(p);
	const char *st = "";
	SetBkMode(dc, TRANSPARENT);
	SetTextColor(dc, RGB(255, 255, 255));
	SelectObject(dc, p->font);
	/* top bar */
	top_rects(p, &back, &pip, &fit, &rot);
	fill(dc, 0, 0, p->LW, TB, RGB(28, 28, 28));
	draw_button(dc, &back, "< 목록", 0);
	if (!p->novideo) {
		draw_button(dc, &rot, "회전", 0);
		draw_button(dc, &fit, p->fill ? "채움" : "비율", 0);
	}
	draw_button(dc, &pip, "PIP", 0);
	SetRect(&rc, 62, 0, pip.left - 4, TB);
	text_u8(dc, p->title, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | TXT_ELLIPSIS | DT_NOPREFIX);
	if (p->novideo && p->state != PS_ERROR) draw_music(p, dc);
	/* bottom bar */
	fill(dc, 0, y, p->LW, y + BB, RGB(28, 28, 28));
	fmt_time(t1, pos);
	fmt_time(t2, p->dur_ms);
	_snprintf(line, sizeof line, "%s / %s", t1, t2);
	SetRect(&rc, 8, y + 2, p->LW - 8, y + 20);
	text_u8(dc, line, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	switch (p->state) {
	case PS_LOADING: st = "불러오는 중..."; break;
	case PS_PAUSED: st = "일시정지"; break;
	case PS_ENDED: st = "끝"; break;
	case PS_ERROR: st = "오류"; break;
	}
	if (p->state == PS_PLAYING && p->show_stats && !p->novideo) {
		_snprintf(line, sizeof line, "%dx%d %dfps", p->last ? p->last->width : 0, p->last ? p->last->height : 0, p->fps);
		line[sizeof line - 1] = 0;
		st = line;
	}
	SetRect(&rc, 8, y + 2, p->LW - 8, y + 20);
	text_u8(dc, st, &rc, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
	play_rects(p, &rew, &play, &fwd, &next, &track);
	fill(dc, track.left, track.top + 5, track.right, track.bottom - 5, RGB(90, 90, 90));
	if (p->dur_ms > 0) {
		int w = track.right - track.left;
		int bx = (int)((long long)pos * w / p->dur_ms);
		if (bx > w) bx = w;
		fill(dc, track.left, track.top + 5, track.left + bx, track.bottom - 5, RGB(230, 30, 30));
		fill(dc, track.left + bx - 4, track.top, track.left + bx + 4, track.bottom, RGB(255, 255, 255));
	}
	draw_button(dc, &rew, "-10초", 0);
	draw_button(dc, &fwd, "+10초", 0);
	if (p->has_next) draw_button(dc, &next, "다음", p->state == PS_ENDED);
	draw_button(dc, &play, "", 0);
	if (p->paused || p->state == PS_ENDED) {
		POINT tri[3];
		HBRUSH br = CreateSolidBrush(RGB(255, 255, 255)), ob;
		HPEN pen = (HPEN)GetStockObject(NULL_PEN), op;
		int cx = (play.left + play.right) / 2, cy = (play.top + play.bottom) / 2;
		tri[0].x = cx - 7; tri[0].y = cy - 9;
		tri[1].x = cx - 7; tri[1].y = cy + 9;
		tri[2].x = cx + 9; tri[2].y = cy;
		ob = (HBRUSH)SelectObject(dc, br);
		op = (HPEN)SelectObject(dc, pen);
		Polygon(dc, tri, 3);
		SelectObject(dc, ob);
		SelectObject(dc, op);
		DeleteObject(br);
	} else {
		int cx = (play.left + play.right) / 2, cy = (play.top + play.bottom) / 2;
		fill(dc, cx - 8, cy - 9, cx - 3, cy + 9, RGB(255, 255, 255));
		fill(dc, cx + 3, cy - 9, cx + 8, cy + 9, RGB(255, 255, 255));
	}
	if (p->toast[0] && GetTickCount() - p->toast_tick < 2500) {
		RECT tr;
		int cy = (TB + bottom_y(p)) / 2, hw = p->LW / 2 - 10;
		if (hw > 110) hw = 110;
		fill(dc, p->LW / 2 - hw, cy - 12, p->LW / 2 + hw, cy + 12, RGB(40, 40, 40));
		SetRect(&tr, p->LW / 2 - hw, cy - 12, p->LW / 2 + hw, cy + 12);
		SetTextColor(dc, RGB(255, 255, 255));
		text_u8(dc, p->toast, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	if (p->state == PS_ERROR) {
		LOGFONTW lf;
		HFONT smf, of;
		int top = TB, bot = y;
		memset(&lf, 0, sizeof lf);
		lf.lfHeight = -12;
		smf = CreateFontIndirectW(&lf);
		fill(dc, 0, top, p->LW, bot, RGB(0, 0, 0));
		SetRect(&rc, 6, top + 4, p->LW - 6, bot - 2);
		SetTextColor(dc, RGB(255, 140, 140));
		of = (HFONT)SelectObject(dc, smf);
		text_u8(dc, p->msg, &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		SelectObject(dc, of);
		DeleteObject(smf);
	}
	/* held upright with a wide picture: information under the controls */
	if (!floating(p)) {
		int iy = y + BB + 6;
		fill(dc, 0, y + BB, p->LW, p->LH, RGB(0, 0, 0));
		SetTextColor(dc, RGB(200, 200, 200));
		SetRect(&rc, 8, iy, p->LW - 8, p->LH - 4);
		_snprintf(line, sizeof line, "%s\n\n%s\n\n좌우 버튼: 10초 이동\n가운데 버튼: 재생/일시정지%s",
		          p->title, p->info, p->novideo ? "\n전원 버튼으로 화면을 꺼도 소리는 계속 나옵니다" : "\n'회전': 가로 전체화면   'PIP': 작은 창");
		line[sizeof line - 1] = 0;
		text_u8(dc, line, &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
	}
}

/* must be called with p->cs held */
static void compose(Player *p)
{
	unsigned short *cv = p->ori == ORI_PORTRAIT ? p->sbits : p->lbits;
	int cs = p->ori == ORI_PORTRAIT ? p->sstride : p->lstride;
	HDC cdc = p->ori == ORI_PORTRAIT ? p->sdc : p->ldc;
	int y;
	int ovl = p->ovl || !floating(p) || p->paused || p->state != PS_PLAYING;
	if (!cv || !cdc) return;
	if (p->pip) {
		/* small window: just the picture, a close box, a size grip and a pause mark */
		if (p->pip_hidden) {
			int k, cy = p->LH / 2;
			fill(cdc, 0, 0, p->LW, p->LH, RGB(60, 60, 60));
			fill(cdc, p->pip_hidden == 1 ? p->LW - 2 : 0, 0, p->pip_hidden == 1 ? p->LW : 2, p->LH, RGB(230, 33, 23));
			for (k = 0; k < 6; k++)    /* arrow pointing back into the screen */
				if (p->pip_hidden == 1) fill(cdc, p->LW / 2 - 3 + k, cy - (5 - k), p->LW / 2 - 2 + k, cy + (5 - k) + 1, RGB(255, 255, 255));
				else fill(cdc, p->LW / 2 + 3 - k, cy - (5 - k), p->LW / 2 + 4 - k, cy + (5 - k) + 1, RGB(255, 255, 255));
			GDIFLUSH();
			return;
		}
		if (p->need_clear) { memset(cv, 0, (size_t)cs * 2 * p->LH); p->need_clear = 0; }
		if (p->novideo) {
			RECT rc;
			fill(cdc, 0, 0, p->LW, p->LH, RGB(16, 16, 24));
			SetBkMode(cdc, TRANSPARENT);
			SetTextColor(cdc, RGB(230, 60, 60));
			SelectObject(cdc, p->fontbig);
			SetRect(&rc, 0, 0, p->LW, p->LH);
			DrawTextW(cdc, L"\x266A", -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		} else if (p->vframe && p->have_frame)
			for (y = 0; y < p->vfh; y++)
				memcpy(cv + (p->vrect.top + y) * cs + p->vrect.left, p->vframe + y * p->vfw, p->vfw * 2);
		fill(cdc, p->LW - 20, 0, p->LW, 20, RGB(40, 40, 40));
		{
			int k;
			for (k = 0; k < 10; k++) {      /* x */
				fill(cdc, p->LW - 15 + k, 5 + k, p->LW - 13 + k, 6 + k, RGB(255, 255, 255));
				fill(cdc, p->LW - 6 - k, 5 + k, p->LW - 4 - k, 6 + k, RGB(255, 255, 255));
			}
			/* size grip, bottom left */
			fill(cdc, 0, p->LH - 20, 20, p->LH, RGB(40, 40, 40));
			for (k = 0; k < 3; k++) {
				int n, len = 6 + k * 5;
				for (n = 0; n < len; n += 2) fill(cdc, 3 + n, p->LH - 3 - len + n, 5 + n, p->LH - 1 - len + n, RGB(255, 255, 255));
			}
		}
		if (p->paused || p->state != PS_PLAYING) {
			int cx = p->LW / 2, cy = p->LH / 2;
			fill(cdc, cx - 14, cy - 12, cx + 14, cy + 12, RGB(0, 0, 0));
			if (p->paused) { fill(cdc, cx - 7, cy - 8, cx - 2, cy + 8, RGB(255, 255, 255)); fill(cdc, cx + 2, cy - 8, cx + 7, cy + 8, RGB(255, 255, 255)); }
			else { fill(cdc, cx - 8, cy - 1, cx - 4, cy + 2, RGB(255, 255, 255)); fill(cdc, cx - 1, cy - 1, cx + 2, cy + 2, RGB(255, 255, 255)); fill(cdc, cx + 5, cy - 1, cx + 8, cy + 2, RGB(255, 255, 255)); }
		}
		GDIFLUSH();
		return;
	}
	if (p->need_clear) {
		memset(cv, 0, (size_t)cs * 2 * p->LH);
		p->need_clear = 0;
	}
	if (p->vframe && !p->novideo) {
		for (y = 0; y < p->vfh; y++) {
			unsigned short *o = cv + (p->vrect.top + y) * cs + p->vrect.left;
			if (p->have_frame) memcpy(o, p->vframe + y * p->vfw, p->vfw * 2);
			else memset(o, 0, p->vfw * 2);
		}
	}
	if (ovl || p->novideo) {
		draw_overlay(p, cdc);
		GDIFLUSH();
	}
	if (p->ori != ORI_PORTRAIT) {
		int sx, sy;
		for (sy = 0; sy < p->SH; sy++) {
			unsigned short *o = p->sbits + sy * p->sstride;
			if (p->ori == ORI_LAND_LEFT) {
				const unsigned short *src = p->lbits + (p->SH - 1 - sy);
				for (sx = 0; sx < p->SW; sx++) o[sx] = src[sx * p->lstride];
			} else {
				const unsigned short *src = p->lbits + sy + (p->SW - 1) * p->lstride;
				for (sx = 0; sx < p->SW; sx++) o[sx] = src[-sx * p->lstride];
			}
		}
	}
}

static void present(Player *p)
{
	HDC dc;
	EnterCriticalSection(&p->cs);
	compose(p);
	dc = GetDC(p->hwnd);
	BitBlt(dc, 0, 0, p->SW, p->SH, p->sdc, 0, 0, SRCCOPY);
	ReleaseDC(p->hwnd, dc);
	LeaveCriticalSection(&p->cs);
}

/* the picture's shape is known (or changed): automatic screen direction */
static void set_shape(Player *p, int dw, int dh)
{
	EnterCriticalSection(&p->cs);
	if (dw > 0 && dh > 0 && (p->srcw != dw || p->srch != dh)) {
		int first = p->srcw == 0;
		p->srcw = dw;
		p->srch = dh;
		if (first && !p->ori_user && !p->pip && p->ori_mode == OM_AUTO) {
			int want = dw > dh ? p->land_ori : ORI_PORTRAIT;
			if (want != p->ori) { p->ori = want; make_surfaces(p); }
			else layout(p);
		} else layout(p);
	}
	LeaveCriticalSection(&p->cs);
	InvalidateRect(p->hwnd, NULL, FALSE);
}

/* ---------------- audio ---------------- */
typedef struct {
	int srate, pos;            /* pos: 16.16 phase */
	short pl, pr;              /* previous sample */
	int hxl, hxr, hyl, hyr;    /* high-pass filter state */
} Resamp;

/* The M480 earphone amp distorts with loud, bass-heavy material: cut below
   ~90 Hz and play at 60 % level, like M480Music does. */
#define HPA 31939   /* exp(-2*pi*90/22050) in Q15 */
#define GAIN 19661  /* 0.6 in Q15 */
static short shape(int x, int *hx, int *hy)
{
	int y = (int)(((long long)HPA * (*hy + x - *hx)) >> 15);
	*hx = x;
	*hy = y;
	y = (y * GAIN) >> 15;
	if (y > 32767) y = 32767;
	if (y < -32768) y = -32768;
	return (short)y;
}

static DWORD WINAPI audio_thread(LPVOID arg)
{
	Player *p = (Player *)arg;
	AVFormatContext *fc = NULL;
	AVCodecContext *cc = NULL;
	AVPacket *pkt = NULL;
	AVFrame *fr = NULL;
	AVStream *st;
	WAVEHDR hdr[NBUF];
	short *mem = NULL, *in = NULL;
	int incap = 0;
	int busy[NBUF];
	int cur = 0, fill_n = 0, queued = 0, started = 0, eof = 0, paused_applied = 0;
	int aidx, i;
	LONG gen;
	long drop_before = 0;
	int64_t start;
	HANDLE ev = NULL;
	Resamp rs;
	WAVEFORMATEX wf;
	char err[160];

	memset(hdr, 0, sizeof hdr);
	memset(busy, 0, sizeof busy);
	memset(&rs, 0, sizeof rs);
	fc = media_open(p->apath ? p->apath : p->vpath, err, sizeof err);
	if (!fc) { _snprintf(p->ainfo, sizeof p->ainfo, "소리 파일을 열 수 없음"); goto dead; }
	aidx = media_pick_stream(fc, AVMEDIA_TYPE_AUDIO);
	if (aidx < 0) { p->noaudio = 1; goto dead; }
	st = fc->streams[aidx];
	start = media_start(fc, st);
	if (p->dur_ms <= 0) p->dur_ms = media_duration(fc);
	cc = media_open_decoder(st, 0, err, sizeof err);
	if (!cc) { _snprintf(p->ainfo, sizeof p->ainfo, "소리: %s", err); p->ainfo[sizeof p->ainfo - 1] = 0; goto dead; }
	_snprintf(p->ainfo, sizeof p->ainfo, "%s %dkHz%s", media_codec_name(st->codecpar->codec_id), cc->sample_rate / 1000,
	          cc->channels > 2 ? " 서라운드" : cc->channels == 1 ? " 모노" : "");
	p->ainfo[sizeof p->ainfo - 1] = 0;
	pkt = av_packet_alloc();
	fr = av_frame_alloc();
	mem = (short *)malloc(NBUF * BUFSAMP * 4);
	ev = CreateEventW(NULL, FALSE, FALSE, NULL);
	if (!pkt || !fr || !mem || !ev) goto dead;
	memset(&wf, 0, sizeof wf);
	wf.wFormatTag = WAVE_FORMAT_PCM;
	wf.nChannels = 2;
	wf.nSamplesPerSec = OUT_RATE;
	wf.wBitsPerSample = 16;
	wf.nBlockAlign = 4;
	wf.nAvgBytesPerSec = OUT_RATE * 4;
	if (waveOutOpen(&p->hwo, WAVE_MAPPER, &wf, (DWORD)ev, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
		plog("waveOutOpen failed");
		p->hwo = NULL;
		strcpy(p->ainfo, "소리 장치를 열 수 없음");
		goto dead;
	}
	for (i = 0; i < NBUF; i++) {
		hdr[i].lpData = (LPSTR)(mem + i * BUFSAMP * 2);
		hdr[i].dwBufferLength = BUFSAMP * 4;
		waveOutPrepareHeader(p->hwo, &hdr[i], sizeof(WAVEHDR));
	}
	waveOutPause(p->hwo);
	plog("audio: %s", p->ainfo);
	gen = -1;
	while (!p->quit) {
		int r;
		if (p->seek_gen != gen) {
			long target;
			gen = p->seek_gen;
			target = p->seek_ms;
			waveOutReset(p->hwo);
			waveOutPause(p->hwo);
			for (i = 0; i < NBUF; i++) busy[i] = 0;
			cur = fill_n = queued = started = eof = 0;
			p->audio_started = 0;
			p->aeof_done = 0;
			p->abase_ms = target;
			drop_before = target;
			memset(&rs, 0, sizeof rs);
			if (target > 0 || p->seek_gen > 1) media_seek(fc, aidx, target, p->dur_ms, start);
			avcodec_flush_buffers(cc);
			paused_applied = 0;
			continue;
		}
		if (p->paused) {
			if (!paused_applied) { waveOutPause(p->hwo); paused_applied = 1; }
			Sleep(40);
			continue;
		} else if (paused_applied) {
			if (started) waveOutRestart(p->hwo);
			paused_applied = 0;
		}
		if (eof) {
			int pending = 0;
			if (fill_n > 0 && !busy[cur]) {
				hdr[cur].dwBufferLength = fill_n * 4;
				waveOutWrite(p->hwo, &hdr[cur], sizeof(WAVEHDR));
				busy[cur] = 1;
				cur = (cur + 1) % NBUF;
				fill_n = 0;
			}
			if (!started) { waveOutRestart(p->hwo); started = 1; p->audio_started = 1; }
			for (i = 0; i < NBUF; i++) if (busy[i] && !(hdr[i].dwFlags & WHDR_DONE)) pending = 1;
			if (!pending) p->aeof_done = 1;
			WaitForSingleObject(ev, 100);
			continue;
		}
		r = av_read_frame(fc, pkt);
		if (r < 0) {
			if (r == AVERROR_EOF || avio_feof(fc->pb)) { eof = 1; continue; }
			Sleep(20);
			continue;
		}
		if (pkt->stream_index != aidx) { av_packet_unref(pkt); continue; }
		if (avcodec_send_packet(cc, pkt) < 0) { av_packet_unref(pkt); continue; }
		av_packet_unref(pkt);
		while (!p->quit && p->seek_gen == gen && avcodec_receive_frame(cc, fr) == 0) {
			long fms = media_ts_ms(st, fr->best_effort_timestamp, start);
			int ns = fr->nb_samples, k, step, ph;
			long fdur = fr->sample_rate > 0 ? ns * 1000L / fr->sample_rate : 0;
			if (fms >= 0 && fms + fdur <= drop_before) { av_frame_unref(fr); continue; }
			if (!started && queued == 0 && fill_n == 0 && fms >= 0) p->abase_ms = fms > drop_before ? fms : drop_before;
			if (ns <= 0 || fr->sample_rate <= 0) { av_frame_unref(fr); continue; }
			if (ns * 2 > incap) {
				short *n2 = (short *)realloc(in, (size_t)ns * 2 * sizeof(short));
				if (!n2) { av_frame_unref(fr); continue; }
				in = n2;
				incap = ns * 2;
			}
			if (media_audio_s16(fr, in) != ns) { av_frame_unref(fr); continue; }
			if (rs.srate != fr->sample_rate) { rs.srate = fr->sample_rate; rs.pos = 0; }
			step = (int)(((long long)rs.srate << 16) / OUT_RATE);
			ph = rs.pos;
			/* sample k0: k0 = 0 interpolates from the previous frame's last sample */
			while ((ph >> 16) < ns) {
				int k0 = ph >> 16, f = ph & 0xFFFF;
				int l0, r0, l1 = in[2 * k0], r1 = in[2 * k0 + 1], lo, ro;
				short *o;
				if (k0 == 0) { l0 = rs.pl; r0 = rs.pr; }
				else { l0 = in[2 * k0 - 2]; r0 = in[2 * k0 - 1]; }
				if (step >= 0x18000) { lo = (l0 + l1) >> 1; ro = (r0 + r1) >> 1; }   /* downsampling: a little low-pass */
				else { lo = l0 + (((l1 - l0) * f) >> 16); ro = r0 + (((r1 - r0) * f) >> 16); }
				/* wait for a free buffer */
				while (busy[cur] && !(hdr[cur].dwFlags & WHDR_DONE)) {
					if (p->quit || p->seek_gen != gen || p->paused) break;
					WaitForSingleObject(ev, 100);
				}
				if (p->quit || p->seek_gen != gen) break;
				if (p->paused && busy[cur] && !(hdr[cur].dwFlags & WHDR_DONE)) {
					if (!paused_applied) { waveOutPause(p->hwo); paused_applied = 1; }
					Sleep(30);
					continue;
				}
				if (!p->paused && paused_applied) { if (started) waveOutRestart(p->hwo); paused_applied = 0; }
				busy[cur] = 0;
				o = (short *)hdr[cur].lpData + fill_n * 2;
				o[0] = shape(lo, &rs.hxl, &rs.hyl);
				o[1] = shape(ro, &rs.hxr, &rs.hyr);
				if (++fill_n == BUFSAMP) {
					hdr[cur].dwBufferLength = BUFSAMP * 4;
					waveOutWrite(p->hwo, &hdr[cur], sizeof(WAVEHDR));
					busy[cur] = 1;
					cur = (cur + 1) % NBUF;
					fill_n = 0;
					queued++;
					if (!started && queued >= 3 && !p->paused) {
						waveOutRestart(p->hwo);
						started = 1;
						p->audio_started = 1;
					}
				}
				ph += step;
			}
			k = ns - 1;
			rs.pl = in[2 * k];
			rs.pr = in[2 * k + 1];
			rs.pos = ph - (ns << 16);
			if (rs.pos < 0) rs.pos = 0;
			av_frame_unref(fr);
		}
	}
	goto cleanup;
dead:
	plog("sound disabled (%s)", p->noaudio ? "no sound track" : p->ainfo);
	p->audio_dead = 1;
	sclock_set(p, p->abase_ms, !p->paused && p->state != PS_LOADING);
cleanup:
	if (p->hwo) {
		waveOutReset(p->hwo);
		for (i = 0; i < NBUF; i++) if (hdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(p->hwo, &hdr[i], sizeof(WAVEHDR));
		waveOutClose(p->hwo);
		p->hwo = NULL;
	}
	free(mem);
	free(in);
	if (ev) CloseHandle(ev);
	av_frame_free(&fr);
	av_packet_free(&pkt);
	avcodec_free_context(&cc);
	media_close(&fc);
	return 0;
}

/* ---------------- screen off = keep playing the sound only ----------------
   'unattended mode' keeps the CPU and the audio chip running when the power button
   turns the screen off (same as M480Music); a power-notification queue tells us when
   the screen is off so the video decoder can rest */
static volatile int g_screen_off;
#ifdef _WIN32_WCE
typedef BOOL (WINAPI *PFN_PPN)(DWORD, DWORD);
typedef HANDLE (WINAPI *PFN_SPR)(PVOID, int, ULONG, PVOID, ULONG);
typedef DWORD (WINAPI *PFN_RPR)(HANDLE);
typedef HANDLE (WINAPI *PFN_CMQ)(LPCWSTR, void *);
typedef BOOL (WINAPI *PFN_RMQ)(HANDLE, LPVOID, DWORD, LPDWORD, DWORD, DWORD *);
typedef HANDLE (WINAPI *PFN_RPN)(HANDLE, DWORD);
static PFN_PPN pPPN;
static PFN_SPR pSPR;
static PFN_RPR pRPR;
static HANDLE g_pwreq;
static int g_unatt, g_pw_init;

typedef struct { DWORD size, flags, maxmsgs, maxmsg; BOOL read; } MQOpts;
typedef struct { DWORD Message, Flags, Length; WCHAR name[64]; } PwMsg;

static DWORD WINAPI power_watch(LPVOID arg)
{
	HMODULE h = (HMODULE)arg;
	PFN_CMQ cmq = (PFN_CMQ)GetProcAddressW(h, L"CreateMsgQueue");
	PFN_RMQ rmq = (PFN_RMQ)GetProcAddressW(h, L"ReadMsgQueue");
	PFN_RPN rpn = (PFN_RPN)GetProcAddressW(h, L"RequestPowerNotifications");
	MQOpts o;
	HANDLE q;
	if (!cmq || !rmq || !rpn) return 0;
	memset(&o, 0, sizeof o);
	o.size = sizeof o;
	o.flags = 1;                 /* MSGQUEUE_NOPRECOMMIT */
	o.maxmsg = sizeof(PwMsg);
	o.read = TRUE;
	q = cmq(NULL, &o);
	if (!q) return 0;
	if (!rpn(q, 0x1 /* PBT_TRANSITION */)) return 0;
	for (;;) {
		PwMsg m;
		DWORD got = 0, fl = 0;
		if (WaitForSingleObject(q, INFINITE) != WAIT_OBJECT_0) break;
		memset(&m, 0, sizeof m);
		if (!rmq(q, &m, sizeof m, &got, 0, &fl)) continue;
		if (m.Message != 0x1) continue;
		/* ON = screen on; UNATTENDED / IDLE / SUSPEND / OFF = screen off */
		g_screen_off = (m.Flags & (0x00400000 | 0x00100000 | 0x00200000 | 0x00020000)) && !(m.Flags & 0x00010000);
		plog("power: flags=%08lx -> screen %s", (unsigned long)m.Flags, g_screen_off ? "off" : "on");
	}
	return 0;
}

static void power_keep(int on)
{
	if (!g_pw_init) {
		HMODULE h = LoadLibraryW(L"coredll.dll");
		g_pw_init = 1;
		if (h) {
			HANDLE th;
			pPPN = (PFN_PPN)GetProcAddressW(h, L"PowerPolicyNotify");
			pSPR = (PFN_SPR)GetProcAddressW(h, L"SetPowerRequirement");
			pRPR = (PFN_RPR)GetProcAddressW(h, L"ReleasePowerRequirement");
			th = CreateThread(NULL, 0x4000, power_watch, h, 0, NULL);
			if (th) CloseHandle(th);
		}
	}
	if (on && !g_unatt) {
		if (pPPN) pPPN(0x0003 /* PPN_UNATTENDEDMODE */, TRUE);
		if (pSPR && !g_pwreq) g_pwreq = pSPR((PVOID)L"wav1:", 0 /* D0 */, 0x1 | 0x1000 /* POWER_NAME|POWER_FORCE */, NULL, 0);
		g_unatt = 1;
	} else if (!on && g_unatt) {
		if (pPPN) pPPN(0x0003, FALSE);
		if (pRPR && g_pwreq) pRPR(g_pwreq);
		g_pwreq = NULL;
		g_unatt = 0;
	}
}
#else
static void power_keep(int on) { (void)on; }
#endif

/* ---------------- video ---------------- */
static void info_update(Player *p)
{
	EnterCriticalSection(&p->cs);
	if (p->vinfo[0] && p->ainfo[0]) _snprintf(p->info, sizeof p->info, "%s · %s", p->vinfo, p->ainfo);
	else _snprintf(p->info, sizeof p->info, "%s", p->vinfo[0] ? p->vinfo : p->ainfo);
	p->info[sizeof p->info - 1] = 0;
	LeaveCriticalSection(&p->cs);
}

/* no picture to decode: follow the sound for the state */
static void sound_only_loop(Player *p)
{
	DWORD t0 = GetTickCount();
	p->novideo = 1;
	EnterCriticalSection(&p->cs);
	if (p->ori != ORI_PORTRAIT && !p->ori_user && !p->pip) { p->ori = ORI_PORTRAIT; make_surfaces(p); }
	else layout(p);
	LeaveCriticalSection(&p->cs);
	InvalidateRect(p->hwnd, NULL, FALSE);
	while (!p->quit) {
		if (p->audio_dead && (p->noaudio || GetTickCount() - t0 > 300)) {
			char m[400];
			if (p->noaudio && p->vmsg[0]) _snprintf(m, sizeof m, "재생할 수 없습니다.\n%s", p->vmsg);
			else if (p->noaudio) _snprintf(m, sizeof m, "이 파일에는 영상도 소리도 없습니다.");
			else _snprintf(m, sizeof m, "재생할 수 없습니다.\n%s\n%s", p->vmsg[0] ? p->vmsg : "", p->ainfo);
			m[sizeof m - 1] = 0;
			set_error(p, m);
			return;
		}
		if (p->state == PS_LOADING && p->audio_started) p->state = p->paused ? PS_PAUSED : PS_PLAYING;
		if ((p->state == PS_PLAYING || p->state == PS_BUFFERING) && p->aeof_done) {
			p->state = PS_ENDED;
			p->paused = 1;
			InvalidateRect(p->hwnd, NULL, FALSE);
		}
		Sleep(80);
	}
}

static DWORD WINAPI video_thread(LPVOID arg)
{
	Player *p = (Player *)arg;
	AVFormatContext *fc = NULL;
	AVCodecContext *cc = NULL;
	AVPacket *pkt = NULL;
	AVFrame *fr = NULL;
	AVStream *st;
	MediaConv mc;
	int vidx, keyskip = 0, dw, dh;
	LONG gen = -1;
	long drop_before = 0, fdur = 40;
	int64_t start;
	char err[200];

	memset(&mc, 0, sizeof mc);
	fc = media_open(p->vpath, err, sizeof err);
	if (!fc) {
		char m[300];
		_snprintf(m, sizeof m, "파일을 열 수 없습니다.\n(%s)\n메모리 카드를 확인하거나, 지원하지 않는 형식일 수 있습니다.", err);
		m[sizeof m - 1] = 0;
		set_error(p, m);
		return 0;
	}
	vidx = media_pick_stream(fc, AVMEDIA_TYPE_VIDEO);
	if (p->dur_ms <= 0) p->dur_ms = media_duration(fc);
	if (vidx < 0) {
		media_close(&fc);
		plog("no picture: sound only");
		sound_only_loop(p);
		return 0;
	}
	st = fc->streams[vidx];
	start = media_start(fc, st);
	p->rot = media_rotation(st);
	if (st->avg_frame_rate.num > 0 && st->avg_frame_rate.den > 0) {
		fdur = (long)((long long)1000 * st->avg_frame_rate.den / st->avg_frame_rate.num);
		if (fdur < 5 || fdur > 1000) fdur = 40;
	}
	{
		int sl = p->SW > p->SH ? p->SW : p->SH;   /* long side of the screen */
		cc = media_open_decoder(st, sl, err, sizeof err);
	}
	if (!cc) {
		_snprintf(p->vmsg, sizeof p->vmsg, "영상: %s\n(소리만 재생합니다)", err);
		p->vmsg[sizeof p->vmsg - 1] = 0;
		_snprintf(p->vinfo, sizeof p->vinfo, "%s 영상 (재생 못 함)", media_codec_name(st->codecpar->codec_id));
		info_update(p);
		media_close(&fc);
		sound_only_loop(p);
		return 0;
	}
	media_display_size(st, st->codecpar->width, st->codecpar->height, st->sample_aspect_ratio, p->rot, &dw, &dh);
	_snprintf(p->vinfo, sizeof p->vinfo, "%s %dx%d%s", media_codec_name(st->codecpar->codec_id), st->codecpar->width, st->codecpar->height,
	          cc->lowres ? (cc->lowres == 1 ? " (1/2로 풀기)" : " (1/4로 풀기)") : "");
	p->vinfo[sizeof p->vinfo - 1] = 0;
	info_update(p);
	plog("video: %s, rot %d, shown %dx%d, start %ld", p->vinfo, p->rot, dw, dh, (long)(start / 1000));
	set_shape(p, dw, dh);
	pkt = av_packet_alloc();
	fr = av_frame_alloc();
	if (!pkt || !fr) { set_error(p, "메모리 부족"); goto out; }

	while (!p->quit) {
		int r;
		if (p->bg && p->seek_gen == gen && gen >= 0) {
			/* screen off / PiP hidden: stop decoding pictures, catch up when it comes back */
			int was = 0;
			while (p->bg && !p->quit && p->seek_gen == gen) { was = 1; Sleep(150); }
			if (was && !p->quit && p->seek_gen == gen && !p->veof) {
				long target = clock_ms(p);
				plog("video: back, resync to %ld", target);
				drop_before = target;
				keyskip = 0;
				cc->skip_frame = AVDISCARD_DEFAULT;
				media_seek(fc, vidx, target, p->dur_ms, start);
				avcodec_flush_buffers(cc);
				p->need_clear = 1;
			}
			continue;
		}
		if (p->seek_gen != gen) {
			long target;
			gen = p->seek_gen;
			target = p->seek_ms;
			drop_before = target;
			p->veof = 0;
			p->frames_since_seek = 0;
			keyskip = 0;
			cc->skip_frame = AVDISCARD_DEFAULT;
			if (target > 0 || gen > 1) {
				if (media_seek(fc, vidx, target, p->dur_ms, start) < 0) plog("video seek failed");
			}
			avcodec_flush_buffers(cc);
			if (p->audio_dead || !p->has_audio) sclock_set(p, target, 0);
			continue;
		}
		if (p->veof) {
			if (p->state == PS_PLAYING || p->state == PS_BUFFERING || p->state == PS_LOADING) {
				int ended = (p->has_audio && !p->audio_dead) ? p->aeof_done : clock_ms(p) >= p->vpos_ms + fdur;
				if (p->state == PS_LOADING) p->state = p->paused ? PS_PAUSED : PS_PLAYING;
				if (ended) { p->state = PS_ENDED; p->paused = 1; InvalidateRect(p->hwnd, NULL, FALSE); }
			}
			Sleep(60);
			continue;
		}
		r = av_read_frame(fc, pkt);
		if (r < 0) {
			if (r == AVERROR_EOF || avio_feof(fc->pb)) {
				/* drain: the last pictures are still in the decoder */
				avcodec_send_packet(cc, NULL);
				p->veof = 1;
			} else {
				Sleep(20);
				continue;
			}
		} else {
			if (pkt->stream_index != vidx) { av_packet_unref(pkt); continue; }
			if (keyskip && !(pkt->flags & AV_PKT_FLAG_KEY)) { av_packet_unref(pkt); continue; }
			keyskip = 0;
			r = avcodec_send_packet(cc, pkt);
			av_packet_unref(pkt);
			if (r < 0 && r != AVERROR(EAGAIN)) continue;
		}
		while (!p->quit && p->seek_gen == gen && avcodec_receive_frame(cc, fr) == 0) {
			long pts = media_ts_ms(st, fr->best_effort_timestamp, start);
			long late = 0;
			int show = 1;
			if (pts < 0) pts = p->vpos_ms + fdur;
			if (pts < drop_before - 30) { av_frame_unref(fr); continue; }
			if (p->frames_since_seek > 0) {
				/* wait until it is time for this picture */
				for (;;) {
					long clk, diff;
					if (p->quit || p->seek_gen != gen) break;
					if (p->paused) { Sleep(30); continue; }
					clk = clock_ms(p);
					diff = pts - clk;
					if (diff <= 12) { late = -diff; break; }
					Sleep(diff > 40 ? 30 : (DWORD)(diff - 8));
				}
				if (p->quit || p->seek_gen != gen) { av_frame_unref(fr); break; }
				if (late > 150) { show = 0; p->dropped++; }
				if (late > 3000) { keyskip = 1; cc->skip_frame = AVDISCARD_NONKEY; }
				else if (late > 500) cc->skip_frame = AVDISCARD_NONREF;
				else if (late < 120) cc->skip_frame = AVDISCARD_DEFAULT;
				if (late > 200) cc->skip_loop_filter = AVDISCARD_ALL;
				else if (late < 60) cc->skip_loop_filter = AVDISCARD_DEFAULT;
			} else {
				/* first picture after a seek: show at once and start the clocks */
				if (p->audio_dead || !p->has_audio) sclock_set(p, pts, !p->paused);
				if (p->state == PS_LOADING) p->state = p->paused ? PS_PAUSED : PS_PLAYING;
			}
			p->frames_since_seek++;
			if (show) {
				const AVFrame *y = media_to_yuv420(&mc, fr);
				if (y) {
					int sdw, sdh;
					media_display_size(st, fr->width, fr->height, fr->sample_aspect_ratio, p->rot, &sdw, &sdh);
					/* the shape can change inside a file (or differ from the header) */
					if ((long)sdw * p->srch != (long)sdh * p->srcw) set_shape(p, sdw, sdh);
					EnterCriticalSection(&p->cs);
					if (!p->last) p->last = av_frame_alloc();
					else av_frame_unref(p->last);
					if (p->last && av_frame_ref(p->last, y) == 0) draw_last(p);
					LeaveCriticalSection(&p->cs);
					p->vpos_ms = pts;
					present(p);
					p->fcount++;
				}
			}
			av_frame_unref(fr);
		}
	}
out:
	EnterCriticalSection(&p->cs);
	av_frame_free(&p->last);      /* points into the decoder's buffers */
	p->have_frame = 0;
	LeaveCriticalSection(&p->cs);
	media_conv_free(&mc);
	av_frame_free(&fr);
	av_packet_free(&pkt);
	avcodec_free_context(&cc);
	media_close(&fc);
	return 0;
}

/* ---------------- public ---------------- */
static void log_cb(void *avcl, int level, const char *fmt, va_list vl)
{
	char line[300];
	(void)avcl;
	if (level > AV_LOG_ERROR) return;
	_vsnprintf(line, sizeof line - 1, fmt, vl);
	line[sizeof line - 1] = 0;
	plog("ff: %s", line);
}

static WCHAR *wdup(const WCHAR *s)
{
	WCHAR *d;
	if (!s) return NULL;
	d = (WCHAR *)malloc((wcslen(s) + 1) * sizeof(WCHAR));
	if (d) wcscpy(d, s);
	return d;
}

Player *player_open(HWND hwnd, const PlayReq *r)
{
	Player *p = (Player *)calloc(1, sizeof(Player));
	LOGFONTW lf;
	if (!p) return NULL;
	yuv565_init();
	av_log_set_callback(log_cb);
	InitializeCriticalSection(&p->cs);
	p->hwnd = hwnd;
	p->title = xstrdup(r->title ? r->title : "");
	p->vpath = wdup(r->vpath);
	p->apath = wdup(r->apath);
	p->dur_ms = r->dur_hint;
	p->ori_mode = r->ori_mode;
	p->land_ori = r->land_ori == ORI_LAND_RIGHT ? ORI_LAND_RIGHT : ORI_LAND_LEFT;
	p->ori = r->ori_mode == OM_LANDSCAPE ? p->land_ori : ORI_PORTRAIT;
	p->fill = r->fill;
	p->has_next = r->has_next;
	p->show_stats = r->show_stats;
	p->state = PS_LOADING;
	p->ovl = 1;
	p->ovl_tick = GetTickCount();
	p->ftick = GetTickCount();
	p->seek_gen = 1;
	{
		long start_ms = r->start_ms;
		if (start_ms < 0 || (r->dur_hint > 0 && start_ms > r->dur_hint - 5000)) start_ms = 0;
		p->seek_ms = start_ms;        /* both decoder threads start with a seek to here */
		p->abase_ms = start_ms;
		p->resume_note = start_ms;
	}
	memset(&lf, 0, sizeof lf);
	lf.lfHeight = -13;
	lf.lfQuality = 5; /* CLEARTYPE_QUALITY */
	p->font = CreateFontIndirectW(&lf);
	lf.lfHeight = -15;
	lf.lfWeight = FW_BOLD;
	p->fontb = CreateFontIndirectW(&lf);
	lf.lfHeight = -48;
	p->fontbig = CreateFontIndirectW(&lf);
	EnterCriticalSection(&p->cs);
	make_surfaces(p);
	LeaveCriticalSection(&p->cs);
	{
		char *u = w_to_utf8(p->vpath, -1);
		plog("open: %s%s", u ? u : "?", p->apath ? " (+ separate sound)" : "");
		free(u);
	}
	p->has_audio = 1;
	p->vth = CreateThread(NULL, 0x40000, video_thread, p, THREAD_FLAGS, NULL);
	p->ath = CreateThread(NULL, 0x40000, audio_thread, p, THREAD_FLAGS, NULL);
	if (p->ath) SetThreadPriority(p->ath, THREAD_PRIORITY_ABOVE_NORMAL);
	else { p->has_audio = 0; p->audio_dead = 1; }
	return p;
}

long player_position(Player *p) { return p ? cur_pos(p) : 0; }
long player_duration(Player *p) { return p ? p->dur_ms : 0; }
int  player_state(Player *p) { return p ? p->state : PS_ERROR; }
int  player_orientation(Player *p) { return p->pip ? p->pip_ori : p->ori; }
int  player_land_ori(Player *p) { return p->land_ori; }
int  player_fill(Player *p) { return p->fill; }

void player_close(Player *p)
{
	int ok = 1;
	if (!p) return;
	power_keep(0);
	p->quit = 1;
	if (p->vth) { if (WaitForSingleObject(p->vth, 6000) != WAIT_OBJECT_0) ok = 0; CloseHandle(p->vth); }
	if (p->ath) { if (WaitForSingleObject(p->ath, 6000) != WAIT_OBJECT_0) ok = 0; CloseHandle(p->ath); }
	if (!ok) { plog("player threads did not stop; leaking"); return; }
	free_surfaces(p);
	if (p->font) DeleteObject(p->font);
	if (p->fontb) DeleteObject(p->fontb);
	if (p->fontbig) DeleteObject(p->fontbig);
	av_frame_free(&p->last);
	free(p->vframe);
	free(p->title);
	free(p->vpath);
	free(p->apath);
	DeleteCriticalSection(&p->cs);
	free(p);
}

void player_paint(Player *p, HDC dc)
{
	EnterCriticalSection(&p->cs);
	compose(p);
	BitBlt(dc, 0, 0, p->SW, p->SH, p->sdc, 0, 0, SRCCOPY);
	LeaveCriticalSection(&p->cs);
}

void player_resize(Player *p)
{
	EnterCriticalSection(&p->cs);
	make_surfaces(p);
	LeaveCriticalSection(&p->cs);
	InvalidateRect(p->hwnd, NULL, FALSE);
}

/* picture-in-picture: the window becomes small (and upright); hidden = tucked at an
   edge (1 left, 2 right): only the sound plays */
void player_set_pip(Player *p, int on, int hidden)
{
	EnterCriticalSection(&p->cs);
	if (on && !p->pip) { p->pip_ori = p->ori; p->ori = ORI_PORTRAIT; }
	if (!on && p->pip) p->ori = p->pip_ori;
	p->pip = on;
	p->pip_hidden = on ? hidden : 0;
	p->ovl = 0;
	p->need_clear = 1;
	LeaveCriticalSection(&p->cs);
}

void player_src_size(Player *p, int *w, int *h)
{
	*w = p->srcw > 0 ? p->srcw : 16;
	*h = p->srch > 0 ? p->srch : 9;
	if (p->novideo) { *w = 1; *h = 1; }
}

static void do_seek(Player *p, long ms)
{
	if (ms < 0) ms = 0;
	if (p->dur_ms > 0 && ms > p->dur_ms - 1000) ms = p->dur_ms - 1000;
	if (ms < 0) ms = 0;
	if (p->state == PS_ERROR) return;
	p->seek_ms = ms;
	p->audio_started = 0;
	p->abase_ms = ms;
	if (p->audio_dead) sclock_set(p, ms, 0);
	if (p->state == PS_ENDED) { p->state = PS_PLAYING; p->paused = 0; }
	InterlockedIncrement((LONG *)&p->seek_gen);
	p->ovl_tick = GetTickCount();
}

static void toggle_pause(Player *p)
{
	if (p->state == PS_ERROR) return;
	if (p->state == PS_ENDED) { do_seek(p, 0); return; }
	if (p->paused) {
		p->paused = 0;
		if (p->audio_dead) sclock_set(p, p->sbase_ms, 1);
		if (p->state == PS_PAUSED) p->state = PS_PLAYING;
	} else {
		if (p->audio_dead) sclock_set(p, clock_ms(p), 0);
		p->paused = 1;
		if (p->state == PS_PLAYING || p->state == PS_BUFFERING) p->state = PS_PAUSED;
	}
	p->ovl_tick = GetTickCount();
}

void player_toggle_pause(Player *p) { toggle_pause(p); InvalidateRect(p->hwnd, NULL, FALSE); }

static void toast(Player *p, const char *t)
{
	strncpy(p->toast, t, sizeof p->toast - 1);
	p->toast[sizeof p->toast - 1] = 0;
	p->toast_tick = GetTickCount();
}

static void toggle_fill(Player *p)
{
	if (p->novideo) return;
	EnterCriticalSection(&p->cs);
	p->fill = !p->fill;
	layout(p);
	toast(p, p->fill ? "화면 맞춤: 꽉 채우기" : "화면 맞춤: 원본 비율");
	LeaveCriticalSection(&p->cs);
	p->ovl = 1;
	p->ovl_tick = GetTickCount();
	InvalidateRect(p->hwnd, NULL, FALSE);
}

static void rotate(Player *p)
{
	if (p->novideo) return;
	EnterCriticalSection(&p->cs);
	p->ori = (p->ori + 1) % 3;
	if (p->ori != ORI_PORTRAIT) p->land_ori = p->ori;
	p->ori_user = 1;
	make_surfaces(p);
	toast(p, p->ori == ORI_PORTRAIT ? "세로 화면" : p->ori == ORI_LAND_LEFT ? "가로 화면 (왼쪽으로 눕힘)" : "가로 화면 (오른쪽으로 눕힘)");
	LeaveCriticalSection(&p->cs);
	InvalidateRect(p->hwnd, NULL, FALSE);
}

static void to_logical(Player *p, int sx, int sy, int *lx, int *ly)
{
	if (p->ori == ORI_LAND_LEFT) { *lx = p->SH - 1 - sy; *ly = sx; }
	else if (p->ori == ORI_LAND_RIGHT) { *lx = sy; *ly = p->SW - 1 - sx; }
	else { *lx = sx; *ly = sy; }
}

static long track_ms(Player *p, int lx)
{
	RECT rew, play, fwd, next, track;
	int w;
	play_rects(p, &rew, &play, &fwd, &next, &track);
	w = track.right - track.left;
	if (w <= 0 || p->dur_ms <= 0) return 0;
	if (lx < track.left) lx = track.left;
	if (lx > track.right) lx = track.right;
	return (long)((long long)(lx - track.left) * p->dur_ms / w);
}

int player_tap(Player *p, int x, int y)
{
	int lx, ly;
	RECT rew, play, fwd, next, track, back, pip, fit, rot;
	POINT pt;
	int ovl_shown = p->ovl || !floating(p) || p->paused || p->state != PS_PLAYING;
	to_logical(p, x, y, &lx, &ly);
	pt.x = lx; pt.y = ly;
	if (!ovl_shown) {
		p->ovl = 1;
		p->ovl_tick = GetTickCount();
		InvalidateRect(p->hwnd, NULL, FALSE);
		return TAP_NONE;
	}
	p->ovl_tick = GetTickCount();
	if (ly < TB) {
		top_rects(p, &back, &pip, &fit, &rot);
		if (lx < back.right + 4) return TAP_BACK;
		if (PtInRect(&pip, pt)) return TAP_PIP;
		if (PtInRect(&rot, pt)) rotate(p);
		else if (PtInRect(&fit, pt)) toggle_fill(p);
		return TAP_NONE;
	}
	play_rects(p, &rew, &play, &fwd, &next, &track);
	if (PtInRect(&rew, pt)) do_seek(p, cur_pos(p) - 10000);
	else if (PtInRect(&fwd, pt)) do_seek(p, cur_pos(p) + 10000);
	else if (PtInRect(&play, pt)) toggle_pause(p);
	else if (PtInRect(&next, pt)) return TAP_NEXT;
	else if (ly >= track.top - 6 && ly <= track.bottom + 4) {
		p->drag = 1;
		p->drag_ms = track_ms(p, lx);
		SetCapture(p->hwnd);
	} else if (floating(p) && ly > TB && ly < bottom_y(p)) {
		/* a tap on the picture hides the controls */
		p->ovl = 0;
		p->need_clear = 1;
	}
	InvalidateRect(p->hwnd, NULL, FALSE);
	return TAP_NONE;
}

void player_drag(Player *p, int x, int y, int up)
{
	int lx, ly;
	if (!p->drag) return;
	to_logical(p, x, y, &lx, &ly);
	p->drag_ms = track_ms(p, lx);
	p->ovl_tick = GetTickCount();
	if (up) {
		p->drag = 0;
		ReleaseCapture();
		do_seek(p, p->drag_ms);
	}
	InvalidateRect(p->hwnd, NULL, FALSE);
}

void player_key(Player *p, int vk)
{
	switch (vk) {
	case VK_LEFT: do_seek(p, cur_pos(p) - 10000); break;
	case VK_RIGHT: do_seek(p, cur_pos(p) + 10000); break;
	case VK_RETURN: case VK_SPACE: toggle_pause(p); break;
	case VK_UP: case VK_DOWN: p->ovl = 1; break;
	case VK_F1: toggle_fill(p); return;      /* soft keys */
	case VK_F2: rotate(p); return;
	default: return;
	}
	p->ovl = 1;
	p->ovl_tick = GetTickCount();
	InvalidateRect(p->hwnd, NULL, FALSE);
}

void player_tick(Player *p)
{
	DWORD now = GetTickCount();
	int playing = !p->paused && (p->state == PS_PLAYING || p->state == PS_BUFFERING || p->state == PS_LOADING);
	int sound = p->has_audio && !p->audio_dead;
	/* keep the sound going with the screen off (power button) while playing */
	power_keep(playing && sound);
	{
		int bg = (g_screen_off || p->pip_hidden) && playing && sound;
		if (bg != p->bg) { p->bg = bg; if (!bg) p->need_clear = 1; }
	}
	/* while watching, don't let the screen time out */
	if (playing && !g_screen_off && !p->novideo && now - p->idle_tick > 10000) {
		p->idle_tick = now;
#ifdef _WIN32_WCE
		SystemIdleTimerReset();
#endif
	}
	if (p->bg) return;
	if (p->resume_note > 0 && p->state == PS_PLAYING) {
		long s = p->resume_note / 1000;
		char t[80];
		if (s >= 3600) _snprintf(t, sizeof t, "%ld:%02ld:%02ld 부터 이어서 재생", s / 3600, s / 60 % 60, s % 60);
		else _snprintf(t, sizeof t, "%ld:%02ld 부터 이어서 재생", s / 60, s % 60);
		t[sizeof t - 1] = 0;
		EnterCriticalSection(&p->cs);
		toast(p, t);
		LeaveCriticalSection(&p->cs);
		p->resume_note = 0;
	}
	if (now - p->ftick >= 1000) {
		p->fps = p->fcount * 1000 / (int)(now - p->ftick);
		p->fcount = 0;
		p->ftick = now;
	}
	/* hide the floating controls after a while */
	if (floating(p) && p->ovl && !p->drag && p->state == PS_PLAYING && now - p->ovl_tick > 4000) {
		p->ovl = 0;
		p->need_clear = 1;
	}
	/* redraw when no pictures are coming (paused, sound only, ...) or the time moves */
	if (!floating(p) || p->novideo || p->ovl || p->state != PS_PLAYING || p->need_clear || (p->toast[0] && now - p->toast_tick < 2500)) present(p);
	if (p->toast[0] && now - p->toast_tick >= 2500) { p->toast[0] = 0; p->need_clear = 1; }
}
