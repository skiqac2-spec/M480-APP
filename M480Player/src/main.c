/* M480Player - video player for the SCH-M480 (Windows Mobile 6.1)
 *  - [유튜브 저장]: videos saved by M480Tube for offline viewing (<card>\M480Tube\saved\<id>.v + .a)
 *  - [폴더]: any video / sound file on the phone or the memory card
 *  - [최근]: recently played, with 'continue from where you stopped'
 * Picture shape and screen direction follow the video; PIP floats a small window
 * over other apps. */
#include "util.h"
#include "player.h"
#include "media.h"
#include "yuv565.h"
#include <stdio.h>
#ifdef _WIN32_WCE
#include <aygshell.h>
#define THREAD_FLAGS 0x00010000
#define TXT_ELLIPSIS 0
#else
#define THREAD_FLAGS 0
#define TXT_ELLIPSIS DT_END_ELLIPSIS
#endif

#define APPNAME L"M480Player"
#define PLAYCLASS L"M480PlayerVideo"
#define VERSION "1.0"

#define WM_APP_THUMB (WM_APP + 1)
#define TM_PLAYER 1
#define TM_LONG 2
#define TM_SCROLL 3
#define TM_PIPTAP 4

enum { TAB_YT, TAB_FOLDER, TAB_RECENT, NTABS };
enum { IT_FILE, IT_DIR };

/* commands */
enum {
	M_ORI_AUTO = 100, M_ORI_PORT, M_ORI_LAND, M_FILL, M_NEXT, M_THUMBS, M_STATS,
	M_ASSOC, M_UNASSOC, M_REFRESH, M_ABOUT, M_EXIT,
	C_PLAY = 200, C_FROMSTART, C_PIP, C_INFO, C_DELETE, C_FORGET
};

typedef struct {
	WCHAR *path;          /* file or folder */
	WCHAR *apath;         /* separate sound file (M480Tube) */
	char *title, *meta, *key;
	long dur;
	int kind, ready;
	unsigned short *thumb;
	volatile int tstate;  /* 0 to do, 1 working, 2 done, 3 none */
} Item;

typedef struct {
	Item *it;
	int n, scroll, sel;
} List;

static HINSTANCE g_inst;
static HWND g_hwnd, g_play_hwnd;
static Player *g_player;
static HFONT g_font, g_fontb, g_fonts;
static List g_list[NTABS];
static int g_tab = TAB_YT;
static WCHAR g_dir[MAX_PATH] = L"\\";
static CRITICAL_SECTION g_lcs;       /* lists <-> thumbnail thread */
static volatile LONG g_gen;          /* bumped whenever a list is rebuilt */
static volatile int g_quit;
static HANDLE g_thumb_ev;
static char g_status[200];

/* settings */
static int g_ori_mode = OM_AUTO, g_land_ori = ORI_LAND_LEFT, g_fill, g_autonext = 1, g_thumbs = 1, g_stats;
static int g_pip_w;

/* layout */
#define TOPBAR 30
#define TABH 28
#define PATHH 26
#define STATH 20
#define RH 54
#define TW 72
#define TH 42
#define SBW 38

/* colours (dark) */
#define C_BG RGB(18, 18, 18)
#define C_BAR RGB(32, 32, 32)
#define C_TXT RGB(240, 240, 240)
#define C_DIM RGB(150, 150, 150)
#define C_RED RGB(230, 33, 23)
#define C_SEL RGB(52, 52, 60)

static void status_set(const char *s);
static void list_invalidate(void);

/* ------------------------------------------------------------------ */
/* small helpers                                                       */
/* ------------------------------------------------------------------ */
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
	WCHAR *w = utf8_to_w(s ? s : "", -1, NULL);
	if (!w) return;
	glyph_fix(w);
	DrawTextW(dc, w, -1, r, fmt);
	free(w);
}

static void msgbox_u8(const char *s, UINT flags, int *res)
{
	WCHAR *w = utf8_to_w(s, -1, NULL);
	int r = MessageBoxW(g_hwnd, w ? w : L"?", APPNAME, flags);
	if (res) *res = r;
	free(w);
}

static int file_exists(const WCHAR *p)
{
	DWORD a = GetFileAttributesW(p);
	return a != 0xFFFFFFFF && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

static int dir_exists(const WCHAR *p)
{
	DWORD a = GetFileAttributesW(p);
	return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
}

static long long file_size(const WCHAR *p)
{
	WIN32_FIND_DATAW fd;
	HANDLE h = FindFirstFileW(p, &fd);
	if (h == INVALID_HANDLE_VALUE) return -1;
	FindClose(h);
	return ((long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
}

static void fmt_dur(char *o, long ms)
{
	long s = ms / 1000;
	if (ms <= 0) { o[0] = 0; return; }
	if (s >= 3600) sprintf(o, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
	else sprintf(o, "%ld:%02ld", s / 60, s % 60);
}

static void fmt_size(char *o, long long b)
{
	if (b >= 1024LL * 1024 * 1024) sprintf(o, "%ld.%ldGB", (long)(b >> 30), (long)((b & 0x3FFFFFFF) * 10 >> 30));
	else if (b >= 1048576) sprintf(o, "%ld.%ldMB", (long)(b >> 20), (long)((b & 0xFFFFF) * 10 >> 20));
	else sprintf(o, "%ldKB", (long)(b >> 10));
}

/* lower-case UTF-8 of a path: key for 'continue watching' */
static char *path_key(const WCHAR *p)
{
	WCHAR *c = xwcsdup(p);
	char *u;
	WCHAR *q;
	if (!c) return NULL;
	for (q = c; *q; q++) if (*q >= L'A' && *q <= L'Z') *q += 32;
	u = w_to_utf8(c, -1);
	free(c);
	return u;
}

static const WCHAR *path_name(const WCHAR *p)
{
	const WCHAR *s = wcsrchr(p, L'\\');
	return s ? s + 1 : p;
}

static const WCHAR *path_ext(const WCHAR *p)
{
	const WCHAR *n = path_name(p), *d = wcsrchr(n, L'.');
	return d ? d + 1 : L"";
}

/* storage cards are root folders with the 'temporary' attribute */
static int find_cards(WCHAR cards[][MAX_PATH], int max)
{
	WIN32_FIND_DATAW fd;
	HANDLE f = FindFirstFileW(L"\\*", &fd);
	int n = 0;
	if (f == INVALID_HANDLE_VALUE) return 0;
	do {
		if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY) && n < max)
			_snwprintf(cards[n++], MAX_PATH, L"\\%s", fd.cFileName);
	} while (FindNextFileW(f, &fd));
	FindClose(f);
	return n;
}

/* ------------------------------------------------------------------ */
/* settings / resume / recent                                          */
/* ------------------------------------------------------------------ */
static void settings_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[600];
	app_path(p, L"m480player_settings.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (fgets(line, sizeof line, f)) {
		char *e = line + strlen(line);
		while (e > line && (e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
		if (!strncmp(line, "ori=", 4)) g_ori_mode = atoi(line + 4);
		else if (!strncmp(line, "land=", 5)) g_land_ori = atoi(line + 5) == ORI_LAND_RIGHT ? ORI_LAND_RIGHT : ORI_LAND_LEFT;
		else if (!strncmp(line, "fill=", 5)) g_fill = atoi(line + 5);
		else if (!strncmp(line, "next=", 5)) g_autonext = atoi(line + 5);
		else if (!strncmp(line, "thumbs=", 7)) g_thumbs = atoi(line + 7);
		else if (!strncmp(line, "stats=", 6)) g_stats = atoi(line + 6);
		else if (!strncmp(line, "pipw=", 5)) g_pip_w = atoi(line + 5);
		else if (!strncmp(line, "tab=", 4)) g_tab = atoi(line + 4);
		else if (!strncmp(line, "dir=", 4)) {
			WCHAR *w = utf8_to_w(line + 4, -1, NULL);
			if (w && wcslen(w) < MAX_PATH - 1) wcscpy(g_dir, w);
			free(w);
		}
	}
	fclose(f);
	if (g_ori_mode < 0 || g_ori_mode > 2) g_ori_mode = OM_AUTO;
	if (g_tab < 0 || g_tab >= NTABS) g_tab = TAB_YT;
}

static void settings_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char *d = w_to_utf8(g_dir, -1);
	app_path(p, L"m480player_settings.txt");
	f = _wfopen(p, L"wb");
	if (f) {
		fprintf(f, "ori=%d\r\nland=%d\r\nfill=%d\r\nnext=%d\r\nthumbs=%d\r\nstats=%d\r\npipw=%d\r\ntab=%d\r\ndir=%s\r\n",
		        g_ori_mode, g_land_ori, g_fill, g_autonext, g_thumbs, g_stats, g_pip_w, g_tab, d ? d : "\\");
		fclose(f);
	}
	free(d);
}

#define RESUME_MAX 300
typedef struct { char *key; long pos, dur; } Resume;
static Resume g_res[RESUME_MAX];
static int g_nres;

static int resume_find(const char *key)
{
	int i;
	if (!key) return -1;
	for (i = 0; i < g_nres; i++) if (!strcmp(g_res[i].key, key)) return i;
	return -1;
}

static void resume_forget(const char *key)
{
	int i = resume_find(key);
	if (i < 0) return;
	free(g_res[i].key);
	memmove(&g_res[i], &g_res[i + 1], (g_nres - i - 1) * sizeof(Resume));
	g_nres--;
}

/* newest first; nearly finished or barely started = forget */
static void resume_set(const char *key, long pos, long dur)
{
	if (!key) return;
	resume_forget(key);
	if (pos < 10000 || (dur > 0 && pos > dur - 15000)) return;
	if (g_nres == RESUME_MAX) free(g_res[--g_nres].key);
	memmove(&g_res[1], &g_res[0], g_nres * sizeof(Resume));
	g_res[0].key = xstrdup(key);
	g_res[0].pos = pos;
	g_res[0].dur = dur;
	g_nres++;
}

static void resume_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480player_resume.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	for (i = 0; i < g_nres; i++) fprintf(f, "%s\t%ld\t%ld\r\n", g_res[i].key, g_res[i].pos, g_res[i].dur);
	fclose(f);
}

static void resume_load_file(const WCHAR *p, const char *prefix)
{
	FILE *f = _wfopen(p, L"rb");
	char line[1200];
	if (!f) return;
	while (g_nres < RESUME_MAX && fgets(line, sizeof line, f)) {
		char *t1 = strchr(line, '\t'), *t2;
		char key[1100];
		if (!t1) continue;
		*t1 = 0;
		t2 = strchr(t1 + 1, '\t');
		_snprintf(key, sizeof key, "%s%s", prefix, line);
		key[sizeof key - 1] = 0;
		if (resume_find(key) >= 0) continue;
		g_res[g_nres].key = xstrdup(key);
		g_res[g_nres].pos = atol(t1 + 1);
		g_res[g_nres].dur = t2 ? atol(t2 + 1) : 0;
		if (g_res[g_nres].pos > 0) g_nres++;
		else free(g_res[g_nres].key);
	}
	fclose(f);
}

#define RECENT_MAX 60
typedef struct { char *key, *title; WCHAR *path, *apath; long dur; } Recent;
static Recent g_rec[RECENT_MAX];
static int g_nrec;

static void recent_free(Recent *r) { free(r->key); free(r->title); free(r->path); free(r->apath); }

static void recent_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480player_recent.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	for (i = 0; i < g_nrec; i++) {
		char *a = w_to_utf8(g_rec[i].path, -1), *b = g_rec[i].apath ? w_to_utf8(g_rec[i].apath, -1) : NULL;
		char t[600], *q;
		_snprintf(t, sizeof t, "%s", g_rec[i].title ? g_rec[i].title : "");
		t[sizeof t - 1] = 0;
		for (q = t; *q; q++) if (*q == '\t' || *q == '\r' || *q == '\n') *q = ' ';
		fprintf(f, "%s\t%s\t%s\t%ld\t%s\r\n", g_rec[i].key, a ? a : "", b ? b : "", g_rec[i].dur, t);
		free(a);
		free(b);
	}
	fclose(f);
}

static void recent_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[2400];
	app_path(p, L"m480player_recent.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (g_nrec < RECENT_MAX && fgets(line, sizeof line, f)) {
		char *fld[5], *s = line, *e;
		int n = 0;
		while (n < 5) {
			char *t = strchr(s, '\t');
			fld[n++] = s;
			if (!t) break;
			*t = 0;
			s = t + 1;
		}
		if (n < 5) continue;
		e = fld[4] + strlen(fld[4]);
		while (e > fld[4] && (e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
		g_rec[g_nrec].key = xstrdup(fld[0]);
		g_rec[g_nrec].path = utf8_to_w(fld[1], -1, NULL);
		g_rec[g_nrec].apath = fld[2][0] ? utf8_to_w(fld[2], -1, NULL) : NULL;
		g_rec[g_nrec].dur = atol(fld[3]);
		g_rec[g_nrec].title = xstrdup(fld[4]);
		if (g_rec[g_nrec].path) g_nrec++;
		else recent_free(&g_rec[g_nrec]);
	}
	fclose(f);
}

static void recent_add(const char *key, const WCHAR *path, const WCHAR *apath, const char *title, long dur)
{
	int i;
	Recent r;
	for (i = 0; i < g_nrec; i++)
		if (!strcmp(g_rec[i].key, key)) {
			recent_free(&g_rec[i]);
			memmove(&g_rec[i], &g_rec[i + 1], (g_nrec - i - 1) * sizeof(Recent));
			g_nrec--;
			break;
		}
	if (g_nrec == RECENT_MAX) recent_free(&g_rec[--g_nrec]);
	r.key = xstrdup(key);
	r.path = xwcsdup(path);
	r.apath = apath ? xwcsdup(apath) : NULL;
	r.title = xstrdup(title ? title : "");
	r.dur = dur;
	memmove(&g_rec[1], &g_rec[0], g_nrec * sizeof(Recent));
	g_rec[0] = r;
	g_nrec++;
	recent_save();
}

static void recent_forget(const char *key)
{
	int i;
	for (i = 0; i < g_nrec; i++)
		if (!strcmp(g_rec[i].key, key)) {
			recent_free(&g_rec[i]);
			memmove(&g_rec[i], &g_rec[i + 1], (g_nrec - i - 1) * sizeof(Recent));
			g_nrec--;
			recent_save();
			return;
		}
}

/* ------------------------------------------------------------------ */
/* thumbnails (small cache by key, filled by a background thread)       */
/* ------------------------------------------------------------------ */
#define TCACHE 96
typedef struct { char *key; unsigned short *px; } TCache;
static TCache g_tc[TCACHE];
static int g_tc_next;

/* with g_lcs held */
static unsigned short *tcache_get(const char *key, int *none)
{
	int i;
	*none = 0;
	for (i = 0; i < TCACHE; i++)
		if (g_tc[i].key && !strcmp(g_tc[i].key, key)) { *none = g_tc[i].px == NULL; return g_tc[i].px; }
	return NULL;
}

static int tcache_has(const char *key)
{
	int i;
	for (i = 0; i < TCACHE; i++) if (g_tc[i].key && !strcmp(g_tc[i].key, key)) return 1;
	return 0;
}

/* with g_lcs held; takes px. Items still pointing at an evicted picture are updated */
static void tcache_put(const char *key, unsigned short *px)
{
	TCache *c = &g_tc[g_tc_next];
	int t, i;
	if (c->key) {
		for (t = 0; t < NTABS; t++)
			for (i = 0; i < g_list[t].n; i++)
				if (g_list[t].it[i].thumb == c->px && c->px) { g_list[t].it[i].thumb = NULL; g_list[t].it[i].tstate = 0; }
		free(c->key);
		free(c->px);
	}
	c->key = xstrdup(key);
	c->px = px;
	g_tc_next = (g_tc_next + 1) % TCACHE;
}

static unsigned short *make_thumb(const WCHAR *path)
{
	char err[160];
	AVFormatContext *fc = media_open(path, err, sizeof err);
	AVCodecContext *cc = NULL;
	AVPacket *pkt = NULL;
	AVFrame *fr = NULL;
	MediaConv mc;
	unsigned short *out = NULL;
	int vi, n = 0, rot;
	long dur;
	int64_t start;
	AVStream *st;
	memset(&mc, 0, sizeof mc);
	if (!fc) return NULL;
	vi = media_pick_stream(fc, AVMEDIA_TYPE_VIDEO);
	if (vi < 0) goto done;
	st = fc->streams[vi];
	if ((long)st->codecpar->width * st->codecpar->height > 1920 * 1088) goto done;   /* too big for the phone */
	cc = media_open_decoder(st, TW, err, sizeof err);
	if (!cc) goto done;
	rot = media_rotation(st);
	dur = media_duration(fc);
	start = media_start(fc, st);
	if (dur > 6000) media_seek(fc, vi, dur / 10 < 60000 ? dur / 10 : 60000, dur, start);
	pkt = av_packet_alloc();
	fr = av_frame_alloc();
	if (!pkt || !fr) goto done;
	while (!out && n++ < 400 && !g_quit && !g_player && av_read_frame(fc, pkt) >= 0) {
		if (pkt->stream_index == vi && avcodec_send_packet(cc, pkt) >= 0) {
			while (!out && avcodec_receive_frame(cc, fr) == 0) {
				const AVFrame *y = media_to_yuv420(&mc, fr);
				if (y) {
					int dw, dh;
					media_display_size(st, fr->width, fr->height, fr->sample_aspect_ratio, rot, &dw, &dh);
					out = (unsigned short *)malloc(TW * TH * 2);
					if (out) yuv565_draw((const unsigned char *const *)y->data, y->linesize, y->width, y->height,
					                     out, TW, TH, TW, rot, 1, dw, dh);
				}
				av_frame_unref(fr);
			}
		}
		av_packet_unref(pkt);
	}
done:
	media_conv_free(&mc);
	av_frame_free(&fr);
	av_packet_free(&pkt);
	avcodec_free_context(&cc);
	media_close(&fc);
	return out;
}

static int g_vis_first, g_vis_last;   /* rows on screen, for the thumbnail thread */

static DWORD WINAPI thumb_thread(LPVOID arg)
{
	(void)arg;
	while (!g_quit) {
		WaitForSingleObject(g_thumb_ev, 3000);
		while (!g_quit && g_thumbs && !g_player) {
			LONG gen;
			int tab, idx = -1, i;
			WCHAR *path = NULL;
			char *key = NULL;
			unsigned short *px;
			EnterCriticalSection(&g_lcs);
			gen = g_gen;
			tab = g_tab;
			for (i = g_vis_first; i <= g_vis_last + 2 && i < g_list[tab].n; i++) {
				Item *it = &g_list[tab].it[i];
				if (i < 0 || it->kind != IT_FILE || !it->ready || it->tstate != 0) continue;
				if (tcache_has(it->key)) {
					int none;
					it->thumb = tcache_get(it->key, &none);
					it->tstate = none ? 3 : 2;
					continue;
				}
				it->tstate = 1;
				idx = i;
				path = xwcsdup(it->path);
				key = xstrdup(it->key);
				break;
			}
			LeaveCriticalSection(&g_lcs);
			if (idx < 0) break;
			px = path ? make_thumb(path) : NULL;
			EnterCriticalSection(&g_lcs);
			tcache_put(key, px);
			if (gen == g_gen && tab == g_tab && idx < g_list[tab].n && !strcmp(g_list[tab].it[idx].key, key)) {
				g_list[tab].it[idx].thumb = px;
				g_list[tab].it[idx].tstate = px ? 2 : 3;
			} else {
				/* the list changed meanwhile: let it be found again */
				int t;
				for (t = 0; t < NTABS; t++)
					for (i = 0; i < g_list[t].n; i++)
						if (g_list[t].it[i].tstate == 1 && !strcmp(g_list[t].it[i].key, key)) g_list[t].it[i].tstate = 0;
			}
			LeaveCriticalSection(&g_lcs);
			free(path);
			free(key);
			PostMessageW(g_hwnd, WM_APP_THUMB, 0, 0);
		}
	}
	return 0;
}

static void thumbs_kick(void) { if (g_thumbs && g_thumb_ev) SetEvent(g_thumb_ev); }

/* ------------------------------------------------------------------ */
/* lists                                                               */
/* ------------------------------------------------------------------ */
static void item_free(Item *it)
{
	free(it->path); free(it->apath); free(it->title); free(it->meta); free(it->key);
	/* thumb belongs to the cache */
}

static void list_clear(List *l)
{
	int i;
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < l->n; i++) item_free(&l->it[i]);
	free(l->it);
	l->it = NULL;
	l->n = 0;
	InterlockedIncrement((LONG *)&g_gen);
	LeaveCriticalSection(&g_lcs);
}

static Item *list_add(List *l)
{
	Item *n2 = (Item *)realloc(l->it, (l->n + 1) * sizeof(Item));
	if (!n2) return NULL;
	l->it = n2;
	memset(&l->it[l->n], 0, sizeof(Item));
	return &l->it[l->n++];
}

/* ---- M480Tube saved videos ---- */
typedef struct { char id[16]; int state; long vsize, asize, dur; int aitag; char *title, *channel, *length; } TubeSaved;

/* folders holding m480tube_saved.txt, searched once (M480Tube may have been run from anywhere) */
#define MAXAPP 12
static WCHAR g_tapp[MAXAPP][MAX_PATH];
static int g_ntapp = -1;

static void add_app(const WCHAR *d)
{
	int i;
	if (g_ntapp >= MAXAPP) return;
	for (i = 0; i < g_ntapp; i++) if (!_wcsicmp(g_tapp[i], d)) return;
	wcsncpy(g_tapp[g_ntapp], d, MAX_PATH - 1);
	g_tapp[g_ntapp][MAX_PATH - 1] = 0;
	g_ntapp++;
}

static void scan_index(const WCHAR *dir, int depth)
{
	WCHAR p[MAX_PATH];
	WIN32_FIND_DATAW fd;
	HANDLE h;
	_snwprintf(p, MAX_PATH, L"%s\\m480tube_saved.txt", dir);
	if (file_exists(p)) add_app(dir);
	if (depth <= 0) return;
	_snwprintf(p, MAX_PATH, L"%s\\*", dir);
	h = FindFirstFileW(p, &fd);
	if (h == INVALID_HANDLE_VALUE) return;
	do {
		WCHAR sub[MAX_PATH];
		if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || fd.cFileName[0] == L'.') continue;
		if (!_wcsicmp(fd.cFileName, L"saved") || !_wcsicmp(fd.cFileName, L"Windows")) continue;
		_snwprintf(sub, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
		scan_index(sub, depth - 1);
	} while (FindNextFileW(h, &fd));
	FindClose(h);
}

static void tube_dirs(WCHAR app[][MAX_PATH], int *napp, WCHAR saved[][MAX_PATH], int *nsaved)
{
	WCHAR cards[6][MAX_PATH], me[MAX_PATH], *s;
	int nc = find_cards(cards, 6), i, k;
	if (g_ntapp < 0) {
		g_ntapp = 0;
		/* where M480Tube may be installed / copied */
		add_app(L"\\Program Files\\M480Tube");
		app_path(me, L"");
		if ((s = wcsrchr(me, L'\\')) && s > me) *s = 0;             /* our folder */
		scan_index(me, 0);
		if ((s = wcsrchr(me, L'\\')) && s > me) { *s = 0; scan_index(me, 1); }   /* next to us */
		scan_index(L"\\My Documents", 2);
		for (i = 0; i < nc; i++) scan_index(cards[i], 3);
	}
	*napp = g_ntapp;
	for (i = 0; i < g_ntapp; i++) wcscpy(app[i], g_tapp[i]);
	/* where it puts the files: the memory card, or its own folder when there is none */
	*nsaved = 0;
	for (i = 0; i < nc; i++) _snwprintf(saved[(*nsaved)++], MAX_PATH, L"%s\\M480Tube\\saved", cards[i]);
	for (i = 0; i < *napp; i++) {
		int dup = 0;
		WCHAR t[MAX_PATH];
		_snwprintf(t, MAX_PATH, L"%s\\saved", app[i]);
		for (k = 0; k < *nsaved; k++) if (!_wcsicmp(saved[k], t)) dup = 1;
		if (!dup) wcscpy(saved[(*nsaved)++], t);
	}
}

static void yt_load(void)
{
	List *l = &g_list[TAB_YT];
	WCHAR app[MAXAPP][MAX_PATH], saved[MAXAPP + 8][MAX_PATH], p[MAX_PATH];
	int napp, nsaved, i, k, nts = 0;
	TubeSaved *ts = NULL;
	char line[2048];
	list_clear(l);
	tube_dirs(app, &napp, saved, &nsaved);
	/* the index (titles, channel, length, state) */
	for (i = 0; i < napp; i++) {
		FILE *f;
		_snwprintf(p, MAX_PATH, L"%s\\m480tube_saved.txt", app[i]);
		f = _wfopen(p, L"rb");
		if (!f) continue;
		while (fgets(line, sizeof line, f)) {
			char *fld[13], *s = line;
			int n = 0, dup = 0;
			TubeSaved *t;
			while (n < 13) {
				char *q = strchr(s, '\t');
				fld[n++] = s;
				if (!q) break;
				*q = 0;
				s = q + 1;
			}
			if (n < 10 || strlen(fld[0]) > 15 || !fld[0][0]) continue;
			for (k = 0; k < nts; k++) if (!strcmp(ts[k].id, fld[0])) dup = 1;
			if (dup) continue;
			t = (TubeSaved *)realloc(ts, (nts + 1) * sizeof(TubeSaved));
			if (!t) break;
			ts = t;
			t = &ts[nts++];
			memset(t, 0, sizeof *t);
			strcpy(t->id, fld[0]);
			t->state = atoi(fld[1]);
			t->vsize = atol(fld[2]);
			t->asize = atol(fld[3]);
			t->aitag = atoi(fld[5]);
			t->dur = atol(fld[8]);
			t->title = xstrdup(fld[9]);
			t->channel = n > 10 && fld[10][0] ? xstrdup(fld[10]) : NULL;
			if (n > 12) {
				char *e = fld[12] + strlen(fld[12]);
				while (e > fld[12] && (e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
				t->length = fld[12][0] ? xstrdup(fld[12]) : NULL;
			}
		}
		fclose(f);
		/* its 'continue watching' positions, for videos not watched here yet */
		_snwprintf(p, MAX_PATH, L"%s\\m480tube_resume.txt", app[i]);
		resume_load_file(p, "yt:");
	}
	EnterCriticalSection(&g_lcs);
	/* newest first (M480Tube appends) */
	for (i = nts - 1; i >= 0; i--) {
		WCHAR wid[20], vp[MAX_PATH], ap[MAX_PATH];
		int found = 0;
		Item *it;
		char meta[200], sz[24];
		long long vs = 0, as = 0;
		MultiByteToWideChar(CP_UTF8, 0, ts[i].id, -1, wid, 20);
		for (k = 0; k < nsaved && !found; k++) {
			_snwprintf(vp, MAX_PATH, L"%s\\%s.v", saved[k], wid);
			_snwprintf(ap, MAX_PATH, L"%s\\%s.a", saved[k], wid);
			vs = file_size(vp);
			if (vs > 0) found = 1;
		}
		if (!found) continue;
		as = file_size(ap);
		it = list_add(l);
		if (!it) break;
		it->kind = IT_FILE;
		it->path = xwcsdup(vp);
		it->apath = as > 0 ? xwcsdup(ap) : NULL;
		it->title = xstrdup(ts[i].title && ts[i].title[0] ? ts[i].title : ts[i].id);
		_snprintf(line, sizeof line, "yt:%s", ts[i].id);
		it->key = xstrdup(line);
		it->dur = ts[i].dur;
		it->ready = ts[i].state == 2 && (ts[i].vsize <= 0 || vs >= ts[i].vsize);
		fmt_size(sz, vs + (as > 0 ? as : 0));
		if (!it->ready) _snprintf(meta, sizeof meta, ts[i].state == 3 ? "M480Tube에서 받기 실패" : "M480Tube에서 받는 중...");
		else _snprintf(meta, sizeof meta, "%s%s%s · %s", ts[i].channel ? ts[i].channel : "", ts[i].channel ? " · " : "",
		               ts[i].length ? ts[i].length : "", sz);
		meta[sizeof meta - 1] = 0;
		it->meta = xstrdup(meta);
	}
	/* files without an index entry (index missing / another copy of M480Tube) */
	for (k = 0; k < nsaved; k++) {
		WIN32_FIND_DATAW fd;
		HANDLE h;
		_snwprintf(p, MAX_PATH, L"%s\\*.v", saved[k]);
		h = FindFirstFileW(p, &fd);
		if (h == INVALID_HANDLE_VALUE) continue;
		do {
			WCHAR vp[MAX_PATH], ap[MAX_PATH], id[40], *dot;
			char *u, meta[100], sz[24], key[64];
			int dup = 0;
			Item *it;
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
			if (fd.nFileSizeLow == 0 && fd.nFileSizeHigh == 0) continue;
			wcsncpy(id, fd.cFileName, 39);
			id[39] = 0;
			if ((dot = wcsrchr(id, L'.'))) *dot = 0;
			u = w_to_utf8(id, -1);
			_snprintf(key, sizeof key, "yt:%s", u ? u : "");
			key[sizeof key - 1] = 0;
			for (i = 0; i < l->n; i++) if (!strcmp(l->it[i].key, key)) dup = 1;
			if (dup) { free(u); continue; }
			_snwprintf(vp, MAX_PATH, L"%s\\%s", saved[k], fd.cFileName);
			_snwprintf(ap, MAX_PATH, L"%s\\%s.a", saved[k], id);
			it = list_add(l);
			if (!it) { free(u); break; }
			it->kind = IT_FILE;
			it->path = xwcsdup(vp);
			it->apath = file_size(ap) > 0 ? xwcsdup(ap) : NULL;
			it->title = xstrdup(u ? u : "?");
			it->key = xstrdup(key);
			it->ready = 1;
			fmt_size(sz, ((long long)fd.nFileSizeHigh << 32) + fd.nFileSizeLow);
			_snprintf(meta, sizeof meta, "M480Tube 저장 영상 · %s", sz);
			meta[sizeof meta - 1] = 0;
			it->meta = xstrdup(meta);
			free(u);
		} while (FindNextFileW(h, &fd));
		FindClose(h);
	}
	InterlockedIncrement((LONG *)&g_gen);
	LeaveCriticalSection(&g_lcs);
	for (i = 0; i < nts; i++) { free(ts[i].title); free(ts[i].channel); free(ts[i].length); }
	free(ts);
	if (l->sel >= l->n) l->sel = l->n - 1;
}

/* ---- folders ---- */
static const char *g_vexts[] = {
	"mp4", "m4v", "mov", "3gp", "3g2", "3gpp", "mkv", "webm", "avi", "divx", "xvid", "wmv", "asf", "flv", "f4v",
	"mpg", "mpeg", "mpe", "m1v", "m2v", "vob", "dat", "ts", "m2ts", "mts", "tp", "trp", "ogv", "ogm", "rm", "rmvb",
	"dv", "nut", "ivf", "mjpg", "mjpeg", "y4m", "264", "h264", "265", "hevc", "vc1", "k3g", "skm", "v", NULL
};
static const char *g_aexts[] = {
	"mp3", "m4a", "aac", "ac3", "eac3", "wav", "wma", "ogg", "oga", "opus", "flac", "ape", "wv", "tta", "amr", "awb",
	"caf", "aif", "aiff", "au", "mka", "mpc", "dts", "mp2", "mp1", "ra", "w64", "a", NULL
};

static int ext_in(const WCHAR *e, const char **list)
{
	int i;
	for (i = 0; list[i]; i++) if (wcsieq_a(e, (int)wcslen(e), list[i])) return 1;
	return 0;
}

static int is_media(const WCHAR *name, int *audio)
{
	const WCHAR *e = path_ext(name);
	*audio = 0;
	if (!*e) return 0;
	if (ext_in(e, g_vexts)) return 1;
	if (ext_in(e, g_aexts)) { *audio = 1; return 1; }
	return 0;
}

static int item_cmp(const void *a, const void *b)
{
	const Item *x = (const Item *)a, *y = (const Item *)b;
	if (x->kind != y->kind) return x->kind == IT_DIR ? -1 : 1;
	return _wcsicmp(path_name(x->path), path_name(y->path));
}

static void folder_load(void)
{
	List *l = &g_list[TAB_FOLDER];
	WCHAR p[MAX_PATH];
	WIN32_FIND_DATAW fd;
	HANDLE h;
	list_clear(l);
	if (!dir_exists(g_dir) && wcscmp(g_dir, L"\\")) wcscpy(g_dir, L"\\");
	_snwprintf(p, MAX_PATH, L"%s%s*", g_dir, g_dir[wcslen(g_dir) - 1] == L'\\' ? L"" : L"\\");
	EnterCriticalSection(&g_lcs);
	h = FindFirstFileW(p, &fd);
	if (h != INVALID_HANDLE_VALUE) {
		do {
			int dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0, audio = 0;
			WCHAR full[MAX_PATH];
			Item *it;
			if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
			if (!dir && !is_media(fd.cFileName, &audio)) continue;
			if (dir && (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN)) continue;
			_snwprintf(full, MAX_PATH, L"%s%s%s", g_dir, g_dir[wcslen(g_dir) - 1] == L'\\' ? L"" : L"\\", fd.cFileName);
			if (!dir && wcsieq_a(path_ext(fd.cFileName), 1, "a") && wcslen(path_ext(fd.cFileName)) == 1) {
				/* M480Tube sound half: shown with its .v picture file */
				WCHAR v[MAX_PATH];
				wcscpy(v, full);
				v[wcslen(v) - 1] = L'v';
				if (file_exists(v)) continue;
			}
			it = list_add(l);
			if (!it) break;
			it->kind = dir ? IT_DIR : IT_FILE;
			it->path = xwcsdup(full);
			it->key = path_key(full);
			{
				char *u = w_to_utf8(fd.cFileName, -1);
				it->title = u ? u : xstrdup("?");
			}
			if (dir) {
				it->meta = xstrdup((fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY) ? "메모리 카드" : "폴더");
			} else {
				char meta[120], sz[24], ext[16];
				char *e = w_to_utf8(path_ext(fd.cFileName), -1);
				int k;
				fmt_size(sz, ((long long)fd.nFileSizeHigh << 32) + fd.nFileSizeLow);
				_snprintf(ext, sizeof ext, "%s", e ? e : "");
				ext[sizeof ext - 1] = 0;
				for (k = 0; ext[k]; k++) if (ext[k] >= 'a' && ext[k] <= 'z') ext[k] -= 32;
				free(e);
				if (wcsieq_a(path_ext(fd.cFileName), 1, "v") && wcslen(path_ext(fd.cFileName)) == 1) {
					WCHAR a[MAX_PATH];
					wcscpy(a, full);
					a[wcslen(a) - 1] = L'a';
					if (file_exists(a)) it->apath = xwcsdup(a);
					strcpy(ext, "M480Tube");
				}
				_snprintf(meta, sizeof meta, "%s%s · %s", audio ? "♪ " : "", ext, sz);
				meta[sizeof meta - 1] = 0;
				it->meta = xstrdup(meta);
				it->ready = 1;
			}
		} while (FindNextFileW(h, &fd));
		FindClose(h);
	}
	if (l->n > 1) qsort(l->it, l->n, sizeof(Item), item_cmp);
	InterlockedIncrement((LONG *)&g_gen);
	LeaveCriticalSection(&g_lcs);
	l->scroll = 0;
	l->sel = -1;
}

static void recent_list_load(void)
{
	List *l = &g_list[TAB_RECENT];
	int i;
	list_clear(l);
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < g_nrec; i++) {
		Item *it = list_add(l);
		char meta[300], *dir;
		WCHAR d[MAX_PATH], *s;
		if (!it) break;
		it->kind = IT_FILE;
		it->path = xwcsdup(g_rec[i].path);
		it->apath = g_rec[i].apath ? xwcsdup(g_rec[i].apath) : NULL;
		it->title = xstrdup(g_rec[i].title);
		it->key = xstrdup(g_rec[i].key);
		it->dur = g_rec[i].dur;
		it->ready = file_exists(g_rec[i].path);
		wcsncpy(d, g_rec[i].path, MAX_PATH - 1);
		d[MAX_PATH - 1] = 0;
		if ((s = wcsrchr(d, L'\\'))) *s = 0;
		dir = w_to_utf8(d, -1);
		if (!it->ready) _snprintf(meta, sizeof meta, "파일이 없음 (옮겼거나 지움)");
		else if (!strncmp(it->key, "yt:", 3)) _snprintf(meta, sizeof meta, "유튜브 저장 영상");
		else _snprintf(meta, sizeof meta, "%s", dir && dir[0] ? dir : "\\");
		meta[sizeof meta - 1] = 0;
		it->meta = xstrdup(meta);
		free(dir);
	}
	InterlockedIncrement((LONG *)&g_gen);
	LeaveCriticalSection(&g_lcs);
	if (l->sel >= l->n) l->sel = l->n - 1;
}

static void load_tab(int t)
{
	if (t == TAB_YT) yt_load();
	else if (t == TAB_FOLDER) folder_load();
	else recent_list_load();
	thumbs_kick();
}

/* ------------------------------------------------------------------ */
/* geometry                                                            */
/* ------------------------------------------------------------------ */
static int client_w(void) { RECT r; GetClientRect(g_hwnd, &r); return r.right; }
static int client_h(void) { RECT r; GetClientRect(g_hwnd, &r); return r.bottom; }
static int list_top(void) { return TOPBAR + TABH + (g_tab == TAB_FOLDER ? PATHH : 0); }
static int list_bottom(void) { return client_h() - STATH; }
static int list_h(void) { int h = list_bottom() - list_top(); return h > 0 ? h : 1; }
static List *cur(void) { return &g_list[g_tab]; }

static void clamp_scroll(List *l)
{
	int max = l->n * RH - list_h();
	if (max < 0) max = 0;
	if (l->scroll > max) l->scroll = max;
	if (l->scroll < 0) l->scroll = 0;
}

static void list_invalidate(void)
{
	RECT r;
	GetClientRect(g_hwnd, &r);
	r.top = list_top();
	r.bottom = list_bottom();
	InvalidateRect(g_hwnd, &r, FALSE);
}

static void status_set(const char *s)
{
	RECT r;
	strncpy(g_status, s, sizeof g_status - 1);
	g_status[sizeof g_status - 1] = 0;
	GetClientRect(g_hwnd, &r);
	r.top = r.bottom - STATH;
	InvalidateRect(g_hwnd, &r, FALSE);
}

static void scroll_rects(RECT *up, RECT *dn)
{
	int w = client_w(), b = list_bottom();
	SetRect(dn, w - SBW - 4, b - SBW - 4, w - 4, b - 4);
	SetRect(up, w - SBW - 4, b - 2 * SBW - 10, w - 4, b - SBW - 10);
}

static void ensure_visible(List *l, int i)
{
	if (i < 0) return;
	if (i * RH < l->scroll) l->scroll = i * RH;
	if ((i + 1) * RH > l->scroll + list_h()) l->scroll = (i + 1) * RH - list_h();
	clamp_scroll(l);
}

/* ------------------------------------------------------------------ */
/* painting                                                            */
/* ------------------------------------------------------------------ */
static HBITMAP g_tdib;
static unsigned short *g_tbits;
static HDC g_tdc;

static void draw_thumb(HDC dc, int x, int y, const unsigned short *px)
{
	int r;
	if (!g_tdib) {
		struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
		memset(&bi, 0, sizeof bi);
		bi.h.biSize = sizeof(BITMAPINFOHEADER);
		bi.h.biWidth = TW;
		bi.h.biHeight = -TH;
		bi.h.biPlanes = 1;
		bi.h.biBitCount = 16;
		bi.h.biCompression = BI_BITFIELDS;
		bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
		g_tdib = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&g_tbits, NULL, 0);
		g_tdc = CreateCompatibleDC(dc);
		SelectObject(g_tdc, g_tdib);
	}
	if (!g_tbits) return;
	for (r = 0; r < TH; r++) memcpy(g_tbits + r * TW, px + r * TW, TW * 2);   /* stride: TW*2 is a multiple of 4 */
	BitBlt(dc, x, y, TW, TH, g_tdc, 0, 0, SRCCOPY);
}

static void draw_icon_box(HDC dc, int x, int y, int kind, const char *label)
{
	RECT rc;
	fill(dc, x, y, x + TW, y + TH, kind == IT_DIR ? RGB(40, 40, 30) : RGB(36, 36, 44));
	if (kind == IT_DIR) {
		/* a folder */
		fill(dc, x + 18, y + 10, x + 34, y + 15, RGB(240, 190, 60));
		fill(dc, x + 18, y + 14, x + 54, y + 34, RGB(240, 190, 60));
		fill(dc, x + 18, y + 18, x + 54, y + 34, RGB(250, 210, 90));
	} else {
		SetTextColor(dc, C_DIM);
		SelectObject(dc, g_fonts);
		SetRect(&rc, x, y, x + TW, y + TH);
		text_u8(dc, label, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
}

static void paint(HDC dc)
{
	int w = client_w(), h = client_h(), i, t;
	List *l = cur();
	RECT rc;
	static const char *tabs[NTABS] = { "유튜브 저장", "폴더", "최근" };
	int lt = list_top(), lb = list_bottom();
	SetBkMode(dc, TRANSPARENT);
	/* top bar */
	fill(dc, 0, 0, w, TOPBAR, C_BAR);
	fill(dc, 8, 8, 30, 22, C_RED);
	{
		POINT tri[3];
		HBRUSH br = CreateSolidBrush(RGB(255, 255, 255)), ob;
		HPEN op = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
		tri[0].x = 16; tri[0].y = 11; tri[1].x = 16; tri[1].y = 19; tri[2].x = 23; tri[2].y = 15;
		ob = (HBRUSH)SelectObject(dc, br);
		Polygon(dc, tri, 3);
		SelectObject(dc, ob);
		SelectObject(dc, op);
		DeleteObject(br);
	}
	SelectObject(dc, g_fontb);
	SetTextColor(dc, C_TXT);
	SetRect(&rc, 36, 0, w - 44, TOPBAR);
	text_u8(dc, "M480 플레이어", &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	/* menu button (three lines) */
	fill(dc, w - 30, 9, w - 12, 11, C_TXT);
	fill(dc, w - 30, 14, w - 12, 16, C_TXT);
	fill(dc, w - 30, 19, w - 12, 21, C_TXT);
	/* tabs */
	fill(dc, 0, TOPBAR, w, TOPBAR + TABH, C_BG);
	SelectObject(dc, g_font);
	for (t = 0; t < NTABS; t++) {
		int x0 = w * t / NTABS, x1 = w * (t + 1) / NTABS;
		SetTextColor(dc, t == g_tab ? C_TXT : C_DIM);
		SetRect(&rc, x0, TOPBAR, x1, TOPBAR + TABH - 3);
		text_u8(dc, tabs[t], &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		if (t == g_tab) fill(dc, x0 + 10, TOPBAR + TABH - 3, x1 - 10, TOPBAR + TABH, C_RED);
	}
	fill(dc, 0, TOPBAR + TABH - 1, w, TOPBAR + TABH, RGB(50, 50, 50));
	/* path bar */
	if (g_tab == TAB_FOLDER) {
		int y = TOPBAR + TABH;
		fill(dc, 0, y, w, y + PATHH, C_BAR);
		fill(dc, 4, y + 3, 58, y + PATHH - 3, RGB(70, 70, 70));
		SetTextColor(dc, C_TXT);
		SetRect(&rc, 4, y + 3, 58, y + PATHH - 3);
		text_u8(dc, "▲ 위로", &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		SelectObject(dc, g_fonts);
		SetTextColor(dc, C_DIM);
		SetRect(&rc, 64, y, w - 4, y + PATHH);
		DrawTextW(dc, g_dir, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | TXT_ELLIPSIS);
	}
	/* rows */
	fill(dc, 0, lt, w, lb, C_BG);
	{
		HRGN clip = CreateRectRgn(0, lt, w, lb);
		SelectClipRgn(dc, clip);
		g_vis_first = l->scroll / RH;
		g_vis_last = (l->scroll + list_h()) / RH;
		for (i = g_vis_first; i <= g_vis_last && i < l->n; i++) {
			Item *it = &l->it[i];
			int y = lt + i * RH - l->scroll, ri;
			char durs[24], label[24];
			if (i == l->sel) fill(dc, 0, y, w, y + RH, C_SEL);
			if (it->thumb) draw_thumb(dc, 4, y + 5, it->thumb);
			else {
				int audio = 0;
				if (it->kind == IT_FILE) is_media(it->path, &audio);
				_snprintf(label, sizeof label, "%s", it->kind == IT_DIR ? "" : !it->ready ? "…" : audio ? "♪" : it->tstate == 1 ? "..." : "▶");
				label[sizeof label - 1] = 0;
				draw_icon_box(dc, 4, y + 5, it->kind, label);
			}
			/* length on the picture */
			fmt_dur(durs, it->dur);
			ri = resume_find(it->key);
			if (durs[0] && it->kind == IT_FILE) {
				SIZE sz;
				WCHAR wd[24];
				MultiByteToWideChar(CP_UTF8, 0, durs, -1, wd, 24);
				SelectObject(dc, g_fonts);
				GetTextExtentPoint32W(dc, wd, (int)wcslen(wd), &sz);
				fill(dc, 4 + TW - sz.cx - 4, y + 5 + TH - 14, 4 + TW, y + 5 + TH, RGB(0, 0, 0));
				SetTextColor(dc, RGB(255, 255, 255));
				SetRect(&rc, 4 + TW - sz.cx - 2, y + 5 + TH - 14, 4 + TW, y + 5 + TH);
				DrawTextW(dc, wd, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
			}
			/* where it was left: red bar under the picture */
			if (ri >= 0 && it->kind == IT_FILE) {
				long d = g_res[ri].dur > 0 ? g_res[ri].dur : it->dur;
				if (d > 0) {
					int bw = (int)((long long)g_res[ri].pos * TW / d);
					if (bw > TW) bw = TW;
					fill(dc, 4, y + 5 + TH, 4 + TW, y + 5 + TH + 3, RGB(80, 80, 80));
					fill(dc, 4, y + 5 + TH, 4 + bw, y + 5 + TH + 3, C_RED);
				}
			}
			SelectObject(dc, it->kind == IT_DIR ? g_fontb : g_font);
			SetTextColor(dc, it->ready || it->kind == IT_DIR ? C_TXT : C_DIM);
			SetRect(&rc, TW + 10, y + 3, w - 6, y + 36);
			text_u8(dc, it->title, &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | (it->kind == IT_DIR ? DT_VCENTER | DT_SINGLELINE : 0));
			SelectObject(dc, g_fonts);
			SetTextColor(dc, C_DIM);
			SetRect(&rc, TW + 10, y + 36, w - 6, y + RH - 2);
			if (ri >= 0 && it->kind == IT_FILE && it->ready) {
				char m2[300], ps[24];
				fmt_dur(ps, g_res[ri].pos);
				_snprintf(m2, sizeof m2, "%s · %s까지 봄", it->meta ? it->meta : "", ps);
				m2[sizeof m2 - 1] = 0;
				text_u8(dc, m2, &rc, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | TXT_ELLIPSIS);
			} else text_u8(dc, it->meta, &rc, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX | TXT_ELLIPSIS);
			fill(dc, TW + 10, y + RH - 1, w, y + RH, RGB(40, 40, 40));
		}
		if (l->n == 0) {
			SelectObject(dc, g_font);
			SetTextColor(dc, C_DIM);
			SetRect(&rc, 14, lt + 20, w - 14, lb - 10);
			text_u8(dc, g_tab == TAB_YT ? "M480Tube에서 저장한 영상이 없습니다.\n\nM480Tube에서 영상을 길게 눌러 '저장하기 (오프라인)'를 고르면 메모리 카드에 저장되고, 여기서 인터넷 없이 볼 수 있습니다.\n\n다른 동영상 파일은 [폴더] 탭에서 여세요."
			        : g_tab == TAB_FOLDER ? "이 폴더에는 동영상/음악 파일이 없습니다."
			        : "아직 재생한 파일이 없습니다.",
			        &rc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
		}
		/* scroll buttons */
		if (l->n * RH > list_h()) {
			RECT up, dn;
			scroll_rects(&up, &dn);
			fill(dc, up.left, up.top, up.right, up.bottom, RGB(70, 70, 70));
			fill(dc, dn.left, dn.top, dn.right, dn.bottom, RGB(70, 70, 70));
			SelectObject(dc, g_font);
			SetTextColor(dc, C_TXT);
			text_u8(dc, "▲", &up, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
			text_u8(dc, "▼", &dn, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		SelectClipRgn(dc, NULL);
		DeleteObject(clip);
	}
	/* status line */
	fill(dc, 0, h - STATH, w, h, C_BAR);
	SelectObject(dc, g_fonts);
	SetTextColor(dc, C_DIM);
	SetRect(&rc, 6, h - STATH, w - 6, h);
	text_u8(dc, g_status, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | TXT_ELLIPSIS);
}

static void on_paint(void)
{
	PAINTSTRUCT ps;
	HDC dc = BeginPaint(g_hwnd, &ps);
	int w = client_w(), h = client_h();
	HDC mdc = CreateCompatibleDC(dc);
	HBITMAP bm = CreateCompatibleBitmap(dc, w > 0 ? w : 1, h > 0 ? h : 1), ob;
	if (mdc && bm) {
		ob = (HBITMAP)SelectObject(mdc, bm);
		EnterCriticalSection(&g_lcs);
		paint(mdc);
		LeaveCriticalSection(&g_lcs);
		BitBlt(dc, 0, 0, w, h, mdc, 0, 0, SRCCOPY);
		SelectObject(mdc, ob);
	}
	if (bm) DeleteObject(bm);
	if (mdc) DeleteDC(mdc);
	EndPaint(g_hwnd, &ps);
}

/* ------------------------------------------------------------------ */
/* playing                                                             */
/* ------------------------------------------------------------------ */
typedef struct { WCHAR *path, *apath; char *title, *key; long dur; } Entry;
static Entry *g_pl;          /* play list: the playable files of the list it was started from */
static int g_npl, g_ppos;
static char g_play_key[1100];
static DWORD g_resume_tick;
static int g_pip, g_pip_hidden;
static RECT g_pip_rc;
static int g_pip_down, g_pip_moved, g_pip_dx, g_pip_dy, g_pip_sx, g_pip_sy, g_pip_taps, g_pip_sizing;
static int g_end_handled;
#define PIP_HANDLE_W 18
#define PIP_HANDLE_H 56

static void pl_free(void)
{
	int i;
	for (i = 0; i < g_npl; i++) { free(g_pl[i].path); free(g_pl[i].apath); free(g_pl[i].title); free(g_pl[i].key); }
	free(g_pl);
	g_pl = NULL;
	g_npl = g_ppos = 0;
}

static void fullscreen(HWND h, int on)
{
#ifdef _WIN32_WCE
	if (on) {
		SHFullScreen(h, SHFS_HIDETASKBAR | SHFS_HIDESIPBUTTON | SHFS_HIDESTARTICON);
		MoveWindow(h, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), TRUE);
	} else {
		SHFullScreen(h, SHFS_SHOWTASKBAR | SHFS_SHOWSIPBUTTON | SHFS_SHOWSTARTICON);
	}
#else
	(void)h; (void)on;
#endif
}

static void pip_enter(void);

static void close_player(void)
{
	HWND h = g_play_hwnd;
	if (!h) return;
	KillTimer(h, TM_PLAYER);
	if (g_player) {
		int st = player_state(g_player);
		if (st == PS_ENDED) resume_forget(g_play_key);
		else if (st == PS_PLAYING || st == PS_PAUSED || st == PS_BUFFERING)
			resume_set(g_play_key, player_position(g_player), player_duration(g_player));
		resume_save();
		g_land_ori = player_land_ori(g_player);
		settings_save();
		player_close(g_player);
		g_player = NULL;
	}
	g_play_hwnd = NULL;
	if (!g_pip) fullscreen(h, 0);
	g_pip = g_pip_hidden = 0;
	g_pip_down = 0;
	DestroyWindow(h);
	SetForegroundWindow(g_hwnd);
	if (g_tab == TAB_RECENT) recent_list_load();
	InvalidateRect(g_hwnd, NULL, FALSE);
	thumbs_kick();
}

static void play_entry(int idx, int from_start, int want_pip)
{
	Entry *e;
	PlayReq r;
	HWND h;
	int ri;
	if (idx < 0 || idx >= g_npl) return;
	if (g_player) {
		if (g_pip) want_pip = 1;
		close_player();
	}
	e = &g_pl[idx];
	g_ppos = idx;
	if (!file_exists(e->path)) {
		msgbox_u8("파일을 찾을 수 없습니다. 메모리 카드를 확인하세요.", MB_OK | MB_ICONEXCLAMATION, NULL);
		return;
	}
#ifdef _WIN32_WCE
	h = CreateWindowW(PLAYCLASS, L"M480Player 재생", WS_VISIBLE, 0, 0,
	                  GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, g_inst, NULL);
#else
	{
		RECT wr;
		GetWindowRect(g_hwnd, &wr);
		h = CreateWindowW(PLAYCLASS, L"M480Player 재생", WS_POPUP | WS_VISIBLE, wr.left, wr.top,
		                  wr.right - wr.left, wr.bottom - wr.top, NULL, NULL, g_inst, NULL);
	}
#endif
	if (!h) return;
	g_play_hwnd = h;
	fullscreen(h, 1);
	memset(&r, 0, sizeof r);
	r.vpath = e->path;
	r.apath = e->apath;
	r.title = e->title;
	r.dur_hint = e->dur;
	ri = resume_find(e->key);
	r.start_ms = (!from_start && ri >= 0) ? g_res[ri].pos - 3000 : 0;
	if (r.start_ms < 0) r.start_ms = 0;
	r.ori_mode = g_ori_mode;
	r.land_ori = g_land_ori;
	r.fill = g_fill;
	r.show_stats = g_stats;
	r.has_next = idx + 1 < g_npl;
	strncpy(g_play_key, e->key, sizeof g_play_key - 1);
	g_play_key[sizeof g_play_key - 1] = 0;
	g_resume_tick = GetTickCount();
	g_end_handled = 0;
	g_player = player_open(h, &r);
	recent_add(e->key, e->path, e->apath, e->title, e->dur);
	SetTimer(h, TM_PLAYER, 250, NULL);
	SetForegroundWindow(h);
	status_set("");
	if (want_pip) pip_enter();
}

/* play item i of the current list; the list's other playable files become the play list */
static void play_item(int i, int from_start, int want_pip)
{
	List *l = cur();
	int k, start = 0;
	if (i < 0 || i >= l->n || l->it[i].kind != IT_FILE) return;
	if (!l->it[i].ready) { status_set(l->it[i].meta ? l->it[i].meta : "아직 재생할 수 없습니다"); return; }
	pl_free();
	g_pl = (Entry *)calloc(l->n, sizeof(Entry));
	if (!g_pl) return;
	for (k = 0; k < l->n; k++) {
		Item *it = &l->it[k];
		int audio = 0;
		if (it->kind != IT_FILE || !it->ready) continue;
		/* a video list continues with videos only (and music with music) */
		is_media(it->path, &audio);
		if (k != i) {
			int a0 = 0;
			is_media(l->it[i].path, &a0);
			if (audio != a0) continue;
		}
		if (k == i) start = g_npl;
		g_pl[g_npl].path = xwcsdup(it->path);
		g_pl[g_npl].apath = it->apath ? xwcsdup(it->apath) : NULL;
		g_pl[g_npl].title = xstrdup(it->title);
		g_pl[g_npl].key = xstrdup(it->key);
		g_pl[g_npl].dur = it->dur;
		g_npl++;
	}
	play_entry(start, from_start, want_pip);
}

static void play_path(const WCHAR *path)
{
	char *u;
	const WCHAR *n = path_name(path);
	WCHAR a[MAX_PATH];
	pl_free();
	g_pl = (Entry *)calloc(1, sizeof(Entry));
	if (!g_pl) return;
	g_pl[0].path = xwcsdup(path);
	if (wcsieq_a(path_ext(path), 1, "v") && wcslen(path_ext(path)) == 1 && wcslen(path) < MAX_PATH) {
		wcscpy(a, path);
		a[wcslen(a) - 1] = L'a';
		if (file_exists(a)) g_pl[0].apath = xwcsdup(a);
	}
	u = w_to_utf8(n, -1);
	g_pl[0].title = u ? u : xstrdup("?");
	g_pl[0].key = path_key(path);
	g_npl = 1;
	play_entry(0, 0, 0);
}

/* ---------------- PIP ---------------- */
static void pip_work(RECT *wa)
{
#ifdef _WIN32_WCE
	if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, wa, 0))
#endif
		SetRect(wa, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

/* default size: a bit over a quarter of the screen, in the picture's shape */
static void pip_default_rect(RECT *r)
{
	RECT wa;
	int sw, sh, vw = 16, vh = 9, w, h;
	pip_work(&wa);
	sw = GetSystemMetrics(SM_CXSCREEN);
	sh = GetSystemMetrics(SM_CYSCREEN);
	if (g_player) player_src_size(g_player, &vw, &vh);
	if (vw <= 0 || vh <= 0) { vw = 16; vh = 9; }
	if (vw >= vh) {
		w = (sw < sh ? sw : sh) * 62 / 100;
		if (g_pip_w) w = g_pip_w;
		if (vw == vh) w = w * 6 / 10;              /* sound only: a small square */
		h = w * vh / vw;
	} else {
		h = sh * 42 / 100;
		if (g_pip_w) h = g_pip_w * 16 / 9;
		if (h > sh - 40) h = sh - 40;
		w = h * vw / vh;
	}
	if (w > sw - 6) { w = sw - 6; h = w * vh / vw; }
	SetRect(r, wa.right - w - 3, wa.top + 3, wa.right - 3, wa.top + 3 + h);
}

static void pip_place(const RECT *r)
{
	HWND h = g_play_hwnd;
	if (!h) return;
	SetWindowPos(h, HWND_TOPMOST, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_SHOWWINDOW | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static void pip_enter(void)
{
	HWND h = g_play_hwnd;
	if (!h || !g_player || g_pip) return;
	g_pip = 1;
	g_pip_hidden = 0;
	if (IsRectEmpty(&g_pip_rc)) pip_default_rect(&g_pip_rc);
	else {
		/* keep the last spot but take this picture's shape */
		RECT d;
		pip_default_rect(&d);
		OffsetRect(&d, g_pip_rc.left - d.left, g_pip_rc.top - d.top);
		g_pip_rc = d;
		{
			int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
			if (g_pip_rc.right > sw) OffsetRect(&g_pip_rc, sw - g_pip_rc.right, 0);
			if (g_pip_rc.bottom > sh) OffsetRect(&g_pip_rc, 0, sh - g_pip_rc.bottom);
		}
	}
	fullscreen(h, 0);
	player_set_pip(g_player, 1, 0);
	SetWindowLongW(h, GWL_STYLE, WS_POPUP | WS_BORDER | WS_VISIBLE);
	pip_place(&g_pip_rc);
	SetForegroundWindow(g_hwnd);       /* back to the list, the video floats on top */
	InvalidateRect(g_hwnd, NULL, TRUE);
	status_set("PIP: 끌어서 옮기기 · 옆으로 밀면 숨기 · 한 번 누르면 일시정지 · 두 번 누르면 크게");
}

static void pip_leave(void)
{
	HWND h = g_play_hwnd;
	if (!h || !g_pip) return;
	g_pip = 0;
	g_pip_hidden = 0;
	if (g_player) player_set_pip(g_player, 0, 0);
	SetWindowLongW(h, GWL_STYLE, WS_VISIBLE);
	SetWindowPos(h, HWND_NOTOPMOST, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), SWP_SHOWWINDOW);
	SetForegroundWindow(h);
	fullscreen(h, 1);
	if (g_player) player_resize(g_player);
}

static void pip_hide(int side)
{
	RECT wa, r;
	int cy;
	pip_work(&wa);
	g_pip_hidden = side;
	cy = (g_pip_rc.top + g_pip_rc.bottom) / 2;
	if (cy - PIP_HANDLE_H / 2 < wa.top) cy = wa.top + PIP_HANDLE_H / 2;
	if (side == 1) SetRect(&r, 0, cy - PIP_HANDLE_H / 2, PIP_HANDLE_W, cy + PIP_HANDLE_H / 2);
	else SetRect(&r, GetSystemMetrics(SM_CXSCREEN) - PIP_HANDLE_W, cy - PIP_HANDLE_H / 2, GetSystemMetrics(SM_CXSCREEN), cy + PIP_HANDLE_H / 2);
	if (g_player) player_set_pip(g_player, 1, side);
	pip_place(&r);
}

static void pip_show(void)
{
	int w = g_pip_rc.right - g_pip_rc.left, sw = GetSystemMetrics(SM_CXSCREEN);
	if (g_pip_hidden == 1) OffsetRect(&g_pip_rc, 3 - g_pip_rc.left, 0);
	else OffsetRect(&g_pip_rc, sw - 3 - w - g_pip_rc.left, 0);
	g_pip_hidden = 0;
	if (g_player) player_set_pip(g_player, 1, 0);
	pip_place(&g_pip_rc);
}

/* finger lifted after a drag: hide if pushed off an edge, else keep it on screen */
static void pip_drop(void)
{
	RECT wr, wa;
	int w, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
	GetWindowRect(g_play_hwnd, &wr);
	w = wr.right - wr.left;
	pip_work(&wa);
	g_pip_rc = wr;
	if (wr.left < -w / 3) { pip_hide(1); return; }
	if (wr.right > sw + w / 3) { pip_hide(2); return; }
	if (g_pip_rc.left < 0) OffsetRect(&g_pip_rc, -g_pip_rc.left, 0);
	if (g_pip_rc.right > sw) OffsetRect(&g_pip_rc, sw - g_pip_rc.right, 0);
	if (g_pip_rc.top < wa.top) OffsetRect(&g_pip_rc, 0, wa.top - g_pip_rc.top);
	if (g_pip_rc.bottom > sh) OffsetRect(&g_pip_rc, 0, sh - g_pip_rc.bottom);
	pip_place(&g_pip_rc);
}

/* touches on the small window: drag = move, tap = pause, double tap = full screen, x = close */
static int pip_mouse(HWND h, UINT m, LPARAM l)
{
	POINT pt;
	pt.x = (short)LOWORD(l);
	pt.y = (short)HIWORD(l);
	if (m == WM_LBUTTONDOWN) {
		RECT cr, wr;
		GetClientRect(h, &cr);
		if (!g_pip_hidden && pt.x >= cr.right - 22 && pt.y < 22) { PostMessageW(h, WM_CLOSE, 0, 0); return 1; }
		g_pip_sizing = !g_pip_hidden && pt.x < 24 && pt.y >= cr.bottom - 24;
		ClientToScreen(h, &pt);
		g_pip_down = 1;
		g_pip_moved = 0;
		g_pip_sx = pt.x; g_pip_sy = pt.y;
		GetWindowRect(h, &wr);
		g_pip_dx = pt.x - wr.left;
		g_pip_dy = pt.y - wr.top;
		SetCapture(h);
		return 1;
	}
	if (m == WM_MOUSEMOVE) {
		if (!g_pip_down || g_pip_hidden) return 1;
		ClientToScreen(h, &pt);
		if (g_pip_sizing) {
			/* the top-right corner stays put; the picture keeps its shape */
			RECT wr;
			int vw = 16, vh = 9, w, hh, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
			GetWindowRect(h, &wr);
			if (g_player) player_src_size(g_player, &vw, &vh);
			if (vw <= 0 || vh <= 0) { vw = 16; vh = 9; }
			w = wr.right - pt.x;
			if (w < 80) w = 80;
			if (w > sw) w = sw;
			hh = w * vh / vw;
			if (hh > sh - 30) { hh = sh - 30; w = hh * vw / vh; }
			if (abs(w - (wr.right - wr.left)) < 4) return 1;
			g_pip_moved = 1;
			SetWindowPos(h, HWND_TOPMOST, wr.right - w, wr.top, w, hh, SWP_NOACTIVATE);
			return 1;
		}
		if (!g_pip_moved && abs(pt.x - g_pip_sx) < 6 && abs(pt.y - g_pip_sy) < 6) return 1;
		g_pip_moved = 1;
		SetWindowPos(h, HWND_TOPMOST, pt.x - g_pip_dx, pt.y - g_pip_dy, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
		return 1;
	}
	if (m == WM_LBUTTONUP) {
		if (!g_pip_down) return 1;
		g_pip_down = 0;
		ReleaseCapture();
		if (g_pip_hidden) { pip_show(); return 1; }
		if (g_pip_sizing) {
			RECT wr;
			int vw = 16, vh = 9;
			g_pip_sizing = 0;
			GetWindowRect(h, &wr);
			if (g_player) player_src_size(g_player, &vw, &vh);
			/* remember as a landscape-equivalent width */
			g_pip_w = (vw > 0 && vh > 0 && vw < vh) ? (wr.bottom - wr.top) * 9 / 16 : wr.right - wr.left;
			settings_save();
			pip_drop();
			return 1;
		}
		if (g_pip_moved) { pip_drop(); return 1; }
		/* tap: wait a moment to see if a second tap follows */
		if (++g_pip_taps >= 2) { g_pip_taps = 0; KillTimer(h, TM_PIPTAP); pip_leave(); }
		else SetTimer(h, TM_PIPTAP, 300, NULL);
		return 1;
	}
	return 0;
}

static LRESULT CALLBACK play_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (g_pip && (m == WM_LBUTTONDOWN || m == WM_MOUSEMOVE || m == WM_LBUTTONUP) && pip_mouse(h, m, l)) return 0;
	switch (m) {
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(h, &ps);
		if (g_player) player_paint(g_player, dc);
		else fill(dc, 0, 0, 2000, 2000, RGB(0, 0, 0));
		EndPaint(h, &ps);
		return 0;
	}
	case WM_SIZE:
		if (g_player) player_resize(g_player);
		return 0;
	case WM_ACTIVATE:
		if (LOWORD(w) != WA_INACTIVE && !g_pip) fullscreen(h, 1);
		break;
	case WM_LBUTTONDOWN:
		if (g_player) {
			int t = player_tap(g_player, (short)LOWORD(l), (short)HIWORD(l));
			if (t == TAP_BACK) PostMessageW(h, WM_CLOSE, 0, 0);
			else if (t == TAP_PIP) pip_enter();
			else if (t == TAP_NEXT) PostMessageW(g_hwnd, WM_COMMAND, M_NEXT + 1000, 0);
		}
		return 0;
	case WM_MOUSEMOVE:
		if (g_player && (w & MK_LBUTTON)) player_drag(g_player, (short)LOWORD(l), (short)HIWORD(l), 0);
		return 0;
	case WM_LBUTTONUP:
		if (g_player) player_drag(g_player, (short)LOWORD(l), (short)HIWORD(l), 1);
		return 0;
	case WM_KEYDOWN:
		if (w == VK_ESCAPE || w == VK_BACK) { if (g_pip) pip_leave(); else PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
		if (g_player) player_key(g_player, (int)w);
		return 0;
	case WM_TIMER:
		if (w == TM_PIPTAP) {
			KillTimer(h, TM_PIPTAP);
			if (g_pip_taps == 1 && g_player) player_toggle_pause(g_player);
			g_pip_taps = 0;
			return 0;
		}
		if (g_player) {
			int st;
			player_tick(g_player);
			st = player_state(g_player);
			/* remember where we are every 30 s (battery can run out) */
			if (GetTickCount() - g_resume_tick > 30000 && st == PS_PLAYING) {
				g_resume_tick = GetTickCount();
				resume_set(g_play_key, player_position(g_player), player_duration(g_player));
				resume_save();
			}
			if (st == PS_ENDED && !g_end_handled) {
				g_end_handled = 1;
				resume_forget(g_play_key);
				resume_save();
				if (g_autonext && g_ppos + 1 < g_npl) PostMessageW(g_hwnd, WM_COMMAND, M_NEXT + 1000, 0);
			} else if (st != PS_ENDED) g_end_handled = 0;
		}
		return 0;
	case WM_CLOSE:
		close_player();
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

/* ------------------------------------------------------------------ */
/* file association (tap a video in the file explorer -> this player)  */
/* ------------------------------------------------------------------ */
static const char *g_assoc_exts[] = {
	"mp4", "m4v", "mov", "3gp", "3g2", "mkv", "webm", "avi", "divx", "wmv", "asf", "flv", "f4v",
	"mpg", "mpeg", "vob", "ts", "m2ts", "mts", "ogv", "rm", "rmvb", "k3g", "skm", NULL
};
#define PROGID L"M480Player.video"

static void reg_set(HKEY root, const WCHAR *key, const WCHAR *name, const WCHAR *val)
{
	HKEY k;
	DWORD disp;
	if (RegCreateKeyExW(root, key, 0, NULL, 0, 0, NULL, &k, &disp) == ERROR_SUCCESS) {
		RegSetValueExW(k, name, 0, REG_SZ, (const BYTE *)val, (DWORD)((wcslen(val) + 1) * sizeof(WCHAR)));
		RegCloseKey(k);
	}
}

static int reg_get(HKEY root, const WCHAR *key, const WCHAR *name, WCHAR *out, DWORD outbytes)
{
	HKEY k;
	DWORD type = 0, n = outbytes;
	int ok = 0;
	out[0] = 0;
	if (RegOpenKeyExW(root, key, 0, 0, &k) == ERROR_SUCCESS) {
		ok = RegQueryValueExW(k, name, NULL, &type, (BYTE *)out, &n) == ERROR_SUCCESS && type == REG_SZ;
		RegCloseKey(k);
	}
	if (!ok) out[0] = 0;
	return ok;
}

static void assoc(int on)
{
	WCHAR me[MAX_PATH], cmd[MAX_PATH + 20], icon[MAX_PATH + 8], key[64], old[128], wext[16];
	int i, n = 0;
	GetModuleFileNameW(NULL, me, MAX_PATH);
	if (on) {
		_snwprintf(cmd, MAX_PATH + 20, L"\"%s\" \"%%1\"", me);
		_snwprintf(icon, MAX_PATH + 8, L"%s,-1", me);
		reg_set(HKEY_CLASSES_ROOT, PROGID, NULL, L"M480Player 동영상");
		reg_set(HKEY_CLASSES_ROOT, PROGID L"\\DefaultIcon", NULL, icon);
		reg_set(HKEY_CLASSES_ROOT, PROGID L"\\Shell\\Open\\Command", NULL, cmd);
	}
	for (i = 0; g_assoc_exts[i]; i++) {
		MultiByteToWideChar(CP_ACP, 0, g_assoc_exts[i], -1, wext, 16);
		_snwprintf(key, 64, L".%s", wext);
		reg_get(HKEY_CLASSES_ROOT, key, NULL, old, sizeof old);
		if (on) {
			if (wcscmp(old, PROGID)) {
				/* remember what it was, to give it back */
				reg_set(HKEY_CLASSES_ROOT, PROGID L"\\Backup", wext, old[0] ? old : L"-");
				reg_set(HKEY_CLASSES_ROOT, key, NULL, PROGID);
			}
			n++;
		} else if (!wcscmp(old, PROGID)) {
			WCHAR back[128];
			if (reg_get(HKEY_CLASSES_ROOT, PROGID L"\\Backup", wext, back, sizeof back) && wcscmp(back, L"-")) reg_set(HKEY_CLASSES_ROOT, key, NULL, back);
			else {
				HKEY k;
				if (RegOpenKeyExW(HKEY_CLASSES_ROOT, key, 0, 0, &k) == ERROR_SUCCESS) { RegDeleteValueW(k, NULL); RegCloseKey(k); }
			}
			n++;
		}
	}
	if (on) msgbox_u8("이제 파일 탐색기(M480Files 등)에서 동영상 파일(mp4, avi, mkv, wmv, flv, 3gp ...)을 누르면 M480Player로 재생됩니다.\n\n되돌리려면 메뉴 > '파일 연결 해제'.", MB_OK, NULL);
	else msgbox_u8(n ? "파일 연결을 원래대로 돌려놓았습니다." : "M480Player에 연결된 파일 형식이 없습니다.", MB_OK, NULL);
}

/* ------------------------------------------------------------------ */
/* menus                                                               */
/* ------------------------------------------------------------------ */
static int popup_at(HMENU m, int x, int y, UINT align)
{
	POINT pt;
	pt.x = x;
	pt.y = y;
	ClientToScreen(g_hwnd, &pt);
	return TrackPopupMenuEx(m, TPM_RETURNCMD | align, pt.x, pt.y, g_hwnd, NULL);
}

static void show_menu(void)
{
	HMENU m = CreatePopupMenu(), o = CreatePopupMenu();
	int cmd;
	AppendMenuW(o, MF_STRING | (g_ori_mode == OM_AUTO ? MF_CHECKED : 0), M_ORI_AUTO, L"자동 (영상 모양대로)");
	AppendMenuW(o, MF_STRING | (g_ori_mode == OM_PORTRAIT ? MF_CHECKED : 0), M_ORI_PORT, L"항상 세로로 시작");
	AppendMenuW(o, MF_STRING | (g_ori_mode == OM_LANDSCAPE ? MF_CHECKED : 0), M_ORI_LAND, L"항상 가로로 시작");
	AppendMenuW(m, MF_POPUP, (UINT)o, L"화면 방향");
	AppendMenuW(m, MF_STRING | (g_fill ? MF_CHECKED : 0), M_FILL, L"처음부터 화면 꽉 채우기");
	AppendMenuW(m, MF_STRING | (g_autonext ? MF_CHECKED : 0), M_NEXT, L"끝나면 다음 영상 이어서");
	AppendMenuW(m, MF_STRING | (g_thumbs ? MF_CHECKED : 0), M_THUMBS, L"미리보기 그림 보기");
	AppendMenuW(m, MF_STRING | (g_stats ? MF_CHECKED : 0), M_STATS, L"화질·초당 프레임 표시");
	AppendMenuW(m, MF_SEPARATOR, 0, NULL);
	AppendMenuW(m, MF_STRING, M_ASSOC, L"동영상 파일 연결 (누르면 이 앱으로)");
	AppendMenuW(m, MF_STRING, M_UNASSOC, L"파일 연결 해제");
	AppendMenuW(m, MF_SEPARATOR, 0, NULL);
	AppendMenuW(m, MF_STRING, M_REFRESH, L"새로고침");
	AppendMenuW(m, MF_STRING, M_ABOUT, L"정보 / 지원 형식");
	AppendMenuW(m, MF_STRING, M_EXIT, L"끝내기");
	cmd = popup_at(m, client_w() - 4, TOPBAR, TPM_RIGHTALIGN | TPM_TOPALIGN);
	DestroyMenu(m);
	if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
}

static int g_ctx;

static void item_menu(int i, int x, int y)
{
	List *l = cur();
	Item *it;
	HMENU m;
	int cmd;
	if (i < 0 || i >= l->n) return;
	it = &l->it[i];
	if (it->kind == IT_DIR) return;
	m = CreatePopupMenu();
	if (it->ready) {
		if (resume_find(it->key) >= 0) {
			AppendMenuW(m, MF_STRING, C_PLAY, L"이어서 재생");
			AppendMenuW(m, MF_STRING, C_FROMSTART, L"처음부터 재생");
		} else AppendMenuW(m, MF_STRING, C_PLAY, L"재생");
		AppendMenuW(m, MF_STRING, C_PIP, L"PIP(작은 창)로 재생");
		AppendMenuW(m, MF_STRING, C_INFO, L"파일 정보 (코덱)");
	}
	if (g_tab == TAB_RECENT) AppendMenuW(m, MF_STRING, C_FORGET, L"최근 목록에서 지우기");
	if (g_tab == TAB_FOLDER) AppendMenuW(m, MF_STRING, C_DELETE, L"파일 삭제");
	g_ctx = i;
	cmd = popup_at(m, x, y, TPM_LEFTALIGN | TPM_TOPALIGN);
	DestroyMenu(m);
	if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
}

static void show_info(Item *it)
{
	char err[160], info[900], msg[1400], *p = w_to_utf8(it->path, -1);
	AVFormatContext *fc;
	SetCursor(LoadCursor(NULL, IDC_WAIT));
	fc = media_open(it->path, err, sizeof err);
	SetCursor(NULL);
	if (!fc) _snprintf(info, sizeof info, "열 수 없음: %s", err);
	else {
		media_describe(fc, info, sizeof info);
		media_close(&fc);
	}
	if (it->apath && (fc = media_open(it->apath, err, sizeof err))) {
		char a[400];
		int i;
		media_describe(fc, a, sizeof a);
		media_close(&fc);
		/* only the sound line of the .a file */
		for (i = 0; a[i]; i++) if (!strncmp(a + i, "소리:", strlen("소리:"))) { strncat(info, a + i, sizeof info - strlen(info) - 1); break; }
	}
	_snprintf(msg, sizeof msg, "%s\n\n%s\n%s", it->title, info, p ? p : "");
	msg[sizeof msg - 1] = 0;
	free(p);
	msgbox_u8(msg, MB_OK, NULL);
}

static void delete_item(Item *it)
{
	char q[700];
	int r = 0;
	_snprintf(q, sizeof q, "'%s'\n\n이 파일을 지울까요? 되돌릴 수 없습니다.", it->title);
	q[sizeof q - 1] = 0;
	msgbox_u8(q, MB_YESNO | MB_ICONQUESTION, &r);
	if (r != IDYES) return;
	if (g_player) close_player();
	if (!DeleteFileW(it->path)) { msgbox_u8("지우지 못했습니다 (쓰기 금지 또는 사용 중).", MB_OK | MB_ICONEXCLAMATION, NULL); return; }
	if (it->apath) DeleteFileW(it->apath);
	resume_forget(it->key);
	resume_save();
	recent_forget(it->key);
	load_tab(g_tab);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void about(void)
{
	msgbox_u8("M480 플레이어 " VERSION "\n\n"
	          "영상: H.264, H.265(HEVC), MPEG-4(DivX/Xvid), H.263, MPEG-1/2, WMV 1/2/3, VC-1, VP3/VP6/VP8/VP9, Theora, FLV, MJPEG, RealVideo, Cinepak, Indeo 등\n"
	          "소리: AAC, MP3, AC-3, E-AC-3, Vorbis, Opus, FLAC, ALAC, WMA, AMR, QCELP, PCM/ADPCM, APE, DTS 등\n"
	          "파일: MP4, MKV, WebM, AVI, WMV/ASF, FLV, MPG, VOB, TS, 3GP, K3G, OGG, RM/RMVB 등\n\n"
	          "M480 CPU가 느려서 큰 영상(720p 이상, 특히 H.265/VP9)은 프레임이 많이 빠질 수 있습니다. 480x272 이하의 영상이 가장 매끄럽습니다.\n\n"
	          "AV1 영상은 재생하지 못합니다.",
	          MB_OK, NULL);
}

/* ------------------------------------------------------------------ */
/* input on the list                                                   */
/* ------------------------------------------------------------------ */
static int g_down, g_drag, g_long_fired, g_down_x, g_down_y, g_down_scroll, g_down_item = -1;
static int g_sdir;           /* scroll button held: -1 up, 1 down */
static DWORD g_sdown;

static void folder_up(void)
{
	WCHAR *s;
	WCHAR old[MAX_PATH];
	int i;
	if (!wcscmp(g_dir, L"\\")) return;
	wcscpy(old, g_dir);
	s = wcsrchr(g_dir, L'\\');
	if (s == g_dir) g_dir[1] = 0;
	else if (s) *s = 0;
	folder_load();
	/* keep the folder we came from in view */
	for (i = 0; i < g_list[TAB_FOLDER].n; i++)
		if (!_wcsicmp(g_list[TAB_FOLDER].it[i].path, old)) { g_list[TAB_FOLDER].sel = i; ensure_visible(&g_list[TAB_FOLDER], i); break; }
	settings_save();
	thumbs_kick();
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void activate(int i)
{
	List *l = cur();
	if (i < 0 || i >= l->n) return;
	l->sel = i;
	if (l->it[i].kind == IT_DIR) {
		wcsncpy(g_dir, l->it[i].path, MAX_PATH - 1);
		g_dir[MAX_PATH - 1] = 0;
		folder_load();
		settings_save();
		thumbs_kick();
		InvalidateRect(g_hwnd, NULL, FALSE);
		return;
	}
	play_item(i, 0, 0);
}

static void set_tab(int t)
{
	if (t == g_tab) {
		/* again: back to the top */
		cur()->scroll = 0;
		list_invalidate();
		return;
	}
	g_tab = t;
	load_tab(t);
	clamp_scroll(cur());
	settings_save();
	status_set(t == TAB_YT ? "M480Tube에서 저장한 영상 · 길게 누르면 메뉴" : t == TAB_FOLDER ? "동영상·음악 파일 · 길게 누르면 메뉴" : "최근 재생한 파일");
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void scroll_by(int dy)
{
	List *l = cur();
	l->scroll += dy;
	clamp_scroll(l);
	list_invalidate();
	thumbs_kick();
}

static void on_down(int x, int y)
{
	int w = client_w();
	g_down = 1;
	g_drag = 0;
	g_long_fired = 0;
	g_down_x = x;
	g_down_y = y;
	g_down_item = -1;
	if (y < TOPBAR) { if (x > w - 44) show_menu(); g_down = 0; return; }
	if (y < TOPBAR + TABH) { set_tab(x * NTABS / (w > 0 ? w : 1)); g_down = 0; return; }
	if (g_tab == TAB_FOLDER && y < TOPBAR + TABH + PATHH) { if (x < 62) folder_up(); g_down = 0; return; }
	if (y >= list_bottom()) { g_down = 0; return; }
	if (cur()->n * RH > list_h()) {
		RECT up, dn;
		POINT pt;
		pt.x = x; pt.y = y;
		scroll_rects(&up, &dn);
		if (PtInRect(&up, pt) || PtInRect(&dn, pt)) {
			g_sdir = PtInRect(&up, pt) ? -1 : 1;
			g_sdown = GetTickCount();
			g_down = 0;
			SetCapture(g_hwnd);
			SetTimer(g_hwnd, TM_SCROLL, 40, NULL);
			return;
		}
	}
	g_down_scroll = cur()->scroll;
	g_down_item = (y - list_top() + cur()->scroll) / RH;
	if (g_down_item >= cur()->n) g_down_item = -1;
	SetCapture(g_hwnd);
	SetTimer(g_hwnd, TM_LONG, 600, NULL);
}

static void on_move(int x, int y)
{
	if (!g_down) return;
	if (!g_drag && (abs(y - g_down_y) > 6 || abs(x - g_down_x) > 10)) { g_drag = 1; KillTimer(g_hwnd, TM_LONG); }
	if (g_drag) {
		List *l = cur();
		l->scroll = g_down_scroll - (y - g_down_y);
		clamp_scroll(l);
		list_invalidate();
	}
}

static void on_up(int x, int y)
{
	(void)x; (void)y;
	if (g_sdir) {
		/* a short tap on a scroll button: a third of a page */
		if (GetTickCount() - g_sdown < 250) scroll_by(g_sdir * list_h() / 3);
		g_sdir = 0;
		KillTimer(g_hwnd, TM_SCROLL);
		ReleaseCapture();
		thumbs_kick();
		return;
	}
	if (!g_down) return;
	g_down = 0;
	KillTimer(g_hwnd, TM_LONG);
	ReleaseCapture();
	if (g_drag) { thumbs_kick(); return; }
	if (g_long_fired) return;
	if (g_down_item >= 0) activate(g_down_item);
}

static void on_key(int vk)
{
	List *l = cur();
	switch (vk) {
	case VK_UP:
		if (l->sel > 0) l->sel--;
		else l->sel = 0;
		ensure_visible(l, l->sel);
		list_invalidate();
		thumbs_kick();
		break;
	case VK_DOWN:
		if (l->sel < l->n - 1) l->sel++;
		ensure_visible(l, l->sel);
		list_invalidate();
		thumbs_kick();
		break;
	case VK_LEFT: set_tab((g_tab + NTABS - 1) % NTABS); break;
	case VK_RIGHT: set_tab((g_tab + 1) % NTABS); break;
	case VK_RETURN: activate(l->sel); break;
	case VK_ESCAPE: case VK_BACK: if (g_tab == TAB_FOLDER) folder_up(); break;
	case VK_F1: set_tab((g_tab + 1) % NTABS); break;
	case VK_F2: show_menu(); break;
	}
}

/* ------------------------------------------------------------------ */
/* main window                                                         */
/* ------------------------------------------------------------------ */
static void fit_window(void)
{
#ifdef _WIN32_WCE
	RECT r;
	SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
	MoveWindow(g_hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
#endif
}

static void open_cmdline(const WCHAR *cmd)
{
	WCHAR p[MAX_PATH];
	const WCHAR *s = cmd;
	int n;
	if (!cmd) return;
	while (*s == L' ' || *s == L'"') s++;
	wcsncpy(p, s, MAX_PATH - 1);
	p[MAX_PATH - 1] = 0;
	n = (int)wcslen(p);
	while (n > 0 && (p[n - 1] == L' ' || p[n - 1] == L'"')) p[--n] = 0;
	if (n && file_exists(p)) play_path(p);
}

static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	switch (m) {
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
		on_paint();
		return 0;
	case WM_SIZE:
		clamp_scroll(cur());
		InvalidateRect(h, NULL, FALSE);
		return 0;
	case WM_LBUTTONDOWN:
		on_down((short)LOWORD(l), (short)HIWORD(l));
		return 0;
	case WM_MOUSEMOVE:
		on_move((short)LOWORD(l), (short)HIWORD(l));
		return 0;
	case WM_LBUTTONUP:
		on_up((short)LOWORD(l), (short)HIWORD(l));
		return 0;
	case WM_KEYDOWN:
		on_key((int)w);
		return 0;
	case WM_TIMER:
		if (w == TM_LONG) {
			KillTimer(h, TM_LONG);
			if (g_down && !g_drag && g_down_item >= 0) {
				g_long_fired = 1;
				g_down = 0;
				ReleaseCapture();
				cur()->sel = g_down_item;
				list_invalidate();
				item_menu(g_down_item, g_down_x, g_down_y);
			}
		} else if (w == TM_SCROLL && g_sdir) {
			/* held: smooth scrolling, faster the longer it is held */
			DWORD held = GetTickCount() - g_sdown;
			int sp = held < 250 ? 0 : held < 1000 ? 8 : held < 2000 ? 16 : 30;
			if (sp) scroll_by(g_sdir * sp);
		}
		return 0;
	case WM_APP_THUMB:
		list_invalidate();
		return 0;
	case WM_COPYDATA: {
		/* another start with a file to play (file explorer) */
		COPYDATASTRUCT *cd = (COPYDATASTRUCT *)l;
		if (cd && cd->lpData && cd->cbData >= 2) {
			WCHAR p[MAX_PATH];
			int n = (int)(cd->cbData / 2);
			if (n > MAX_PATH - 1) n = MAX_PATH - 1;
			memcpy(p, cd->lpData, n * 2);
			p[n] = 0;
			open_cmdline(p);
		}
		return TRUE;
	}
	case WM_COMMAND:
		switch (LOWORD(w)) {
		case M_ORI_AUTO: g_ori_mode = OM_AUTO; break;
		case M_ORI_PORT: g_ori_mode = OM_PORTRAIT; break;
		case M_ORI_LAND: g_ori_mode = OM_LANDSCAPE; break;
		case M_FILL: g_fill = !g_fill; break;
		case M_NEXT: g_autonext = !g_autonext; break;
		case M_THUMBS: g_thumbs = !g_thumbs; thumbs_kick(); InvalidateRect(h, NULL, FALSE); break;
		case M_STATS: g_stats = !g_stats; break;
		case M_ASSOC: assoc(1); break;
		case M_UNASSOC: assoc(0); break;
		case M_REFRESH: g_ntapp = -1; load_tab(g_tab); InvalidateRect(h, NULL, FALSE); break;
		case M_ABOUT: about(); break;
		case M_EXIT: DestroyWindow(h); return 0;
		case M_NEXT + 1000:   /* next file of the play list */
			if (g_ppos + 1 < g_npl) play_entry(g_ppos + 1, 0, g_pip);
			return 0;
		case C_PLAY: play_item(g_ctx, 0, 0); return 0;
		case C_FROMSTART: play_item(g_ctx, 1, 0); return 0;
		case C_PIP: play_item(g_ctx, 0, 1); return 0;
		case C_INFO: if (g_ctx < cur()->n) show_info(&cur()->it[g_ctx]); return 0;
		case C_DELETE: if (g_ctx < cur()->n) delete_item(&cur()->it[g_ctx]); return 0;
		case C_FORGET:
			if (g_ctx < cur()->n) {
				recent_forget(cur()->it[g_ctx].key);
				recent_list_load();
				InvalidateRect(h, NULL, FALSE);
			}
			return 0;
		default: return 0;
		}
		settings_save();
		return 0;
	case WM_SETTINGCHANGE:
		if (w == SPI_SETWORKAREA) fit_window();
		break;
	case WM_ACTIVATE:
		if (LOWORD(w) != WA_INACTIVE) {
			fit_window();
			/* files may have been saved/removed meanwhile (M480Tube, explorer) */
			if (g_tab == TAB_YT && !g_player) { yt_load(); InvalidateRect(h, NULL, FALSE); thumbs_kick(); }
		}
		break;
	case WM_CLOSE:
		DestroyWindow(h);
		return 0;
	case WM_DESTROY:
		close_player();
		g_quit = 1;
		SetEvent(g_thumb_ev);
		settings_save();
		resume_save();
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

#ifdef _WIN32_WCE
int WINAPI WinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmd, int show)
#else
int WINAPI wWinMain(HINSTANCE hi, HINSTANCE hp, LPWSTR cmd, int show)
#endif
{
	WNDCLASSW wc;
	MSG msg;
	HWND prev;
	LOGFONTW lf;
	HANDLE th;
	(void)hp;
	prev = FindWindowW(APPNAME, NULL);
	if (prev) {
		if (cmd && cmd[0]) {
			COPYDATASTRUCT cd;
			cd.dwData = 1;
			cd.cbData = (DWORD)((wcslen(cmd) + 1) * sizeof(WCHAR));
			cd.lpData = (void *)cmd;
			SendMessageW(prev, WM_COPYDATA, 0, (LPARAM)&cd);
		}
		SetForegroundWindow((HWND)((ULONG_PTR)prev | 1));
		return 0;
	}
	g_inst = hi;
	plog_init();
	plog("M480Player %s start", VERSION);
	InitializeCriticalSection(&g_lcs);
	settings_load();
	{
		WCHAR p[MAX_PATH];
		app_path(p, L"m480player_resume.txt");
		resume_load_file(p, "");
	}
	recent_load();

	memset(&lf, 0, sizeof lf);
	lf.lfHeight = -14;
	lf.lfQuality = 5;
	g_font = CreateFontIndirectW(&lf);
	lf.lfWeight = FW_BOLD;
	lf.lfHeight = -14;
	g_fontb = CreateFontIndirectW(&lf);
	lf.lfWeight = FW_NORMAL;
	lf.lfHeight = -12;
	g_fonts = CreateFontIndirectW(&lf);

	memset(&wc, 0, sizeof wc);
	wc.lpfnWndProc = play_proc;
	wc.hInstance = hi;
	wc.lpszClassName = PLAYCLASS;
	RegisterClassW(&wc);

	memset(&wc, 0, sizeof wc);
	wc.lpfnWndProc = main_proc;
	wc.hInstance = hi;
	wc.lpszClassName = APPNAME;
#ifdef _WIN32_WCE
	wc.hIcon = LoadIconW(hi, MAKEINTRESOURCEW(1));
#endif
	RegisterClassW(&wc);
#ifdef _WIN32_WCE
	g_hwnd = CreateWindowW(APPNAME, L"M480 플레이어", WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, hi, NULL);
	if (g_hwnd) fit_window();
#else
	{
		int sw = getenv("M480P_W") ? atoi(getenv("M480P_W")) : 240;
		int sh = getenv("M480P_H") ? atoi(getenv("M480P_H")) : 400;
		RECT r = { 0, 0, 0, 0 };
		r.right = sw; r.bottom = sh;
		AdjustWindowRect(&r, WS_POPUP | WS_BORDER, FALSE);
		g_hwnd = CreateWindowW(APPNAME, L"M480 플레이어", WS_POPUP | WS_BORDER | WS_VISIBLE, 0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, hi, NULL);
	}
#endif
	if (!g_hwnd) return 1;
	/* the first tab with something in it */
	yt_load();
	if (g_tab == TAB_YT && g_list[TAB_YT].n == 0) g_tab = g_nrec ? TAB_RECENT : TAB_FOLDER;
	if (g_tab != TAB_YT) load_tab(g_tab);
	if (g_tab == TAB_FOLDER && !wcscmp(g_dir, L"\\")) {
		WCHAR cards[2][MAX_PATH];
		if (find_cards(cards, 2) > 0) { wcscpy(g_dir, cards[0]); folder_load(); }
	}
	status_set("M480 플레이어 " VERSION " · 길게 누르면 메뉴");
	ShowWindow(g_hwnd, show);
	UpdateWindow(g_hwnd);
	g_thumb_ev = CreateEventW(NULL, FALSE, TRUE, NULL);
	th = CreateThread(NULL, 0x40000, thumb_thread, NULL, THREAD_FLAGS, NULL);
	if (th) { SetThreadPriority(th, THREAD_PRIORITY_BELOW_NORMAL); CloseHandle(th); }
	if (cmd && cmd[0]) open_cmdline(cmd);
	while (GetMessageW(&msg, NULL, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	return 0;
}
