/* M480Tube - YouTube viewer for Windows Mobile 6.x (SCH-M480)
 * Search / subscriptions / channel pages as list or grid, light or dark theme,
 * playback in a full-screen player window. */
#include <winsock2.h>
#include "util.h"
#include "net.h"
#include "url.h"
#include "yt.h"
#include "json.h"
#include "ime.h"
#include "player.h"
#include "tubelog.h"
#include <stdio.h>
#ifdef _WIN32_WCE
#define TXT_ELLIPSIS 0
#else
#define TXT_ELLIPSIS DT_END_ELLIPSIS
#endif
#ifdef _WIN32_WCE
#include <aygshell.h>
#endif

#define APPNAME   L"M480Tube"
#define PLAYCLASS L"M480TubePlayer"
#define VERSION   "5.3"

unsigned short *thumb_decode(const unsigned char *data, int len, int tw, int th);

#define WM_APP_JOB      (WM_APP + 1)
#define WM_APP_THUMB    (WM_APP + 2)
#define WM_APP_STREAMS  (WM_APP + 3)
#define WM_APP_CONFIG   (WM_APP + 4)
#define WM_APP_PROGRESS (WM_APP + 5)
#define WM_APP_PART     (WM_APP + 6)
#define WM_APP_IME      (WM_APP + 7)
#define WM_APP_SHORTS   (WM_APP + 8)
#define WM_APP_DL       (WM_APP + 9)

#define ID_EDIT 100
#define TM_PLAYER 1
#define TM_KINETIC 2
#define TM_HOLD 3
#define TM_SBREP 9
#define TM_IME 10
#define TM_PIPTAP 11

#ifdef _WIN32_WCE
#define THREAD_FLAGS 0x00010000
#define GDIFLUSH()
#else
#define THREAD_FLAGS 0
#define GDIFLUSH() GdiFlush()
#endif

enum {
	M_Q240 = 1000, M_Q144, M_Q360, M_ORI_P, M_ORI_L, M_STATS, M_LIST, M_GRID, M_DARK,
	M_IMPORT, M_UPDATE, M_SELFTEST, M_ABOUT, M_EXIT,
	M_CLEARHIST, M_SUBMGR, M_CARD,
	M_SORT0 = 1050, M_SORT1, M_SORT2, M_SORT3, M_SORT4, M_SORT5,
	C_PLAY = 1100, C_CHANNEL, C_SUB, C_UNSUB, C_DELHIST, C_MGR_UNSUB, C_FROMSTART, C_SAVE, C_SAVEDEL, C_SAVERETRY
};

/* ---------------- theme ---------------- */
typedef struct {
	COLORREF bg, fg, sub, sep, press, bar, barbtn, bartxt, tabbg, tabsel, tabfg, stbg, stfg, ph, morebg, morefg, editbg, editfg;
} Theme;
/* colours close to the YouTube app */
static const Theme g_light = {
	RGB(255,255,255), RGB(15,15,15), RGB(96,96,96), RGB(229,229,229), RGB(229,229,229),
	RGB(255,255,255), RGB(255,0,0), RGB(15,15,15), RGB(255,255,255), RGB(15,15,15), RGB(15,15,15),
	RGB(255,255,255), RGB(96,96,96), RGB(242,242,242), RGB(255,255,255), RGB(6,95,212), RGB(242,242,242), RGB(15,15,15)
};
static const Theme g_darkt = {
	RGB(15,15,15), RGB(241,241,241), RGB(170,170,170), RGB(39,39,39), RGB(39,39,39),
	RGB(15,15,15), RGB(255,0,0), RGB(241,241,241), RGB(15,15,15), RGB(241,241,241), RGB(241,241,241),
	RGB(15,15,15), RGB(170,170,170), RGB(39,39,39), RGB(15,15,15), RGB(62,166,255), RGB(33,33,33), RGB(241,241,241)
};
static const Theme *T = &g_light;
static HBRUSH g_editbr;

/* ---------------- views ---------------- */
enum { V_SEARCH, V_SUBS, V_CHANNEL, V_HIST, V_MGR, V_SAVED };
typedef struct {
	int kind, uid;
	YtList list;
	char *query;           /* search */
	char chid[32];         /* channel */
	char *title;           /* channel name */
	int scroll;
	int busy, busy_more;
	int ctab;              /* channel page: 0 videos, 1 Shorts, 2 past live streams */
	int filt;              /* search / subscriptions: 0 all, 1 regular videos, 2 Shorts */
	int auto_more;         /* pages fetched by themselves to fill a filtered list */
	YtList hid;            /* items the filter hides right now */
	int sort;              /* 0 default, 1 newest, 2 oldest, 3 longest, 4 shortest, 5 most viewed */
	int ord_next;
	char msg[300];         /* shown when the list is empty */
} View;

static View g_vsearch, g_vsubs, g_vhist, g_vmgr, g_vsaved;
static int g_hsub;         /* history tab: 0 watch history, 1 saved videos */
static int g_mgr;          /* subscription manager open */
static void apply_sort(View *v);
static void number_items(View *v, int from);
static void sync_edit(void);
static void view_unfilter(View *v);
static void view_refilter(View *v);
static void maybe_load_more(void);
static void set_filter(View *v, int f);
static void mgr_close(void);
static void mgr_build(void);
static void mgr_open(void);
static View *g_chan[8];
static int g_nchan;
static int g_tab;          /* 0 = search, 1 = subscriptions, 2 = watch history */
static int g_next_uid = 1;

/* ---------------- state ---------------- */
static HINSTANCE g_inst;
static HWND g_hwnd, g_edit, g_play_hwnd;
static WNDPROC g_edit_proc;
static HFONT g_font, g_fontb, g_fonts;
static int g_topbar = 34, g_tabbar = 28, g_status_h = 16, g_nav_h = 40;   /* app bar, chips row, status line, bottom navigation */
static char g_status[300];

static int g_quality = 0, g_start_ori = ORI_LAND_LEFT, g_stats = 1, g_grid = 0, g_dark = 0, g_ime = 0;

static CRITICAL_SECTION g_lcs;     /* protects views and the thumbnail cache */
static HANDLE g_thumb_ev;
static volatile int g_quit;

/* list layout */
#define ROW_H 74
#define LTW 116
#define LTH 65
#define MORE_H 44

/* subscriptions */
typedef struct { char chid[32]; char *name; DWORD fetched; int feed; } Sub;
static Sub *g_subs;
static int g_nsubs;
static int g_subs_loaded_once;

/* thumbnail cache */
typedef struct { char id[16]; unsigned short *px; char st; int w, h; DWORD used; } TEnt;
#define TMAX 120
static TEnt g_tc[TMAX];
static int g_tw = LTW, g_th = LTH;

/* list back buffer */
static HBITMAP g_bb, g_bb_old;
static HDC g_bbdc;
static unsigned short *g_bbits;
static int g_bbw, g_bbh, g_bbstride;

/* touch */
static int g_down, g_dragging, g_down_y, g_down_x, g_last_y, g_down_scroll;
static int g_sbdrag;            /* holding a scroll button: 1 up, 2 down */
static DWORD g_sbt0;            /* when it was pressed */
static int g_nofire;            /* this touch stopped a fling: don't open anything */
#define SB_BS 40                /* fixed scroll buttons (bottom right): size */
#define SB_GAP 6
static DWORD g_last_t;
static int g_vel;
static int g_pressed = -1, g_pressed_ch;

/* player */
static Player *g_player;
static volatile int g_player_busy;   /* a video is open: background loading waits */
/* picture-in-picture: small always-on-top window, can be pushed off an edge to hide */
static int g_pip, g_pip_hidden;      /* hidden: 1 left edge, 2 right edge */
static int g_pip_again;              /* re-opening a stuck video that was in PiP */
static RECT g_pip_rc;                /* last visible position */
static int g_pip_down, g_pip_moved, g_pip_dx, g_pip_dy, g_pip_sx, g_pip_sy, g_pip_taps;
static int g_pip_sizing;             /* dragging the size grip (bottom left) */
static int g_pip_w;                  /* chosen width (0 = default), kept in the settings */
#define PIP_HANDLE_W 18
#define PIP_HANDLE_H 56
static volatile int g_opening;

static View *cur(void)
{
	if (g_nchan) return g_chan[g_nchan - 1];
	if (g_mgr) return &g_vmgr;
	return g_tab == 1 ? &g_vsubs : g_tab == 2 ? (g_hsub ? &g_vsaved : &g_vhist) : &g_vsearch;
}

static View *view_by_uid(int uid)
{
	int i;
	if (g_vsearch.uid == uid) return &g_vsearch;
	if (g_vsubs.uid == uid) return &g_vsubs;
	if (g_vhist.uid == uid) return &g_vhist;
	for (i = 0; i < g_nchan; i++) if (g_chan[i]->uid == uid) return g_chan[i];
	return NULL;
}

static void view_clear(View *v)
{
	yt_list_free(&v->list);
	yt_list_free(&v->hid);
	v->auto_more = 0;
	free(v->query); v->query = NULL;
	v->scroll = 0;
	v->msg[0] = 0;
}

/* ---------------- settings ---------------- */
static void settings_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[200];
	int ui = 0;
	g_grid = 0;                /* YouTube-style compact rows */
	app_path(p, L"m480tube.ini");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (fgets(line, sizeof line, f)) {
		if (!strncmp(line, "quality=", 8)) g_quality = atoi(line + 8);
		else if (!strncmp(line, "orientation=", 12)) g_start_ori = atoi(line + 12);
		else if (!strncmp(line, "stats=", 6)) g_stats = atoi(line + 6);
		else if (!strncmp(line, "grid=", 5)) g_grid = atoi(line + 5);
		else if (!strncmp(line, "ui=", 3)) ui = atoi(line + 3);
		else if (!strncmp(line, "dark=", 5)) g_dark = atoi(line + 5);
		else if (!strncmp(line, "jp=", 3)) g_ime = atoi(line + 3);
		else if (!strncmp(line, "pipw=", 5)) g_pip_w = atoi(line + 5);
	}
	fclose(f);
	if (ui < 2) g_grid = 0;    /* first run of the redesigned look: compact rows fit this screen best */
	if (g_grid < 0 || g_grid > 2) g_grid = 0;
	if (g_quality < 0 || g_quality > 2) g_quality = 0;
	if (g_start_ori < 0 || g_start_ori > 2) g_start_ori = ORI_LAND_LEFT;
}

static void settings_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	app_path(p, L"m480tube.ini");
	f = _wfopen(p, L"wb");
	if (!f) return;
	fprintf(f, "quality=%d\r\norientation=%d\r\nstats=%d\r\ngrid=%d\r\ndark=%d\r\njp=%d\r\npipw=%d\r\nui=2\r\n", g_quality, g_start_ori, g_stats, g_grid, g_dark, g_ime, g_pip_w);
	fclose(f);
}

/* ---------------- subscriptions storage ---------------- */
static void subs_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480tube_subs.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	for (i = 0; i < g_nsubs; i++) fprintf(f, "%s\t%s\t%d\r\n", g_subs[i].chid, g_subs[i].name ? g_subs[i].name : "", g_subs[i].feed);
	fclose(f);
}

static int sub_index(const char *chid)
{
	int i;
	for (i = 0; i < g_nsubs; i++) if (!strcmp(g_subs[i].chid, chid)) return i;
	return -1;
}

static int sub_add(const char *chid, const char *name)
{
	if (!chid || strncmp(chid, "UC", 2) || strlen(chid) >= 32 || sub_index(chid) >= 0) return 0;
	g_subs = (Sub *)realloc(g_subs, (g_nsubs + 1) * sizeof(Sub));
	memset(&g_subs[g_nsubs], 0, sizeof(Sub));
	strcpy(g_subs[g_nsubs].chid, chid);
	g_subs[g_nsubs].name = xstrdup(name ? name : chid);
	g_subs[g_nsubs].feed = 1;
	g_nsubs++;
	return 1;
}

static void sub_remove(const char *chid)
{
	int i = sub_index(chid);
	if (i < 0) return;
	free(g_subs[i].name);
	memmove(&g_subs[i], &g_subs[i + 1], (g_nsubs - i - 1) * sizeof(Sub));
	g_nsubs--;
}

static void subs_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[400];
	app_path(p, L"m480tube_subs.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (fgets(line, sizeof line, f)) {
		char *tab = strchr(line, '\t'), *e, *t2;
		int feed = 1;
		if (!tab) continue;
		*tab = 0;
		e = tab + 1 + strlen(tab + 1);
		while (e > tab + 1 && (e[-1] == '\r' || e[-1] == '\n')) *--e = 0;
		t2 = strchr(tab + 1, '\t');   /* third column: in the feed (1) or not (0) */
		if (t2) { *t2 = 0; feed = atoi(t2 + 1) != 0; }
		if (sub_add(line, tab + 1)) g_subs[g_nsubs - 1].feed = feed;
	}
	fclose(f);
}

/* Reads a subscription export and subscribes to every channel id in it.
   Accepts Google Takeout CSV (any column order / name / language), UTF-8 or UTF-16.
   returns channels newly added, -1 if unreadable; *found = channel ids seen */
static int is_idch(int ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-' || ch == '_'; }

static int subs_import_file(const WCHAR *path, int *found)
{
	FILE *f = _wfopen(path, L"rb");
	long n;
	char *d, *text, *p;
	int added = 0;
	if (!f) return -1;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	if (n <= 0 || n > 2 * 1024 * 1024) { fclose(f); return -1; }
	d = (char *)malloc(n + 2);
	if (!d) { fclose(f); return -1; }
	n = (long)fread(d, 1, n, f);
	fclose(f);
	d[n] = d[n + 1] = 0;
	if (n >= 2 && (unsigned char)d[0] == 0xFF && (unsigned char)d[1] == 0xFE) {
		text = w_to_utf8((const WCHAR *)(d + 2), (n - 2) / 2);   /* UTF-16 LE */
		free(d);
		if (!text) return -1;
	} else text = d;
	p = text;
	while (*p) {
		char *e = p, *q;
		while (*e && *e != '\n') e++;
		/* channel id: UC + 22 id chars, not part of a longer word */
		for (q = p; q + 24 <= e; q++) {
			int k;
			if (q[0] != 'U' || q[1] != 'C' || (q > p && is_idch((unsigned char)q[-1]))) continue;
			for (k = 2; k < 24 && is_idch((unsigned char)q[k]); k++) {}
			if (k == 24 && (q + 24 == e || !is_idch((unsigned char)q[24]))) break;
		}
		if (q + 24 <= e) {
			char id[32], title[300];
			memcpy(id, q, 24);
			id[24] = 0;
			title[0] = 0;
			/* CSV: the title is the last column (quote aware) */
			{
				const char *a = p, *last = p, *lastend = e;
				int inq = 0;
				for (; a < e; a++) {
					if (*a == '"') inq = !inq;
					else if (*a == ',' && !inq) last = a + 1;
				}
				a = last;
				lastend = e;
				while (lastend > a && (lastend[-1] == '\r' || lastend[-1] == ' ')) lastend--;
				while (a < lastend && *a == ' ') a++;
				if (a < lastend && *a == '"' && lastend[-1] == '"' && lastend - a >= 2) { a++; lastend--; }
				if (last != p && lastend - a > 0 && lastend - a < (int)sizeof title) {
					int k, bad = 0;
					for (k = 0; k + 4 <= lastend - a; k++) if (!strncmp(a + k, "http", 4)) bad = 1;
					if (lastend - a == 24 && !strncmp(a, id, 24)) bad = 1;
					if (!bad) {
						/* "" inside quotes = one quote */
						int o = 0;
						for (k = 0; a + k < lastend && o < (int)sizeof title - 1; k++) {
							if (a[k] == '"' && a + k + 1 < lastend && a[k + 1] == '"') k++;
							title[o++] = a[k];
						}
						title[o] = 0;
					}
				}
			}
			(*found)++;
			/* imported channels start outside the feed: pick them in the manager */
			if (sub_add(id, title[0] ? title : id)) { g_subs[g_nsubs - 1].feed = 0; added++; }
		}
		p = *e ? e + 1 : e;
	}
	free(text);
	return added;
}

/* ---------------- watch history ---------------- */
#define HIST_MAX 200
static void hist_field(FILE *f, const char *s)
{
	/* tabs / newlines would break the line format */
	for (; s && *s; s++) fputc((*s == '\t' || *s == '\r' || *s == '\n') ? ' ' : *s, f);
	fputc('\t', f);
}

/* ---------------- continue watching: where each video was left ---------------- */
#define RESUME_MAX 300
typedef struct { char id[16]; long pos, dur; } Resume;   /* ms; index 0 = most recent */
static Resume g_resume[RESUME_MAX];
static int g_nresume;

static void resume_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480tube_resume.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	for (i = 0; i < g_nresume; i++) fprintf(f, "%s\t%ld\t%ld\r\n", g_resume[i].id, g_resume[i].pos, g_resume[i].dur);
	fclose(f);
}

static void resume_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[128];
	app_path(p, L"m480tube_resume.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (g_nresume < RESUME_MAX && fgets(line, sizeof line, f)) {
		char id[16];
		long pos = 0, dur = 0;
		if (sscanf(line, "%15[^\t]\t%ld\t%ld", id, &pos, &dur) >= 2 && pos > 0) {
			strcpy(g_resume[g_nresume].id, id);
			g_resume[g_nresume].pos = pos;
			g_resume[g_nresume].dur = dur;
			g_nresume++;
		}
	}
	fclose(f);
}

static int resume_find(const char *id)
{
	int i;
	if (!id || !id[0]) return -1;
	for (i = 0; i < g_nresume; i++) if (!strcmp(g_resume[i].id, id)) return i;
	return -1;
}

static void resume_forget(const char *id)
{
	int i = resume_find(id);
	if (i < 0) return;
	memmove(&g_resume[i], &g_resume[i + 1], (g_nresume - i - 1) * sizeof(Resume));
	g_nresume--;
}

/* remember pos for id; finished or barely started videos are forgotten */
static void resume_set(const char *id, long pos, long dur)
{
	int i;
	if (!id || !id[0]) return;
	if (pos < 10000 || (dur > 0 && pos > dur - 15000)) { resume_forget(id); return; }
	i = resume_find(id);
	if (i < 0) i = g_nresume < RESUME_MAX ? g_nresume++ : RESUME_MAX - 1;
	memmove(&g_resume[1], &g_resume[0], i * sizeof(Resume));
	strcpy(g_resume[0].id, id);
	g_resume[0].pos = pos;
	g_resume[0].dur = dur;
}

/* 0..1000 watched, -1 none (red bar on thumbnails) */
static int resume_permille(const YtItem *it)
{
	int i = resume_find(it->id);
	if (i < 0 || g_resume[i].dur <= 0) return -1;
	return (int)((double)g_resume[i].pos * 1000 / g_resume[i].dur);
}

static void fill(HDC dc, int l, int t, int r, int b, COLORREF c);
static void draw_progress(HDC dc, const YtItem *it, int x, int y, int w, int h)
{
	int pm = resume_permille(it);
	if (pm < 0) return;
	if (pm > 1000) pm = 1000;
	fill(dc, x, y + h - 3, x + w, y + h, RGB(90, 90, 90));
	fill(dc, x, y + h - 3, x + w * pm / 1000, y + h, RGB(230, 33, 23));
}

static void hist_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480tube_history.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	for (i = 0; i < g_vhist.list.n; i++) {
		YtItem *it = &g_vhist.list.items[i];
		hist_field(f, it->id);
		hist_field(f, it->chid);
		hist_field(f, it->title);
		hist_field(f, it->channel);
		hist_field(f, it->length);
		hist_field(f, it->meta);
		fputs("\r\n", f);
	}
	fclose(f);
}

static void hist_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[1200];
	app_path(p, L"m480tube_history.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (fgets(line, sizeof line, f) && g_vhist.list.n < HIST_MAX) {
		char *fld[6], *s = line;
		int n = 0;
		YtItem *it;
		while (n < 6) {
			char *t = strchr(s, '\t');
			if (!t) break;
			*t = 0;
			fld[n++] = s;
			s = t + 1;
		}
		if (n < 3 || !fld[0][0] || strlen(fld[0]) > 15) continue;
		g_vhist.list.items = (YtItem *)realloc(g_vhist.list.items, (g_vhist.list.n + 1) * sizeof(YtItem));
		it = &g_vhist.list.items[g_vhist.list.n++];
		memset(it, 0, sizeof *it);
		strcpy(it->id, fld[0]);
		strncpy(it->chid, fld[1], sizeof it->chid - 1);
		it->title = xstrdup(fld[2]);
		if (n > 3 && fld[3][0]) it->channel = xstrdup(fld[3]);
		if (n > 4 && fld[4][0]) it->length = xstrdup(fld[4]);
		if (n > 5 && fld[5][0]) it->meta = xstrdup(fld[5]);
	}
	fclose(f);
	number_items(&g_vhist, 0);
}

/* put a watched video at the top of the history (copy of the list item) */
static void hist_add(const YtItem *src)
{
	YtList *l = &g_vhist.list;
	YtItem it;
	int i;
	memset(&it, 0, sizeof it);
	strcpy(it.id, src->id);
	strcpy(it.chid, src->chid);
	it.title = xstrdup(src->title);
	it.channel = xstrdup(src->channel);
	it.length = xstrdup(src->length);
	it.meta = xstrdup(src->meta);
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < l->n; i++) {
		if (!strcmp(l->items[i].id, it.id)) {
			free(l->items[i].title); free(l->items[i].channel); free(l->items[i].length); free(l->items[i].meta);
			memmove(&l->items[i], &l->items[i + 1], (l->n - i - 1) * sizeof(YtItem));
			l->n--;
			break;
		}
	}
	if (l->n >= HIST_MAX) {
		YtItem *o = &l->items[l->n - 1];
		free(o->title); free(o->channel); free(o->length); free(o->meta);
		l->n--;
	}
	l->items = (YtItem *)realloc(l->items, (l->n + 1) * sizeof(YtItem));
	memmove(&l->items[1], &l->items[0], l->n * sizeof(YtItem));
	l->items[0] = it;
	l->n++;
	{
		/* newest watch first in the default order */
		int k, mn = 0;
		for (k = 1; k < l->n; k++) if (l->items[k].ord < mn) mn = l->items[k].ord;
		l->items[0].ord = mn - 1;
	}
	if (g_vhist.sort) apply_sort(&g_vhist);
	LeaveCriticalSection(&g_lcs);
	hist_save();
}

static void hist_remove(int idx)
{
	YtList *l = &g_vhist.list;
	EnterCriticalSection(&g_lcs);
	if (idx >= 0 && idx < l->n) {
		free(l->items[idx].title); free(l->items[idx].channel); free(l->items[idx].length); free(l->items[idx].meta);
		memmove(&l->items[idx], &l->items[idx + 1], (l->n - idx - 1) * sizeof(YtItem));
		l->n--;
	}
	LeaveCriticalSection(&g_lcs);
	hist_save();
}

/* ---------------- helpers ---------------- */
typedef BOOL (WINAPI *PSipShowIM)(DWORD);
typedef struct { DWORD cbSize, fdwFlags; RECT rcVisibleDesktop, rcSipRect; DWORD dwImDataSize; void *pvImData; } M_SIPINFO;
typedef BOOL (WINAPI *PSipGetInfo)(M_SIPINFO *);

static void sip_show(int on)
{
#ifdef _WIN32_WCE
	static PSipShowIM f;
	if (!f) { HMODULE h = LoadLibraryW(L"coredll.dll"); if (h) f = (PSipShowIM)GetProcAddressW(h, L"SipShowIM"); }
	if (f) f(on ? 1 : 0);
#else
	(void)on;
#endif
}

static void fit_window(void)
{
#ifdef _WIN32_WCE
	RECT r;
	static PSipGetInfo f;
	M_SIPINFO si;
	if (!f) { HMODULE h = LoadLibraryW(L"coredll.dll"); if (h) f = (PSipGetInfo)GetProcAddressW(h, L"SipGetInfo"); }
	memset(&si, 0, sizeof si);
	si.cbSize = sizeof si;
	SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);
	if (f && f(&si) && (si.fdwFlags & 1) && si.rcSipRect.top > r.top + 40 && si.rcSipRect.top < r.bottom)
		r.bottom = si.rcSipRect.top;
	MoveWindow(g_hwnd, r.left, r.top, r.right - r.left, r.bottom - r.top, TRUE);
	/* no floating keyboard button over the bottom navigation: the keyboard still opens by
	   itself when the search box is used (and the phone has real keys) */
	SHFullScreen(g_hwnd, SHFS_HIDESIPBUTTON);
#endif
}

static void status_set(const char *s)
{
	RECT r;
	strncpy(g_status, s, sizeof g_status - 1);
	g_status[sizeof g_status - 1] = 0;
	GetClientRect(g_hwnd, &r);
	r.bottom -= g_nav_h;
	r.top = r.bottom - g_status_h;
	InvalidateRect(g_hwnd, &r, FALSE);
}

static void text_u8(HDC dc, const char *s, RECT *r, UINT fmt)
{
	WCHAR *w;
	if (!s) return;
	w = utf8_to_w(s, -1, NULL);
	if (!w) return;
	glyph_fix(w);
	DrawTextW(dc, w, -1, r, fmt | DT_NOPREFIX);
	free(w);
}

static void fill(HDC dc, int l, int t, int r, int b, COLORREF c)
{
	RECT rc;
	HBRUSH br = CreateSolidBrush(c);
	SetRect(&rc, l, t, r, b);
	FillRect(dc, &rc, br);
	DeleteObject(br);
}

static void msgbox_u8(const char *s, UINT flags)
{
	WCHAR *w = utf8_to_w(s, -1, NULL);
	MessageBoxW(g_hwnd, w ? w : L"?", APPNAME, flags);
	free(w);
}

/* ---------------- geometry ---------------- */
static View *cur(void);
static void ime_clear(void);
static void ime_restore(WCHAR *w);
static void ime_paint(HDC dc, int w);
static int has_subrow(View *v) { return v->kind == V_CHANNEL || v->kind == V_SEARCH || v->kind == V_SUBS || v->kind == V_HIST || v->kind == V_SAVED; }
static int content_top(void) { return g_topbar + (has_subrow(cur()) ? g_tabbar : 0); }
/* second tab row: channel [동영상][쇼츠][지난 라이브], search / subscriptions [전체][일반][쇼츠]; [정렬] on the right */
static void sub_rects(int w, RECT r3[3], RECT *sortr)
{
	int y0 = g_topbar, y1 = y0 + g_tabbar;
	if (cur()->kind == V_HIST || cur()->kind == V_SAVED) {
		SetRect(&r3[0], 0, y0, 80, y1);
		SetRect(&r3[1], 80, y0, 176, y1);
		SetRectEmpty(&r3[2]);
	} else if (cur()->kind == V_CHANNEL) {
		SetRect(&r3[0], 0, y0, 62, y1);
		SetRect(&r3[1], 62, y0, 112, y1);
		SetRect(&r3[2], 112, y0, 198, y1);
	} else {
		SetRect(&r3[0], 0, y0, 52, y1);
		SetRect(&r3[1], 52, y0, 104, y1);
		SetRect(&r3[2], 104, y0, 156, y1);
	}
	SetRect(sortr, w - 56, y0, w, y1);
}

/* view switch (list / grid / big cards), left of [정렬]; hidden if the chips need the room */
static void lay_rect(int w, RECT *lr)
{
	RECT r3[3], sr;
	int right = 0, k;
	sub_rects(w, r3, &sr);
	for (k = 0; k < 3; k++) if (!IsRectEmpty(&r3[k]) && r3[k].right > right) right = r3[k].right;
	SetRect(lr, sr.left - 36, sr.top, sr.left - 2, sr.bottom);
	if (lr->left < right + 2) SetRectEmpty(lr);
}

/* little picture of the current layout */
static void icon_layout(HDC dc, const RECT *r, COLORREF c)
{
	int cx = (r->left + r->right) / 2, cy = (r->top + r->bottom) / 2, k;
	if (g_grid == 1) {                      /* 2x2 squares */
		fill(dc, cx - 7, cy - 6, cx - 1, cy - 1, c); fill(dc, cx + 1, cy - 6, cx + 7, cy - 1, c);
		fill(dc, cx - 7, cy + 1, cx - 1, cy + 6, c); fill(dc, cx + 1, cy + 1, cx + 7, cy + 6, c);
	} else if (g_grid == 2) {               /* one big picture + a text line */
		fill(dc, cx - 7, cy - 6, cx + 7, cy + 2, c);
		fill(dc, cx - 7, cy + 4, cx + 4, cy + 6, c);
	} else {                                /* rows: small picture + lines */
		for (k = 0; k < 3; k++) { fill(dc, cx - 7, cy - 6 + k * 5, cx - 3, cy - 3 + k * 5, c); fill(dc, cx - 1, cy - 5 + k * 5, cx + 7, cy - 4 + k * 5, c); }
	}
}
static int client_w(void) { RECT r; GetClientRect(g_hwnd, &r); return r.right; }
static int list_height(void)
{
	RECT r;
	GetClientRect(g_hwnd, &r);
	return r.bottom - content_top() - g_status_h - g_nav_h;
}

/* grid cell geometry for width w */
static int grid_cols(void) { return g_grid == 2 ? 1 : 2; }
static int g_lh_b = 15, g_lh_s = 14;   /* line heights of the bold / small fonts */
#define CARD_TXT (7 + 2 * g_lh_b + 2 + g_lh_s + 8)   /* card: text area under the picture */
static void grid_geom(int w, int *cw, int *tw, int *th, int *ch)
{
	if (g_grid == 2) {
		*cw = w;
		*tw = w;
		*th = w * 9 / 16;
		*ch = *th + CARD_TXT;
		return;
	}
	*cw = (w - 4) / 2;
	*tw = *cw - 6;
	*th = *tw * 9 / 16;
	*ch = *th + 4 + 3 + 2 * g_lh_b + g_lh_s + 6;
}

static int has_more_row(View *v) { return v->kind != V_MGR && (v->list.cont || v->busy_more); }

/* ---------------- sorting ---------------- */
/* "1.2만", "3,456", "1.5M" ... -> number; *pp is advanced past it */
static double parse_num(const char **pp)
{
	const char *p = *pp;
	double v = 0, frac = 0, scale = 1;
	int seen = 0, dot = 0;
	while (*p) {
		if (*p >= '0' && *p <= '9') { if (dot) { scale /= 10; frac += (*p - '0') * scale; } else v = v * 10 + (*p - '0'); seen = 1; }
		else if (*p == '.' && !dot) dot = 1;
		else if (*p != ',') break;
		p++;
	}
	if (!seen) return -1;
	v += frac;
	while (*p == ' ') p++;
	if (!strncmp(p, "\xEC\xB2\x9C", 3)) { v *= 1e3; p += 3; }        /* 천 */
	else if (!strncmp(p, "\xEB\xA7\x8C", 3)) { v *= 1e4; p += 3; }   /* 만 */
	else if (!strncmp(p, "\xEC\x96\xB5", 3)) { v *= 1e8; p += 3; }   /* 억 */
	else if (*p == 'K' || *p == 'k') { v *= 1e3; p++; }
	else if (*p == 'M') { v *= 1e6; p++; }
	else if (*p == 'B') { v *= 1e9; p++; }
	*pp = p;
	return v;
}

static double views_of(const YtItem *it)
{
	const char *m = it->meta, *p;
	if (!m) return -1;
	p = strstr(m, "\xEC\xA1\xB0\xED\x9A\x8C\xEC\x88\x98");          /* 조회수 */
	if (p) { p += 9; while (*p == ' ') p++; return parse_num(&p); }
	p = strstr(m, "view");
	if (p) {
		/* number just before "views" */
		const char *q = p;
		while (q > m && q[-1] == ' ') q--;
		while (q > m && (strchr("0123456789.,KMBk", q[-1]))) q--;
		return parse_num(&q);
	}
	return -1;
}

static long length_of(const YtItem *it)
{
	const char *p = it->length;
	long t = 0;
	int parts = 0;
	if (!p || !(*p >= '0' && *p <= '9')) return -1;
	while (*p) {
		if (*p >= '0' && *p <= '9') { long n = 0; while (*p >= '0' && *p <= '9') n = n * 10 + (*p++ - '0'); t = t * 60 + n; parts++; }
		else if (*p == ':') p++;
		else break;
	}
	return parts ? t : -1;
}

/* bigger = newer. exact publish time when known, else "3일 전" / "2 weeks ago" */
static double newness_of(const YtItem *it)
{
	static const struct { const char *u; long s; } units[] = {
		{ "\xEC\xB4\x88", 1 }, { "\xEB\xB6\x84", 60 }, { "\xEC\x8B\x9C\xEA\xB0\x84", 3600 },
		{ "\xEC\x9D\xBC", 86400 }, { "\xEC\xA3\xBC", 604800 }, { "\xEA\xB0\x9C\xEC\x9B\x94", 2592000 },
		{ "\xEB\x85\x84", 31536000 }, { "second", 1 }, { "minute", 60 }, { "hour", 3600 }, { "day", 86400 },
		{ "week", 604800 }, { "month", 2592000 }, { "year", 31536000 }
	};
	const char *p;
	if (it->pub > 0) return (double)it->pub;
	for (p = it->meta; p && *p; p++) {
		if (*p >= '0' && *p <= '9' && (p == it->meta || !(p[-1] >= '0' && p[-1] <= '9') )) {
			const char *q = p;
			double n = parse_num(&q);
			unsigned i;
			while (*q == ' ') q++;
			for (i = 0; i < sizeof units / sizeof units[0]; i++)
				if (!strncmp(q, units[i].u, strlen(units[i].u)) && n >= 0)
					return 4e9 - n * units[i].s;   /* relative: newer = larger */
		}
	}
	return -1;
}

static View *g_sortv;
static int cmp_sort(const void *a, const void *b)
{
	const YtItem *x = (const YtItem *)a, *y = (const YtItem *)b;
	double kx, ky;
	switch (g_sortv->sort) {
	case 1: case 2: kx = newness_of(x); ky = newness_of(y); break;
	case 3: case 4: kx = (double)length_of(x); ky = (double)length_of(y); break;
	case 5: kx = views_of(x); ky = views_of(y); break;
	default:
		if (g_sortv->kind == V_SUBS) { kx = (double)x->pub; ky = (double)y->pub; break; }
		return x->ord - y->ord;
	}
	/* unknown values always go last */
	if (kx < 0 && ky < 0) return x->ord - y->ord;
	if (kx < 0) return 1;
	if (ky < 0) return -1;
	if (kx == ky) return x->ord - y->ord;
	if (g_sortv->sort == 2 || g_sortv->sort == 4) return kx < ky ? -1 : 1;
	return kx > ky ? -1 : 1;
}

/* call with g_lcs held */
static void apply_sort(View *v)
{
	if (v->kind == V_MGR || v->list.n < 2) return;
	g_sortv = v;
	qsort(v->list.items, v->list.n, sizeof(YtItem), cmp_sort);
}

/* numbers new items in arrival order (call with g_lcs held) */
static void number_items(View *v, int from)
{
	int i;
	for (i = from; i < v->list.n; i++) v->list.items[i].ord = v->ord_next++;
}

/* ---------------- regular / Shorts filter ---------------- */
static int filt_ok(View *v, const YtItem *it)
{
	if (!v->filt) return 1;
	return v->filt == 2 ? it->shorts == 2 : it->shorts != 2;   /* not yet known counts as regular */
}

/* hidden items back into the list, in order (call with g_lcs held) */
static void view_unfilter(View *v)
{
	int i, s;
	if (!v->hid.n) return;
	v->list.items = (YtItem *)realloc(v->list.items, (v->list.n + v->hid.n + 1) * sizeof(YtItem));
	for (i = 0; i < v->hid.n; i++) v->list.items[v->list.n++] = v->hid.items[i];
	v->hid.n = 0;
	s = v->sort;
	v->sort = 0;
	apply_sort(v);       /* default order (subscriptions: newest first) */
	v->sort = s;
	if (s) apply_sort(v);
}

/* move what the filter hides out of the list (call with g_lcs held) */
static void view_refilter(View *v)
{
	int i, k = 0;
	if (!v->filt) return;
	for (i = 0; i < v->list.n; i++) {
		YtItem *it = &v->list.items[i];
		if (filt_ok(v, it)) { if (k != i) v->list.items[k] = *it; k++; continue; }
		v->hid.items = (YtItem *)realloc(v->hid.items, (v->hid.n + 1) * sizeof(YtItem));
		v->hid.items[v->hid.n++] = *it;
	}
	v->list.n = k;
}

static const char *sort_name(int s)
{
	static const char *n[] = { "기본순", "최신순", "오래된순", "길이 긴순", "길이 짧은순", "조회수 많은순" };
	return (s >= 0 && s < 6) ? n[s] : n[0];
}

#define MGR_H 40
static int content_height(View *v)
{
	int n = v->list.n, h;
	if (v->kind == V_MGR) return n * MGR_H;
	if (g_grid) {
		int cw, tw, th, ch, cols = grid_cols();
		grid_geom(client_w(), &cw, &tw, &th, &ch);
		h = ((n + cols - 1) / cols) * ch;
	} else h = n * ROW_H;
	if (has_more_row(v)) h += g_grid ? MORE_H : ROW_H;
	return h;
}

static void clamp_scroll(void)
{
	View *v = cur();
	int maxs = content_height(v) - list_height();
	if (maxs < 0) maxs = 0;
	if (v->scroll > maxs) v->scroll = maxs;
	if (v->scroll < 0) v->scroll = 0;
}

static void list_invalidate(void)
{
	RECT r;
	GetClientRect(g_hwnd, &r);
	r.top = content_top();
	r.bottom -= g_status_h + g_nav_h;
	InvalidateRect(g_hwnd, &r, FALSE);
}

/* item under a point (client coords). returns index, n for the "more" row, -1 none.
   *on_channel = 1 if the tap was on the uploader's name */
static int item_at(int x, int y, int *on_channel)
{
	View *v = cur();
	int ly = y - content_top() + v->scroll, n = v->list.n, idx;
	*on_channel = 0;
	if (y < content_top() || y >= content_top() + list_height() || ly < 0) return -1;
	if (v->kind == V_MGR) { idx = ly / MGR_H; return idx < n ? idx : -1; }
	if (g_grid) {
		int cw, tw, th, ch, row, col, iy, cols = grid_cols();
		grid_geom(client_w(), &cw, &tw, &th, &ch);
		row = ly / ch;
		if (row * cols >= n) return has_more_row(v) && ly < ((n + cols - 1) / cols) * ch + MORE_H ? n : -1;
		col = cols == 2 && x >= 2 + cw ? 1 : 0;
		idx = row * cols + col;
		if (idx >= n) return -1;
		iy = ly - row * ch;
		if (cols == 1) {
			/* card: the round channel badge or the "channel · views" line */
			if (v->kind != V_CHANNEL && iy >= th + 6 && (x < 42 || iy >= th + 7 + 2 * g_lh_b)) *on_channel = 1;
		} else if (iy >= th + 7 + 2 * g_lh_b && iy < th + 7 + 2 * g_lh_b + g_lh_s + 2) *on_channel = 1;
		return idx;
	}
	idx = ly / ROW_H;
	if (idx < n) {
		int iy = ly - idx * ROW_H;
		if (x > LTW + 10 && iy >= 4 + 2 * g_lh_b) *on_channel = 1;
		return idx;
	}
	if (idx == n && has_more_row(v)) return n;
	return -1;
}

/* ---------------- thumbnail cache ---------------- */
static unsigned short *tc_get(const char *id)
{
	int i, victim = -1;
	DWORD now = GetTickCount(), oldest = 0;
	for (i = 0; i < TMAX; i++) {
		if (g_tc[i].st && !strcmp(g_tc[i].id, id)) {
			g_tc[i].used = now;
			return (g_tc[i].st == 2 && g_tc[i].w == g_tw && g_tc[i].h == g_th) ? g_tc[i].px : NULL;
		}
	}
	for (i = 0; i < (g_grid == 2 ? 24 : TMAX); i++) {   /* cards: big pictures, keep fewer */
		if (!g_tc[i].st) { victim = i; break; }
		if (g_tc[i].st != 1 && (victim < 0 || now - g_tc[i].used > oldest)) { victim = i; oldest = now - g_tc[i].used; }
	}
	if (victim < 0) return NULL;
	free(g_tc[victim].px);
	memset(&g_tc[victim], 0, sizeof g_tc[victim]);
	strcpy(g_tc[victim].id, id);
	g_tc[victim].st = 3;          /* 3 = wanted */
	g_tc[victim].used = now;
	SetEvent(g_thumb_ev);
	return NULL;
}

static void tc_clear(void)
{
	int i;
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < TMAX; i++) {
		if (g_tc[i].st == 1) { g_tc[i].st = 5; continue; } /* loading: drop when done */
		free(g_tc[i].px);
		memset(&g_tc[i], 0, sizeof g_tc[i]);
	}
	LeaveCriticalSection(&g_lcs);
}

static void set_thumb_size(void)
{
	if (g_grid) {
		int cw, tw, th, ch;
		grid_geom(client_w() > 0 ? client_w() : 240, &cw, &tw, &th, &ch);
		g_tw = tw; g_th = th;
	} else { g_tw = LTW; g_th = LTH; }
	tc_clear();
}

static DWORD WINAPI thumb_thread(LPVOID arg)
{
	(void)arg;
	while (!g_quit) {
		char id[16];
		int i, k = -1, tw, th;
		DWORD newest = 0;
		if (g_player_busy && !g_pip) { Sleep(300); continue; }   /* a video is playing: leave it the network */
		EnterCriticalSection(&g_lcs);
		/* most recently wanted first (= what is on screen now) */
		for (i = 0; i < TMAX; i++)
			if (g_tc[i].st == 3 && (k < 0 || g_tc[i].used > newest)) { k = i; newest = g_tc[i].used; }
		if (k >= 0) {
			strcpy(id, g_tc[k].id);
			g_tc[k].st = 1;
			/* more waiting: wake the other loader too */
			for (i = 0; i < TMAX; i++) if (g_tc[i].st == 3) { SetEvent(g_thumb_ev); break; }
		}
		tw = g_tw; th = g_th;
		LeaveCriticalSection(&g_lcs);
		if (k < 0) { WaitForSingleObject(g_thumb_ev, 2000); continue; }
		{
			char url[120];
			HttpResp r;
			NetCtl ctl;
			unsigned short *px = NULL;
			memset(&ctl, 0, sizeof ctl);
			/* list rows only need 96x54: the 120x90 'default' image is ~4x smaller to fetch and decode */
			_snprintf(url, sizeof url, "https://i.ytimg.com/vi/%s/%s", id, tw <= 120 ? "default.jpg" : "mqdefault.jpg");
			if (http_request(url, "GET", NULL, 0, NULL, NULL, &r, &ctl, 300000) && r.status == 200 && r.body.len > 0)
				px = thumb_decode((const unsigned char *)r.body.p, r.body.len, tw, th);
			http_resp_free(&r);
			EnterCriticalSection(&g_lcs);
			if (g_tc[k].st == 1 && !strcmp(g_tc[k].id, id) && tw == g_tw && th == g_th) {
				g_tc[k].px = px;
				g_tc[k].w = tw;
				g_tc[k].h = th;
				g_tc[k].st = px ? 2 : 4;
				px = NULL;
			} else if (!strcmp(g_tc[k].id, id) && (g_tc[k].st == 5 || g_tc[k].st == 1)) {
				memset(&g_tc[k], 0, sizeof g_tc[k]);
			}
			LeaveCriticalSection(&g_lcs);
			free(px);
			PostMessageW(g_hwnd, WM_APP_THUMB, 0, 0);
		}
	}
	return 0;
}

/* ---------------- background jobs ---------------- */
enum { J_SEARCH, J_CHANNEL, J_SUBS };
typedef struct {
	int type, uid, more, tab;
	char *query, *cont, *chid;
	char *name;
	int ok;
	YtList res;
	NetCtl ctl;
	Sub *subs;
	int nsubs;
	char err[300];
} Job;

static int cmp_pub(const void *a, const void *b)
{
	const YtItem *x = (const YtItem *)a, *y = (const YtItem *)b;
	return x->pub < y->pub ? 1 : x->pub > y->pub ? -1 : 0;
}

/* one channel's newest uploads, handed to the UI thread as soon as it arrives */
typedef struct { int uid; char chid[32]; YtList items; } FeedPart;

typedef struct { Job *j; volatile LONG next, done, fails, fallbacks; } FeedRun;

#define FEED_WORKERS 2
#define FEED_FALLBACK_MAX 8   /* channel-page fallbacks per refresh (YouTube flags bursts as bots) */
static DWORD WINAPI feed_worker(LPVOID arg)
{
	FeedRun *fr = (FeedRun *)arg;
	Job *j = fr->j;
	NetCtl ctl;
	memset(&ctl, 0, sizeof ctl);
	for (;;) {
		int i = (int)InterlockedIncrement((LONG *)&fr->next) - 1, k;
		FeedPart *part;
		char *nm = NULL;
		if (i >= j->nsubs || g_quit) break;
		part = (FeedPart *)calloc(1, sizeof(FeedPart));
		part->uid = j->uid;
		strcpy(part->chid, j->subs[i].chid);
		if (i >= FEED_WORKERS) Sleep(250);   /* spread requests: bursts trigger YouTube's bot check */
		/* a video is playing: leave the network and the CPU to it */
		while (g_player_busy && !g_quit) Sleep(300);
		if (!yt_rss(j->subs[i].chid, &part->items, &nm, &ctl)) {
			/* feed unavailable: fall back to the channel page (a few times only) */
			yt_list_free(&part->items);
			memset(&part->items, 0, sizeof part->items);
			if (InterlockedIncrement((LONG *)&fr->fallbacks) > FEED_FALLBACK_MAX ||
			    !yt_channel(j->subs[i].chid, NULL, 0, &part->items, &nm, &ctl)) InterlockedIncrement((LONG *)&fr->fails);
		}
		for (k = 0; k < part->items.n; k++) {
			YtItem *it = &part->items.items[k];
			if (!it->chid[0]) strncpy(it->chid, j->subs[i].chid, sizeof it->chid - 1);
			if (!it->channel) it->channel = xstrdup(nm ? nm : (j->subs[i].name ? j->subs[i].name : ""));
		}
		free(nm);
		PostMessageW(g_hwnd, WM_APP_PART, 0, (LPARAM)part);
		PostMessageW(g_hwnd, WM_APP_PROGRESS, (WPARAM)InterlockedIncrement((LONG *)&fr->done), j->nsubs);
	}
	return 0;
}

static DWORD WINAPI job_thread(LPVOID arg)
{
	Job *j = (Job *)arg;
	if (j->type == J_SEARCH) j->ok = yt_search(j->query, j->cont, &j->res, &j->ctl);
	else if (j->type == J_CHANNEL) j->ok = yt_channel(j->chid, j->cont, j->tab, &j->res, &j->name, &j->ctl);
	else {
		/* subscriptions: several channels at once (each keeps its own connection) */
		FeedRun fr;
		HANDLE th[FEED_WORKERS];
		int i, n = 0;
		memset(&fr, 0, sizeof fr);
		fr.j = j;
		for (i = 0; i < FEED_WORKERS && i < j->nsubs; i++) {
			th[n] = CreateThread(NULL, 0x20000, feed_worker, &fr, THREAD_FLAGS, NULL);
			if (th[n]) n++;
		}
		if (!n) feed_worker(&fr);
		for (i = 0; i < n; i++) { WaitForSingleObject(th[i], INFINITE); CloseHandle(th[i]); }
		j->ok = 1;
		if (fr.fails) _snprintf(j->err, sizeof j->err, "채널 %d개를 불러오지 못했습니다", (int)fr.fails);
	}
	PostMessageW(g_hwnd, WM_APP_JOB, 0, (LPARAM)j);
	return 0;
}

static int job_start(Job *j)
{
	HANDLE th = CreateThread(NULL, 0x20000, job_thread, j, THREAD_FLAGS, NULL);
	if (!th) return 0;
	CloseHandle(th);
	return 1;
}

static void job_free(Job *j)
{
	int i;
	yt_list_free(&j->res);
	for (i = 0; i < j->nsubs; i++) free(j->subs[i].name);
	free(j->subs);
	free(j->query); free(j->cont); free(j->chid); free(j->name);
	free(j);
}

static void start_search(const char *q, int more)
{
	View *v = &g_vsearch;
	Job *j;
	if (v->busy || v->busy_more) return;
	if (!more) {
		EnterCriticalSection(&g_lcs);
		view_clear(v);
		v->uid = g_next_uid++;
		v->query = xstrdup(q);
		LeaveCriticalSection(&g_lcs);
	} else if (!v->list.cont) return;
	j = (Job *)calloc(1, sizeof(Job));
	j->type = J_SEARCH;
	j->uid = v->uid;
	j->more = more;
	j->query = xstrdup(v->query);
	j->cont = more ? xstrdup(v->list.cont) : NULL;
	if (more) v->busy_more = 1; else v->busy = 1;
	status_set(more ? "더 불러오는 중..." : "검색 중...");
	if (!job_start(j)) { v->busy = v->busy_more = 0; job_free(j); status_set("스레드 생성 실패"); }
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void load_channel(View *v, int more)
{
	Job *j;
	if (v->busy || v->busy_more) return;
	if (more && !v->list.cont) return;
	j = (Job *)calloc(1, sizeof(Job));
	j->type = J_CHANNEL;
	j->uid = v->uid;
	j->more = more;
	j->chid = xstrdup(v->chid);
	j->tab = v->ctab == 1 ? 2 : v->ctab == 2 ? 1 : 0;   /* yt_channel: 1 streams, 2 Shorts */
	j->cont = more ? xstrdup(v->list.cont) : NULL;
	if (more) v->busy_more = 1; else v->busy = 1;
	status_set(more ? "더 불러오는 중..." : v->ctab == 2 ? "지난 라이브를 불러오는 중..." : v->ctab == 1 ? "쇼츠를 불러오는 중..." : "채널 영상을 불러오는 중...");
	if (!job_start(j)) { v->busy = v->busy_more = 0; job_free(j); }
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void refresh_subs(void)
{
	View *v = &g_vsubs;
	Job *j;
	int i;
	if (v->busy) return;
	if (!g_nsubs) {
		EnterCriticalSection(&g_lcs);
		view_clear(v);
		LeaveCriticalSection(&g_lcs);
		strcpy(v->msg, "구독한 채널이 없습니다.\n\n영상의 채널 이름을 누르거나 영상을 길게 눌러 채널로 간 뒤 [구독]을 누르세요.\n\n유튜브 계정의 구독 목록은 메뉴 > '구독 목록 가져오기'로 옮겨 올 수 있습니다.");
		InvalidateRect(g_hwnd, NULL, FALSE);
		return;
	}
	j = (Job *)calloc(1, sizeof(Job));
	j->type = J_SUBS;
	j->uid = v->uid;
	j->subs = (Sub *)calloc(g_nsubs, sizeof(Sub));
	{
		/* YouTube refreshes these feeds every 15 minutes: channels fetched more
		   recently than that would only return what we already have */
		DWORD now = GetTickCount();
		for (i = 0; i < g_nsubs; i++) {
			if (!g_subs[i].feed) continue;
			if (g_subs[i].fetched && now - g_subs[i].fetched < 15 * 60 * 1000) continue;
			j->subs[j->nsubs] = g_subs[i];
			j->subs[j->nsubs].name = xstrdup(g_subs[i].name);
			j->nsubs++;
		}
	}
	g_subs_loaded_once = 1;
	if (!j->nsubs) {
		int nf = 0;
		for (i = 0; i < g_nsubs; i++) nf += g_subs[i].feed;
		job_free(j);
		if (!nf) {
			strcpy(v->msg, "피드에 넣은 채널이 없습니다.\n\n오른쪽 위 [관리]를 눌러\n영상을 받아 올 채널을 체크하세요.");
			status_set("구독 관리에서 채널을 고르세요");
		} else status_set("이미 최신 상태입니다 (15분마다 새로 받을 수 있어요)");
		InvalidateRect(g_hwnd, NULL, FALSE);
		return;
	}
	v->busy = 1;
	status_set("구독 피드를 불러오는 중...");
	if (!job_start(j)) { v->busy = 0; job_free(j); }
	InvalidateRect(g_hwnd, NULL, FALSE);
}

/* ---- subscription feed cache (shown immediately at start-up) ---- */
#define FEED_MAX 400
static void feed_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480tube_feed.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < g_vsubs.list.n + g_vsubs.hid.n; i++) {
		YtItem *it = i < g_vsubs.list.n ? &g_vsubs.list.items[i] : &g_vsubs.hid.items[i - g_vsubs.list.n];
		char sh[4];
		fprintf(f, "%ld\t", it->pub);
		hist_field(f, it->id);
		hist_field(f, it->chid);
		hist_field(f, it->title);
		hist_field(f, it->channel);
		hist_field(f, it->length);
		hist_field(f, it->meta);
		sh[0] = (char)('0' + it->shorts); sh[1] = 0;
		hist_field(f, sh);
		fputs("\r\n", f);
	}
	LeaveCriticalSection(&g_lcs);
	fclose(f);
}

static void feed_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[1200];
	app_path(p, L"m480tube_feed.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (fgets(line, sizeof line, f) && g_vsubs.list.n < FEED_MAX) {
		char *fld[8], *s = line;
		int n = 0;
		YtItem *it;
		while (n < 8) {
			char *t = strchr(s, '\t');
			if (!t) break;
			*t = 0;
			fld[n++] = s;
			s = t + 1;
		}
		if (n < 4 || !fld[1][0] || strlen(fld[1]) > 15) continue;
		{
			int si = sub_index(fld[2]);
			if (si < 0 || !g_subs[si].feed) continue;   /* channel no longer subscribed / not in the feed */
		}
		/* saved by an older version: a live / scheduled stream (0 views) */
		if (n > 6 && !strncmp(fld[6], "\xEC\xA1\xB0\xED\x9A\x8C\xEC\x88\x98 0\xED\x9A\x8C", 13)) continue;
		g_vsubs.list.items = (YtItem *)realloc(g_vsubs.list.items, (g_vsubs.list.n + 1) * sizeof(YtItem));
		it = &g_vsubs.list.items[g_vsubs.list.n++];
		memset(it, 0, sizeof *it);
		it->pub = atol(fld[0]);
		strcpy(it->id, fld[1]);
		strncpy(it->chid, fld[2], sizeof it->chid - 1);
		it->title = xstrdup(fld[3]);
		if (n > 4 && fld[4][0]) it->channel = xstrdup(fld[4]);
		if (n > 5 && fld[5][0]) it->length = xstrdup(fld[5]);
		if (n > 6 && fld[6][0]) it->meta = xstrdup(fld[6]);
		if (n > 7 && fld[7][0] >= '0' && fld[7][0] <= '2') it->shorts = fld[7][0] - '0';
	}
	fclose(f);
	number_items(&g_vsubs, 0);
}

static void free_item(YtItem *it)
{
	free(it->title); free(it->channel); free(it->length); free(it->meta);
}

/* merge one channel's uploads into the subscription feed: new videos are added,
   ones already in the list are skipped, newest first */
static void on_feed_part(FeedPart *part)
{
	View *v = view_by_uid(part->uid);
	int i, k, si = sub_index(part->chid);
	if (si >= 0) g_subs[si].fetched = GetTickCount();
	if (v && si >= 0 && g_subs[si].feed) {
		EnterCriticalSection(&g_lcs);
		view_unfilter(v);
		v->list.items = (YtItem *)realloc(v->list.items, (v->list.n + part->items.n + 1) * sizeof(YtItem));
		for (i = 0; i < part->items.n; i++) {
			YtItem *it = &part->items.items[i];
			for (k = 0; k < v->list.n; k++) if (!strcmp(v->list.items[k].id, it->id)) break;
			if (it->live) {
				/* live now / scheduled: not in the feed (comes back as a video once it is over) */
				if (k < v->list.n) {
					free_item(&v->list.items[k]);
					memmove(&v->list.items[k], &v->list.items[k + 1], (v->list.n - k - 1) * sizeof(YtItem));
					v->list.n--;
				}
				free_item(it);
				continue;
			}
			if (k < v->list.n) {
				/* already listed: refresh the view count / date text only */
				if (it->meta) { free(v->list.items[k].meta); v->list.items[k].meta = it->meta; it->meta = NULL; }
				if (it->pub) v->list.items[k].pub = it->pub;
				free_item(it);
				continue;
			}
			v->list.items[v->list.n++] = *it;
		}
		part->items.n = 0;
		if (v->list.n > 1) qsort(v->list.items, v->list.n, sizeof(YtItem), cmp_pub);
		if (v->sort) apply_sort(v);
		while (v->list.n > FEED_MAX) free_item(&v->list.items[--v->list.n]);
		view_refilter(v);
		v->msg[0] = 0;
		LeaveCriticalSection(&g_lcs);
		if (v == cur()) { clamp_scroll(); list_invalidate(); }
	}
	yt_list_free(&part->items);
	free(part);
}

static void merge_results(View *v, YtList *res, int replace)
{
	int i, n0;
	EnterCriticalSection(&g_lcs);
	view_unfilter(v);
	if (replace) yt_list_free(&v->list);
	n0 = v->list.n;
	v->list.items = (YtItem *)realloc(v->list.items, (v->list.n + res->n + 1) * sizeof(YtItem));
	for (i = 0; i < res->n; i++) {
		int k, dup = 0;
		for (k = 0; k < v->list.n; k++) if (!strcmp(v->list.items[k].id, res->items[i].id)) { dup = 1; break; }
		if (dup) {
			free(res->items[i].title); free(res->items[i].channel);
			free(res->items[i].length); free(res->items[i].meta);
			continue;
		}
		v->list.items[v->list.n++] = res->items[i];
	}
	free(res->items);
	res->items = NULL;
	res->n = 0;
	free(v->list.cont);
	v->list.cont = res->cont;
	res->cont = NULL;
	number_items(v, n0);
	if (v->sort) apply_sort(v);
	view_refilter(v);
	LeaveCriticalSection(&g_lcs);
}

static void on_job(Job *j)
{
	View *v = view_by_uid(j->uid);
	if (v) {
		v->busy = v->busy_more = 0;
		if (j->type == J_CHANNEL && j->name && !v->title) v->title = xstrdup(j->name);
		if (j->type == J_SUBS) {
			char s[160];
			feed_save();
			if (!v->list.n) strcpy(v->msg, j->err[0] ? j->err : "구독한 채널에 영상이 없습니다");
			_snprintf(s, sizeof s, "구독 채널 %d개 · 영상 %d개%s%s", g_nsubs, v->list.n, j->err[0] ? " · " : "", j->err);
			if (v == cur()) { status_set(s); InvalidateRect(g_hwnd, NULL, FALSE); }
		} else if (!j->ok && !j->res.n) {
			const char *e = j->err[0] ? j->err : j->res.err[0] ? j->res.err : "불러오기 실패";
			if (!v->list.n) strncpy(v->msg, e, sizeof v->msg - 1);
			if (v == cur()) status_set(e);
		} else {
			char s[120];
			merge_results(v, &j->res, j->type == J_SUBS);
			v->msg[0] = 0;
			if (j->type == J_SUBS) _snprintf(s, sizeof s, "구독 채널 %d개 · 영상 %d개%s%s", g_nsubs, v->list.n, j->err[0] ? " · " : "", j->err);
			else _snprintf(s, sizeof s, (v->kind == V_CHANNEL && v->ctab == 2) ? "지난 라이브 %d개" : (v->kind == V_CHANNEL && v->ctab == 1) || v->filt == 2 ? "쇼츠 %d개" : "영상 %d개", v->list.n);
			if (v == cur()) status_set(g_tune.notice[0] ? g_tune.notice : s);
			/* filtered list still short: fetch a few more pages by itself */
			if (v->filt && v == cur() && v->auto_more < 5 && v->list.cont) { v->auto_more++; clamp_scroll(); maybe_load_more(); }
		}
		if (v == cur()) { clamp_scroll(); InvalidateRect(g_hwnd, NULL, FALSE); }
	}
	job_free(j);
}

static void do_search_from_edit(void)
{
	WCHAR w[300];
	char *q;
	int n = GetWindowTextW(g_edit, w, 299);
	w[n < 0 ? 0 : n] = 0;
	if (g_ime) { n = ime_finish(w, n); ime_clear(); }
	ime_restore(w);
	q = w_to_utf8(w, -1);
	if (q && q[0]) {
		sip_show(0);
		SetFocus(g_hwnd);
		/* searching always shows the search tab */
		while (g_nchan) { View *c = g_chan[--g_nchan]; view_clear(c); free(c->title); free(c); }
		g_tab = 0;
		start_search(q, 0);
	}
	free(q);
}

/* ---------------- navigation ---------------- */
static void open_channel(const char *chid, const char *name)
{
	View *v;
	if (!chid || !chid[0]) { status_set("채널 정보가 없는 영상입니다"); return; }
	if (g_nchan == 8) { View *c = g_chan[0]; view_clear(c); free(c->title); free(c); memmove(g_chan, g_chan + 1, 7 * sizeof(View *)); g_nchan--; }
	v = (View *)calloc(1, sizeof(View));
	v->kind = V_CHANNEL;
	v->uid = g_next_uid++;
	strncpy(v->chid, chid, sizeof v->chid - 1);
	v->title = name ? xstrdup(name) : NULL;
	EnterCriticalSection(&g_lcs);
	g_chan[g_nchan++] = v;
	LeaveCriticalSection(&g_lcs);
	load_channel(v, 0);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void scroll_top(void);
/* switch a channel page between its videos and its past live streams */
static void chan_set_tab(View *v, int t)
{
	if (v->ctab == t) { scroll_top(); return; }
	EnterCriticalSection(&g_lcs);
	view_clear(v);
	LeaveCriticalSection(&g_lcs);
	v->ctab = t;
	v->uid = g_next_uid++;      /* a still-running load for the other tab is dropped */
	v->busy = v->busy_more = 0;
	v->ord_next = 0;
	load_channel(v, 0);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void go_back(void)
{
	View *v;
	if (!g_nchan) { if (g_mgr) mgr_close(); return; }
	EnterCriticalSection(&g_lcs);
	v = g_chan[--g_nchan];
	view_clear(v);
	LeaveCriticalSection(&g_lcs);
	free(v->title);
	free(v);
	status_set("");
	if (!g_nchan && g_mgr) mgr_build();   /* (un)subscribed in the channel? */
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void scroll_top(void)
{
	KillTimer(g_hwnd, TM_KINETIC);
	g_vel = 0;
	cur()->scroll = 0;
	list_invalidate();
}

static void set_tab(int t)
{
	while (g_nchan) go_back();
	if (g_mgr) mgr_close();
	g_tab = t;
	if (t == 1 && !g_subs_loaded_once) refresh_subs();
	clamp_scroll();
	sync_edit();
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void toggle_sub(const char *chid, const char *name)
{
	char s[200];
	if (sub_index(chid) >= 0) {
		sub_remove(chid);
		_snprintf(s, sizeof s, "구독 취소: %s", name ? name : chid);
	} else {
		sub_add(chid, name);
		_snprintf(s, sizeof s, "구독함: %s", name ? name : chid);
	}
	subs_save();
	{
		/* drop an unsubscribed channel's videos from the feed */
		int i, k = 0;
		EnterCriticalSection(&g_lcs);
		view_unfilter(&g_vsubs);
		for (i = 0; i < g_vsubs.list.n; i++) {
			if (sub_index(g_vsubs.list.items[i].chid) < 0) free_item(&g_vsubs.list.items[i]);
			else g_vsubs.list.items[k++] = g_vsubs.list.items[i];
		}
		g_vsubs.list.n = k;
		view_refilter(&g_vsubs);
		LeaveCriticalSection(&g_lcs);
	}
	g_subs_loaded_once = 0;   /* refresh the feed next time (only new channels are fetched) */
	status_set(s);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

/* ---------------- streams / player ---------------- */
typedef struct {
	char id[16];
	int quality;
	int from_start, first_client;
	YtStreams s;
	int ok;
	NetCtl ctl;
} StreamJob;
static char g_play_id[16];      /* video in the player, for the resume table */
static int g_play_retry;        /* automatic re-opens of a stuck video */
static int g_play_from_start;
static DWORD g_resume_tick;

static DWORD WINAPI streams_thread(LPVOID arg)
{
	StreamJob *j = (StreamJob *)arg;
	/* a retry starts with the next client: the first one gave links that would not load */
	j->ok = yt_streams_from(j->id, j->quality, j->first_client, &j->s, &j->ctl);
	PostMessageW(g_hwnd, WM_APP_STREAMS, 0, (LPARAM)j);
	return 0;
}

static void open_video_ex(int idx, int from_start);
static void close_player(void);
static void pip_enter(void);
static void open_video(int idx) { open_video_ex(idx, 0); }
static void open_video_ex(int idx, int from_start)
{
	StreamJob *j;
	HANDLE th;
	View *v = cur();
	if (g_pip && g_player && idx >= 0 && idx < v->list.n) close_player();   /* PiP: the new video takes its place */
	if (g_opening || g_player || idx < 0 || idx >= v->list.n) return;
	j = (StreamJob *)calloc(1, sizeof(StreamJob));
	strcpy(j->id, v->list.items[idx].id);
	j->quality = g_quality;
	j->from_start = from_start;
	{
		/* copy first: adding may reorder the list we are reading from */
		YtItem copy = v->list.items[idx];
		hist_add(&copy);
	}
	g_opening = 1;
	g_play_retry = 0;
	status_set("재생 정보를 가져오는 중...");
	th = CreateThread(NULL, 0x20000, streams_thread, j, THREAD_FLAGS, NULL);
	if (th) CloseHandle(th);
	else { g_opening = 0; free(j); }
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

static void on_streams(StreamJob *j)
{
	g_opening = 0;
	if (!j->ok) {
		status_set(j->s.err);
		msgbox_u8(j->s.err, MB_OK | MB_ICONEXCLAMATION);
	} else {
		HWND h;
#ifdef _WIN32_WCE
		h = CreateWindowW(PLAYCLASS, L"M480Tube 재생", WS_VISIBLE, 0, 0,
		                  GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN), NULL, NULL, g_inst, NULL);
#else
		RECT r;
		GetWindowRect(g_hwnd, &r);
		h = CreateWindowW(PLAYCLASS, L"M480Tube 재생", WS_POPUP | WS_VISIBLE, r.left, r.top,
		                  r.right - r.left, r.bottom - r.top, NULL, NULL, g_inst, NULL);
#endif
		if (h) {
			g_play_hwnd = h;
			fullscreen(h, 1);
			long start = 0;
			int ri = resume_find(j->id);
			if (ri >= 0 && !j->from_start) start = g_resume[ri].pos - 3000;   /* a little before where it was left */
			if (start < 0) start = 0;
			strcpy(g_play_id, j->id);
			g_resume_tick = GetTickCount();
			g_player = player_open(h, &j->s, g_start_ori, g_stats, start);
			g_player_busy = 1;
			SetTimer(h, TM_PLAYER, 250, NULL);
			SetForegroundWindow(h);
			status_set("");
			if (g_pip_again) { g_pip_again = 0; pip_enter(); }
		}
	}
	yt_streams_free(&j->s);
	free(j);
}

static void close_player(void)
{
	if (g_play_hwnd) {
		HWND h = g_play_hwnd;
		KillTimer(h, TM_PLAYER);
		if (g_player) {
			int st = player_state(g_player);
			if (st == PS_ENDED) resume_forget(g_play_id);
			else if (st == PS_PLAYING || st == PS_PAUSED || st == PS_BUFFERING)
				resume_set(g_play_id, player_position(g_player), player_duration(g_player));
			resume_save();
			g_start_ori = player_orientation(g_player);
			settings_save();
			player_close(g_player);
			g_player = NULL;
			g_player_busy = 0;
		}
		g_play_hwnd = NULL;
		if (!g_pip) fullscreen(h, 0);
		g_pip = g_pip_hidden = 0;
		g_pip_down = 0;
		DestroyWindow(h);
		SetForegroundWindow(g_hwnd);
		InvalidateRect(g_hwnd, NULL, TRUE);
	}
}

static void pip_work(RECT *wa)
{
#ifdef _WIN32_WCE
	if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, wa, 0))
#endif
		SetRect(wa, 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN));
}

/* default PiP size: a bit over a quarter of the screen, in the video's shape */
static void pip_default_rect(RECT *r)
{
	RECT wa;
	int sw, sh, vw = 16, vh = 9, w, h;
	pip_work(&wa);
	sw = GetSystemMetrics(SM_CXSCREEN);
	sh = GetSystemMetrics(SM_CYSCREEN);
	if (g_player) { player_src_size(g_player, &vw, &vh); if (vw <= 0 || vh <= 0) { vw = 16; vh = 9; } }
	if (vw >= vh) {
		w = (sw < sh ? sw : sh) * 62 / 100;
		if (g_pip_w) w = g_pip_w;
		h = w * vh / vw;
	} else {
		h = sh * 42 / 100;
		if (g_pip_w) h = g_pip_w * 16 / 9;    /* Shorts: same 'size' as a landscape video of that width */
		if (h > sh - 40) h = sh - 40;
		w = h * vw / vh;
	}
	SetRect(r, wa.right - w - 3, wa.top + 3, wa.right - 3, wa.top + 3 + h);   /* top right */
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
		/* keep the last spot but take this video's shape */
		RECT d;
		pip_default_rect(&d);
		OffsetRect(&d, g_pip_rc.left - d.left, g_pip_rc.top - d.top);
		g_pip_rc = d;
	}
	fullscreen(h, 0);
	player_set_pip(g_player, 1, 0);
	SetWindowLongW(h, GWL_STYLE, WS_POPUP | WS_BORDER | WS_VISIBLE);
	pip_place(&g_pip_rc);
	SetForegroundWindow(g_hwnd);       /* back to the list, the video floats on top */
	InvalidateRect(g_hwnd, NULL, TRUE);
	status_set("PIP: 끌어서 옮기기 · 화면 옆으로 밀면 숨기 · 한 번 누르면 일시정지 · 두 번 누르면 크게");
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

/* pushed past an edge: tuck away, leaving a small handle */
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
	RECT wa;
	int w = g_pip_rc.right - g_pip_rc.left, sw = GetSystemMetrics(SM_CXSCREEN);
	pip_work(&wa);
	/* come back fully on screen on the side it was hidden */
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
	int w, hgt, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
	GetWindowRect(g_play_hwnd, &wr);
	w = wr.right - wr.left;
	hgt = wr.bottom - wr.top;
	pip_work(&wa);
	g_pip_rc = wr;
	if (wr.left < -w / 3) { pip_hide(1); return; }
	if (wr.right > sw + w / 3) { pip_hide(2); return; }
	if (g_pip_rc.left < 0) OffsetRect(&g_pip_rc, -g_pip_rc.left, 0);
	if (g_pip_rc.right > sw) OffsetRect(&g_pip_rc, sw - g_pip_rc.right, 0);
	if (g_pip_rc.top < wa.top) OffsetRect(&g_pip_rc, 0, wa.top - g_pip_rc.top);
	if (g_pip_rc.bottom > sh) OffsetRect(&g_pip_rc, 0, sh - g_pip_rc.bottom);
	(void)hgt;
	pip_place(&g_pip_rc);
}

/* touches on the small window: drag to move, tap = pause, double tap = full screen, × = close */
static int pip_mouse(HWND h, UINT m, LPARAM l)
{
	POINT pt;
	pt.x = (short)LOWORD(l);
	pt.y = (short)HIWORD(l);
	if (m == WM_LBUTTONDOWN) {
		RECT cr;
		GetClientRect(h, &cr);
		if (!g_pip_hidden && pt.x >= cr.right - 22 && pt.y < 22) { PostMessageW(h, WM_CLOSE, 0, 0); return 1; }
		g_pip_sizing = !g_pip_hidden && pt.x < 24 && pt.y >= cr.bottom - 24;
		ClientToScreen(h, &pt);
		g_pip_down = 1;
		g_pip_moved = 0;
		g_pip_sx = pt.x; g_pip_sy = pt.y;
		{
			RECT wr;
			GetWindowRect(h, &wr);
			g_pip_dx = pt.x - wr.left;
			g_pip_dy = pt.y - wr.top;
		}
		SetCapture(h);
		return 1;
	}
	if (m == WM_MOUSEMOVE) {
		if (!g_pip_down || g_pip_hidden) return 1;
		ClientToScreen(h, &pt);
		if (g_pip_sizing) {
			/* the top-right corner stays put; the video keeps its shape */
			RECT wr;
			int vw = 16, vh = 9, w, hh, sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
			GetWindowRect(h, &wr);
			if (g_player) { player_src_size(g_player, &vw, &vh); if (vw <= 0 || vh <= 0) { vw = 16; vh = 9; } }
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
	if (m == WM_TIMER && w == TM_PIPTAP) {
		KillTimer(h, TM_PIPTAP);
		if (g_pip_taps == 1 && g_player) player_toggle_pause(g_player);
		g_pip_taps = 0;
		return 0;
	}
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
		}
		return 0;
	case WM_MOUSEMOVE:
		if (g_player && (w & MK_LBUTTON)) player_drag(g_player, (short)LOWORD(l), (short)HIWORD(l), 0);
		return 0;
	case WM_LBUTTONUP:
		if (g_player) player_drag(g_player, (short)LOWORD(l), (short)HIWORD(l), 1);
		return 0;
	case WM_KEYDOWN:
		/* soft keys (F1/F2) switch the picture fit; Back/Esc returns to the list */
		if (w == VK_ESCAPE || w == VK_BACK) { if (g_pip) pip_leave(); else PostMessageW(h, WM_CLOSE, 0, 0); return 0; }
		if (g_player) player_key(g_player, (int)w);
		return 0;
	case WM_TIMER:
		if (g_player && player_stuck(g_player) && g_play_retry < 2) {
			/* nothing loads: open it again with fresh links from another client */
			StreamJob *j = (StreamJob *)calloc(1, sizeof(StreamJob));
			HANDLE th;
			long pos = player_position(g_player);
			tube_log("player stuck (state %d) - reopening, try %d", player_state(g_player), g_play_retry + 1);
			strcpy(j->id, g_play_id);
			j->quality = g_quality;
			j->first_client = ++g_play_retry;
			if (pos > 10000) resume_set(g_play_id, pos, player_duration(g_player));
			g_pip_again = g_pip;
			close_player();
			g_opening = 1;
			status_set("영상이 안 불러와져서 다시 연결하는 중...");
			th = CreateThread(NULL, 0x20000, streams_thread, j, THREAD_FLAGS, NULL);
			if (th) CloseHandle(th); else { g_opening = 0; free(j); }
			return 0;
		}
		if (g_player) {
			player_tick(g_player);
			/* note the position now and then, in case the phone dies mid-video */
			if (GetTickCount() - g_resume_tick > 30000) {
				int st = player_state(g_player);
				g_resume_tick = GetTickCount();
				if (st == PS_PLAYING || st == PS_PAUSED) {
					resume_set(g_play_id, player_position(g_player), player_duration(g_player));
					resume_save();
				}
			}
		}
		return 0;
	case WM_CLOSE:
		close_player();
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

/* ---------------- painting ---------------- */
static void make_backbuffer(int w, int h)
{
	struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
	HDC dc;
	if (g_bb && g_bbw == w && g_bbh == h) return;
	if (g_bbdc) { SelectObject(g_bbdc, g_bb_old); DeleteDC(g_bbdc); g_bbdc = NULL; }
	if (g_bb) { DeleteObject(g_bb); g_bb = NULL; }
	if (w <= 0 || h <= 0) return;
	memset(&bi, 0, sizeof bi);
	bi.h.biSize = sizeof(BITMAPINFOHEADER);
	bi.h.biWidth = w;
	bi.h.biHeight = -h;
	bi.h.biPlanes = 1;
	bi.h.biBitCount = 16;
	bi.h.biCompression = BI_BITFIELDS;
	bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
	dc = GetDC(g_hwnd);
	g_bb = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&g_bbits, NULL, 0);
	g_bbdc = CreateCompatibleDC(dc);
	g_bb_old = (HBITMAP)SelectObject(g_bbdc, g_bb);
	ReleaseDC(g_hwnd, dc);
	g_bbw = w;
	g_bbh = h;
	g_bbstride = ((w * 2 + 3) & ~3) / 2;
}

/* ---------------- fixed see-through scroll buttons ---------------- */
static void sb_rects(int w, int h, RECT *up, RECT *dn)
{
	SetRect(dn, w - SB_BS - SB_GAP, h - SB_BS - SB_GAP, w - SB_GAP, h - SB_GAP);
	SetRect(up, dn->left, dn->top - SB_BS - SB_GAP, dn->right, dn->top - SB_GAP);
}

/* darken/tint a back-buffer rectangle: a = 0..256 amount of colour c (RGB565) */
static void blend_rect(int x0, int y0, int x1, int y1, unsigned short c, int a)
{
	int x, y, cr = c >> 11, cg = (c >> 5) & 63, cb = c & 31;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > g_bbw) x1 = g_bbw;
	if (y1 > g_bbh) y1 = g_bbh;
	for (y = y0; y < y1; y++) {
		unsigned short *p = g_bbits + y * g_bbstride;
		for (x = x0; x < x1; x++) {
			unsigned v = p[x];
			int r = v >> 11, g = (v >> 5) & 63, b = v & 31;
			r += ((cr - r) * a) >> 8;
			g += ((cg - g) * a) >> 8;
			b += ((cb - b) * a) >> 8;
			p[x] = (unsigned short)((r << 11) | (g << 5) | b);
		}
	}
}

static void sb_draw(const RECT *r, int up, int pressed, int enabled)
{
	int cx = (r->left + r->right) / 2, cy = (r->top + r->bottom) / 2, k;
	unsigned short ac = enabled ? 0xFFFF : 0x8410;
	/* rounded-ish see-through square */
	blend_rect(r->left + 2, r->top, r->right - 2, r->bottom, pressed ? 0xE104 : 0x0000, pressed ? 200 : 140);
	blend_rect(r->left, r->top + 2, r->left + 2, r->bottom - 2, pressed ? 0xE104 : 0x0000, pressed ? 200 : 140);
	blend_rect(r->right - 2, r->top + 2, r->right, r->bottom - 2, pressed ? 0xE104 : 0x0000, pressed ? 200 : 140);
	for (k = 0; k < 9; k++) {               /* arrow */
		int yy = up ? cy - 5 + k : cy + 4 - k;
		blend_rect(cx - k, yy, cx + k + 1, yy + 1, ac, enabled ? 230 : 140);
	}
}

static void maybe_load_more(void);
/* holding a scroll button: smooth scroll that speeds up the longer it is held */
static void sb_step(int dir)
{
	View *v = cur();
	int before = v->scroll, ms = (int)(GetTickCount() - g_sbt0), step = 3 + ms / 45;
	if (step > 26) step = 26;
	v->scroll += dir * step;
	clamp_scroll();
	if (dir > 0) maybe_load_more();
	if (v->scroll != before) list_invalidate();
}

/* copy a cached thumbnail (w x h) to the back buffer at x,y, clipped */
static void blit_thumb(const unsigned short *px, int x, int y, int w, int h)
{
	int ty;
	for (ty = 0; ty < h; ty++) {
		int yy = y + ty;
		if (yy < 0 || yy >= g_bbh) continue;
		memcpy(g_bbits + yy * g_bbstride + x, px + ty * w, w * 2);
	}
}

/* round "avatar": a coloured circle with the channel's first letter (no channel pictures here) */
static void draw_avatar(HDC dc, const char *name, int x, int y, int d)
{
	static const COLORREF pal[8] = {
		RGB(229,57,53), RGB(30,136,229), RGB(67,160,71), RGB(251,140,0),
		RGB(142,36,170), RGB(0,137,123), RGB(216,27,96), RGB(84,110,122)
	};
	unsigned hsh = 0;
	const unsigned char *p = (const unsigned char *)(name ? name : "");
	HBRUSH br, ob;
	HPEN op;
	char first[8];
	int n = 1;
	RECT r;
	while (*p) hsh = hsh * 31 + *p++;
	br = CreateSolidBrush(pal[hsh % 8]);
	ob = (HBRUSH)SelectObject(dc, br);
	op = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
	Ellipse(dc, x, y, x + d + 1, y + d + 1);
	SelectObject(dc, op);
	SelectObject(dc, ob);
	DeleteObject(br);
	p = (const unsigned char *)(name ? name : "?");
	if (*p >= 0xF0) n = 4; else if (*p >= 0xE0) n = 3; else if (*p >= 0xC0) n = 2;
	memcpy(first, p, n);
	first[n] = 0;
	if (first[0] >= 'a' && first[0] <= 'z') first[0] -= 32;
	SelectObject(dc, g_fontb);
	SetTextColor(dc, RGB(255, 255, 255));
	SetRect(&r, x, y, x + d, y + d);
	text_u8(dc, first, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* pill: rectangle with the corners cut off */
static void fill_pill(HDC dc, int l, int t, int r, int b, COLORREF c)
{
	fill(dc, l + 3, t, r - 3, b, c);
	fill(dc, l + 1, t + 1, l + 3, b - 1, c);
	fill(dc, r - 3, t + 1, r - 1, b - 1, c);
	fill(dc, l, t + 3, l + 1, b - 3, c);
	fill(dc, r - 1, t + 3, r, b - 3, c);
}

static void draw_length_badge(HDC dc, const char *len, int right, int bottom)
{
	SIZE sz;
	RECT r;
	WCHAR *wl = utf8_to_w(len, -1, NULL);
	if (!wl) return;
	SelectObject(dc, g_fonts);
	GetTextExtentPoint32W(dc, wl, (int)wcslen(wl), &sz);
	fill_pill(dc, right - sz.cx - 8, bottom - 15, right, bottom, RGB(0, 0, 0));
	SetTextColor(dc, RGB(255, 255, 255));
	SetRect(&r, right - sz.cx - 8, bottom - 15, right - 4, bottom);
	DrawTextW(dc, wl, -1, &r, DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	free(wl);
}

/* second text line: uploader (search / subscriptions) or meta (channel page) */
static const char *line2(View *v, YtItem *it)
{
	if (v->kind == V_CHANNEL) return it->meta ? it->meta : "";
	return it->channel ? it->channel : "";
}

static void paint_more_row(HDC dc, View *v, int y, int w, int h, int pressed)
{
	RECT r;
	fill(dc, 0, y, w, y + h, pressed ? T->press : T->morebg);
	SetRect(&r, 0, y, w, y + h);
	SelectObject(dc, g_fontb);
	SetTextColor(dc, T->morefg);
	text_u8(dc, v->busy_more ? "불러오는 중..." : "결과 더 보기", &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

static void paint_list(HDC dc, int w, int h)
{
	View *v = cur();
	int i, y = 0;
	make_backbuffer(w, h);
	if (!g_bbdc) return;
	fill(g_bbdc, 0, 0, w, h, T->bg);
	SetBkMode(g_bbdc, TRANSPARENT);
	EnterCriticalSection(&g_lcs);
	if (v->list.n == 0) {
		RECT r;
		const char *m;
		SetRect(&r, 10, 20, w - 10, h - 10);
		SelectObject(g_bbdc, g_font);
		SetTextColor(g_bbdc, T->sub);
		if (v->busy) m = v->kind == V_SUBS ? "구독 피드를 불러오는 중..." : "불러오는 중...";
		else if (v->msg[0]) m = v->msg;
		else if (v->kind == V_SUBS) m = "구독 탭입니다. 잠시 후 구독 채널의 새 영상이 나옵니다.";
		else if (v->kind == V_SAVED) m = "저장한 영상이 없습니다.\n\n영상을 길게 눌러 '저장하기'를 고르면\n메모리 카드에 받아 두고\n인터넷 없이 볼 수 있습니다.";
		else if (v->kind == V_HIST) m = "아직 본 영상이 없습니다.\n\n[검색] 탭에서 영상을 찾아 보면\n여기에 최근 본 순서대로 쌓입니다.";
		else m = "위 칸에 검색어를 입력하고\n'검색'을 누르세요.\n\n영상을 누르면 재생되고,\n채널 이름을 누르면 채널로 갑니다.\n\n목록/격자, 다크 모드는\n오른쪽 위 메뉴에 있습니다.";
		text_u8(g_bbdc, m, &r, DT_CENTER | DT_WORDBREAK);
	} else if (v->kind == V_MGR) {
		int first = v->scroll / MGR_H;
		for (i = first, y = first * MGR_H - v->scroll; i < v->list.n && y < h; i++, y += MGR_H) {
			YtItem *it = &v->list.items[i];
			int si = sub_index(it->chid), on = si >= 0 && g_subs[si].feed;
			int bx = 10, by = y + (MGR_H - 18) / 2;
			RECT r;
			if (i == g_pressed) fill(g_bbdc, 0, y, w, y + MGR_H, T->press);
			/* check box */
			fill(g_bbdc, bx, by, bx + 18, by + 18, on ? T->barbtn : T->sub);
			if (!on) fill(g_bbdc, bx + 2, by + 2, bx + 16, by + 16, T->bg);
			else {
				int k;
				for (k = 0; k < 4; k++) fill(g_bbdc, bx + 3 + k, by + 8 + k, bx + 5 + k, by + 11 + k, RGB(255, 255, 255));
				for (k = 0; k < 8; k++) fill(g_bbdc, bx + 7 + k, by + 11 - k, bx + 9 + k, by + 14 - k, RGB(255, 255, 255));
			}
			SelectObject(g_bbdc, on ? g_fontb : g_font);
			SetTextColor(g_bbdc, on ? T->fg : T->sub);
			SetRect(&r, bx + 28, y, w - 6, y + MGR_H);
			text_u8(g_bbdc, it->title ? it->title : it->chid, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | TXT_ELLIPSIS);
			fill(g_bbdc, 0, y + MGR_H - 1, w, y + MGR_H, T->sep);
		}
	} else if (g_grid == 2) {
		/* YouTube-style cards: full-width picture, round channel badge, title, "channel · views · when" */
		int cw, tw, th, ch, first;
		grid_geom(w, &cw, &tw, &th, &ch);
		first = v->scroll / ch;
		for (i = first; i < v->list.n; i++) {
			YtItem *it = &v->list.items[i];
			int cy = i * ch - v->scroll, tx0 = v->kind == V_CHANNEL ? 10 : 46;
			RECT r;
			unsigned short *px;
			char meta[400];
			if (cy >= h) break;
			if (i == g_pressed) fill(g_bbdc, 0, cy, w, cy + ch, T->press);
			fill(g_bbdc, 0, cy, tw, cy + th, T->ph);
			GDIFLUSH();
			px = tc_get(it->id);
			if (px) blit_thumb(px, 0, cy, tw, th);
			if (it->length) draw_length_badge(g_bbdc, it->length, tw - 6, cy + th - 6);
			draw_progress(g_bbdc, it, 0, cy, tw, th);
			if (v->kind != V_CHANNEL) draw_avatar(g_bbdc, it->channel, 8, cy + th + 9, 30);
			SelectObject(g_bbdc, g_fontb);
			SetTextColor(g_bbdc, T->fg);
			{
				/* exactly two lines, never a cut-off third */
				SetRect(&r, tx0, cy + th + 7, w - 8, cy + th + 7 + 2 * g_lh_b);
			}
			text_u8(g_bbdc, it->title, &r, DT_LEFT | DT_WORDBREAK);
			if (v->kind == V_CHANNEL) _snprintf(meta, sizeof meta, "%s", it->meta ? it->meta : "");
			else if (it->channel && it->meta) _snprintf(meta, sizeof meta, "%s \xC2\xB7 %s", it->channel, it->meta);
			else _snprintf(meta, sizeof meta, "%s", it->channel ? it->channel : (it->meta ? it->meta : ""));
			meta[sizeof meta - 1] = 0;
			SelectObject(g_bbdc, g_fonts);
			SetTextColor(g_bbdc, (i == g_pressed && g_pressed_ch) ? T->morefg : T->sub);
			SetRect(&r, tx0, cy + th + 7 + 2 * g_lh_b + 2, w - 8, cy + th + 7 + 2 * g_lh_b + 2 + g_lh_s);
			text_u8(g_bbdc, meta, &r, DT_LEFT | DT_SINGLELINE | TXT_ELLIPSIS);
		}
		y = v->list.n * ch - v->scroll;
		if (has_more_row(v) && y < h) paint_more_row(g_bbdc, v, y, w, MORE_H, g_pressed == v->list.n);
	} else if (g_grid) {
		int cw, tw, th, ch, first;
		grid_geom(w, &cw, &tw, &th, &ch);
		first = v->scroll / ch;
		for (i = first * 2; i < v->list.n; i++) {
			YtItem *it = &v->list.items[i];
			int row = i / 2, col = i % 2;
			int cx = 2 + col * cw, cy = row * ch - v->scroll;
			int tx = cx + 3, ty = cy + 4;
			RECT r;
			unsigned short *px;
			if (cy >= h) break;
			if (i == g_pressed) fill(g_bbdc, cx, cy, cx + cw, cy + ch, T->press);
			fill(g_bbdc, tx, ty, tx + tw, ty + th, T->ph);
			GDIFLUSH();
			px = tc_get(it->id);
			if (px) blit_thumb(px, tx, ty, tw, th);
			if (it->length) draw_length_badge(g_bbdc, it->length, tx + tw, ty + th - 3);
			draw_progress(g_bbdc, it, tx, ty, tw, th);
			SelectObject(g_bbdc, g_fontb);
			SetTextColor(g_bbdc, T->fg);
			SetRect(&r, tx, ty + th + 3, tx + tw, ty + th + 3 + 2 * g_lh_b);
			text_u8(g_bbdc, it->title, &r, DT_LEFT | DT_WORDBREAK);
			SelectObject(g_bbdc, g_fonts);
			SetTextColor(g_bbdc, (i == g_pressed && g_pressed_ch) ? T->morefg : T->sub);
			SetRect(&r, tx, ty + th + 3 + 2 * g_lh_b, tx + tw, ty + th + 3 + 2 * g_lh_b + g_lh_s);
			text_u8(g_bbdc, line2(v, it), &r, DT_LEFT | DT_SINGLELINE | TXT_ELLIPSIS);
		}
		y = ((v->list.n + 1) / 2) * ch - v->scroll;
		if (has_more_row(v) && y < h) paint_more_row(g_bbdc, v, y, w, MORE_H, g_pressed == v->list.n);
	} else {
		int first = v->scroll / ROW_H;
		for (i = first, y = first * ROW_H - v->scroll; i < v->list.n && y < h; i++, y += ROW_H) {
			YtItem *it = &v->list.items[i];
			RECT r;
			unsigned short *px;
			/* YouTube's compact row: picture on the left, title (2 lines) and "channel · views · when" */
			char meta[400];
			int tx0 = LTW + 14;
			if (i == g_pressed) fill(g_bbdc, 0, y, w, y + ROW_H, T->press);
			fill(g_bbdc, 6, y + 4, 6 + LTW, y + 4 + LTH, T->ph);
			GDIFLUSH();
			px = tc_get(it->id);
			if (px) blit_thumb(px, 6, y + 4, LTW, LTH);
			/* round the picture's corners a little */
			fill(g_bbdc, 6, y + 4, 8, y + 5, i == g_pressed ? T->press : T->bg); fill(g_bbdc, 6, y + 5, 7, y + 6, i == g_pressed ? T->press : T->bg);
			fill(g_bbdc, 4 + LTW, y + 4, 6 + LTW, y + 5, i == g_pressed ? T->press : T->bg); fill(g_bbdc, 5 + LTW, y + 5, 6 + LTW, y + 6, i == g_pressed ? T->press : T->bg);
			fill(g_bbdc, 6, y + 3 + LTH, 8, y + 4 + LTH, i == g_pressed ? T->press : T->bg); fill(g_bbdc, 6, y + 2 + LTH, 7, y + 3 + LTH, i == g_pressed ? T->press : T->bg);
			fill(g_bbdc, 4 + LTW, y + 3 + LTH, 6 + LTW, y + 4 + LTH, i == g_pressed ? T->press : T->bg); fill(g_bbdc, 5 + LTW, y + 2 + LTH, 6 + LTW, y + 3 + LTH, i == g_pressed ? T->press : T->bg);
			if (it->length) draw_length_badge(g_bbdc, it->length, 6 + LTW - 3, y + 4 + LTH - 3);
			draw_progress(g_bbdc, it, 6, y + 4, LTW, LTH);
			SelectObject(g_bbdc, g_fontb);
			SetTextColor(g_bbdc, T->fg);
			SetRect(&r, tx0, y + 4, w - 6, y + 4 + 2 * g_lh_b);
			text_u8(g_bbdc, it->title, &r, DT_LEFT | DT_WORDBREAK);
			if (v->kind == V_CHANNEL) _snprintf(meta, sizeof meta, "%s", it->meta ? it->meta : "");
			else if (it->channel && it->meta) _snprintf(meta, sizeof meta, "%s \xC2\xB7 %s", it->channel, it->meta);
			else _snprintf(meta, sizeof meta, "%s", it->channel ? it->channel : (it->meta ? it->meta : ""));
			meta[sizeof meta - 1] = 0;
			SelectObject(g_bbdc, g_fonts);
			SetTextColor(g_bbdc, (i == g_pressed && g_pressed_ch) ? T->morefg : T->sub);
			SetRect(&r, tx0, y + 6 + 2 * g_lh_b, w - 6, y + 6 + 2 * g_lh_b + g_lh_s);
			text_u8(g_bbdc, meta, &r, DT_LEFT | DT_SINGLELINE | TXT_ELLIPSIS);
		}
		if (has_more_row(v) && y < h && i >= v->list.n) paint_more_row(g_bbdc, v, y, w, ROW_H, g_pressed == v->list.n);
	}
	LeaveCriticalSection(&g_lcs);
	{
		/* fixed see-through ▲ / ▼ buttons at the bottom right: page up / down */
		int chh = content_height(v);
		if (chh > h && h > 2 * SB_BS + 3 * SB_GAP) {
			RECT up, dn;
			sb_rects(w, h, &up, &dn);
			sb_draw(&up, 1, g_sbdrag == 1, v->scroll > 0);
			sb_draw(&dn, 0, g_sbdrag == 2, v->scroll < chh - h || v->list.cont != NULL);
		}
	}
	BitBlt(dc, 0, content_top(), w, h, g_bbdc, 0, 0, SRCCOPY);
}

/* top bar hit areas.
   channel page: a = back, b = name, c = subscribe pill
   subscription manager: a = done, b = count, c = all on, d = all off
   other views: a = search box (search view) / logo, b = あ (search view) or refresh (subscriptions), c = search, d = menu */
static void tab_rects(int w, RECT *a, RECT *b, RECT *c, RECT *d)
{
	View *v = cur();
	int H = g_topbar;
	if (v->kind == V_CHANNEL) {
		SetRect(a, 0, 0, 38, H);
		SetRect(b, 38, 0, w - 76, H);
		SetRect(c, w - 76, 0, w - 4, H);
		SetRectEmpty(d);
	} else if (v->kind == V_MGR) {
		SetRect(a, 0, 0, 50, H);
		SetRect(b, 50, 0, w - 120, H);
		SetRect(c, w - 120, 0, w - 60, H);
		SetRect(d, w - 60, 0, w, H);
	} else {
		SetRect(d, w - 30, 0, w, H);
		SetRect(c, w - 62, 0, w - 30, H);
		if (v->kind == V_SEARCH || v->kind == V_SUBS) SetRect(b, w - 94, 0, w - 62, H); else SetRectEmpty(b);
		SetRect(a, 0, 0, w - (IsRectEmpty(b) ? 62 : 94), H);
	}
}

/* (kept for the old callers: no buttons on a separate tab row any more) */
static void tab_buttons(int w, RECT *sortr, RECT *mgrr, RECT *refr)
{
	(void)w;
	SetRectEmpty(sortr); SetRectEmpty(mgrr); SetRectEmpty(refr);
}

static void draw_btn(HDC dc, RECT *r, const char *label, int on)
{
	fill_pill(dc, r->left + 2, r->top + 4, r->right - 2, r->bottom - 4, on ? T->fg : T->ph);
	SetTextColor(dc, on ? T->bg : T->fg);
	text_u8(dc, label, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* chip, like the filter chips under YouTube's top bar */
static void draw_chip(HDC dc, RECT *r, const char *label, int sel)
{
	fill_pill(dc, r->left + 3, r->top + 4, r->right - 3, r->bottom - 4, sel ? T->fg : T->ph);
	SetTextColor(dc, sel ? T->bg : T->fg);
	text_u8(dc, label, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
}

/* ---- small line icons ---- */
static void icon_pen(HDC dc, COLORREF c, int wdt, HPEN *old, HPEN *pen)
{
	*pen = CreatePen(PS_SOLID, wdt, c);
	*old = (HPEN)SelectObject(dc, *pen);
}
static void icon_line(HDC dc, int x0, int y0, int x1, int y1)
{
	POINT p[2];
	p[0].x = x0; p[0].y = y0; p[1].x = x1; p[1].y = y1;
	Polyline(dc, p, 2);
}
static void icon_search(HDC dc, int cx, int cy, COLORREF c)
{
	HPEN pen, old;
	HBRUSH ob = (HBRUSH)SelectObject(dc, GetStockObject(NULL_BRUSH));
	icon_pen(dc, c, 2, &old, &pen);
	Ellipse(dc, cx - 7, cy - 7, cx + 4, cy + 4);
	icon_line(dc, cx + 3, cy + 3, cx + 8, cy + 8);
	SelectObject(dc, old); DeleteObject(pen);
	SelectObject(dc, ob);
}
static void icon_more(HDC dc, int cx, int cy, COLORREF c)
{
	fill(dc, cx - 1, cy - 8, cx + 2, cy - 5, c);
	fill(dc, cx - 1, cy - 1, cx + 2, cy + 2, c);
	fill(dc, cx - 1, cy + 6, cx + 2, cy + 9, c);
}
static void icon_refresh(HDC dc, int cx, int cy, COLORREF c)
{
	HPEN pen, old;
	icon_pen(dc, c, 2, &old, &pen);
	{   /* three quarters of a circle (no Arc() on Windows CE) */
		static const signed char px[10] = { 5, 7, 7, 5, 0, -5, -7, -7, -5, 0 }, py[10] = { -5, 0, 0, 5, 7, 5, 0, 0, -5, -7 };
		POINT p[9];
		int k, n = 0;
		for (k = 0; k < 10; k++) { if (k == 2 || k == 7) continue; p[n].x = cx + px[k]; p[n].y = cy + py[k]; n++; }
		Polyline(dc, p, n - 0);
	}
	SelectObject(dc, old); DeleteObject(pen);
	fill(dc, cx + 3, cy - 9, cx + 9, cy - 7, c);
	fill(dc, cx + 7, cy - 9, cx + 9, cy - 3, c);
}
static void icon_back(HDC dc, int cx, int cy, COLORREF c)
{
	HPEN pen, old;
	icon_pen(dc, c, 2, &old, &pen);
	icon_line(dc, cx + 7, cy, cx - 7, cy);
	icon_line(dc, cx - 7, cy, cx - 1, cy - 6);
	icon_line(dc, cx - 7, cy, cx - 1, cy + 6);
	SelectObject(dc, old); DeleteObject(pen);
}
static void icon_home(HDC dc, int cx, int cy, COLORREF c, int on)
{
	POINT p[6];
	HPEN pen, old;
	HBRUSH br = on ? CreateSolidBrush(c) : NULL, ob = (HBRUSH)SelectObject(dc, on ? br : (HBRUSH)GetStockObject(NULL_BRUSH));
	icon_pen(dc, c, 2, &old, &pen);
	p[0].x = cx - 8; p[0].y = cy - 1; p[1].x = cx; p[1].y = cy - 8; p[2].x = cx + 8; p[2].y = cy - 1;
	p[3].x = cx + 6; p[3].y = cy - 1; p[4].x = cx + 6; p[4].y = cy + 8; p[5].x = cx - 6; p[5].y = cy + 8;
	{
		POINT q[7];
		memcpy(q, p, sizeof p);
		q[6].x = cx - 6; q[6].y = cy - 1;
		Polygon(dc, q, 7);
	}
	SelectObject(dc, old); DeleteObject(pen);
	SelectObject(dc, ob);
	if (br) DeleteObject(br);
}
static void icon_library(HDC dc, int cx, int cy, COLORREF c, int on)
{
	HPEN pen, old;
	HBRUSH br = on ? CreateSolidBrush(c) : NULL, ob = (HBRUSH)SelectObject(dc, on ? br : (HBRUSH)GetStockObject(NULL_BRUSH));
	icon_pen(dc, c, 2, &old, &pen);
	Rectangle(dc, cx - 6, cy - 5, cx + 9, cy + 8);
	icon_line(dc, cx - 9, cy - 3, cx - 9, cy + 10);
	icon_line(dc, cx - 9, cy + 10, cx + 6, cy + 10);
	SelectObject(dc, old); DeleteObject(pen);
	SelectObject(dc, ob);
	if (br) DeleteObject(br);
	{   /* play mark */
		int k;
		COLORREF pc = on ? T->bg : c;
		for (k = 0; k < 4; k++) fill(dc, cx - 1 + k, cy - 2 + k, cx + k, cy + 5 - k, pc);
	}
}

/* M480Tube's own little mark (not YouTube's logo): a red TV with a play arrow */
static void draw_logo(HDC dc, int x, int cy)
{
	int k;
	RECT r;
	/* TV body with little feet and antennas, white "M" on it */
	fill_pill(dc, x, cy - 7, x + 24, cy + 8, RGB(255, 0, 0));
	fill(dc, x + 5, cy + 8, x + 7, cy + 10, RGB(255, 0, 0));
	fill(dc, x + 17, cy + 8, x + 19, cy + 10, RGB(255, 0, 0));
	for (k = 0; k < 3; k++) { fill(dc, x + 8 + k, cy - 10 + k, x + 9 + k, cy - 9 + k, RGB(255, 0, 0)); fill(dc, x + 15 - k, cy - 10 + k, x + 16 - k, cy - 9 + k, RGB(255, 0, 0)); }
	fill(dc, x + 6, cy - 4, x + 8, cy + 5, RGB(255, 255, 255));
	fill(dc, x + 16, cy - 4, x + 18, cy + 5, RGB(255, 255, 255));
	for (k = 0; k < 4; k++) { fill(dc, x + 8 + k, cy - 3 + k, x + 9 + k, cy - 1 + k, RGB(255, 255, 255)); fill(dc, x + 15 - k, cy - 3 + k, x + 16 - k, cy - 1 + k, RGB(255, 255, 255)); }
	SelectObject(dc, g_fontb);
	SetTextColor(dc, T->fg);
	SetRect(&r, x + 29, 0, x + 140, g_topbar);
	text_u8(dc, "M480Tube", &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
}

static int feed_count(void)
{
	int i, n = 0;
	for (i = 0; i < g_nsubs; i++) n += g_subs[i].feed;
	return n;
}

static void draw_tab(HDC dc, RECT *r, const char *label, int sel)
{
	SetTextColor(dc, sel ? T->tabsel : T->tabfg);
	text_u8(dc, label, r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	if (sel) fill(dc, r->left + 8, r->bottom - 4, r->right - 8, r->bottom - 1, T->tabsel);
}

static void sync_edit(void);
static void paint_tabbar(HDC dc, int w)
{
	View *v = cur();
	RECT a, b, c, d;
	int H = g_topbar;
	tab_rects(w, &a, &b, &c, &d);
	/* ---- top app bar ---- */
	fill(dc, 0, 0, w, H, T->bar);
	SetBkMode(dc, TRANSPARENT);
	if (v->kind == V_MGR) {
		char s[80];
		SelectObject(dc, g_fontb);
		draw_btn(dc, &a, "완료", 1);
		SelectObject(dc, g_fonts);
		SetTextColor(dc, T->fg);
		_snprintf(s, sizeof s, "피드 %d / 구독 %d", feed_count(), g_nsubs);
		s[sizeof s - 1] = 0;
		b.left += 4;
		text_u8(dc, s, &b, DT_LEFT | DT_VCENTER | DT_SINGLELINE | TXT_ELLIPSIS);
		draw_btn(dc, &c, "전체 선택", 0);
		draw_btn(dc, &d, "전체 해제", 0);
	} else if (v->kind == V_CHANNEL) {
		int subbed = sub_index(v->chid) >= 0;
		icon_back(dc, 19, H / 2, T->fg);
		SelectObject(dc, g_fontb);
		SetTextColor(dc, T->fg);
		b.left += 2;
		text_u8(dc, v->title ? v->title : "채널", &b, DT_LEFT | DT_VCENTER | DT_SINGLELINE | TXT_ELLIPSIS);
		/* YouTube: "구독" is a solid pill, "구독중" a grey one */
		fill_pill(dc, c.left + 2, c.top + 5, c.right - 2, c.bottom - 5, subbed ? T->ph : T->fg);
		SetTextColor(dc, subbed ? T->fg : T->bg);
		text_u8(dc, subbed ? "구독중" : "구독", &c, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	} else {
		if (v->kind != V_SEARCH) draw_logo(dc, 8, H / 2);
		if (v->kind == V_SEARCH) {
			/* あ / A : Japanese input */
			int cx = (b.left + b.right) / 2;
			fill_pill(dc, cx - 12, 6, cx + 12, H - 6, g_ime ? T->fg : T->ph);
			SelectObject(dc, g_fontb);
			SetTextColor(dc, g_ime ? T->bg : T->fg);
			text_u8(dc, g_ime ? "\xE3\x81\x82" : "A", &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		} else if (v->kind == V_SUBS) {
			if (v->busy) { SelectObject(dc, g_fonts); SetTextColor(dc, T->sub); text_u8(dc, "...", &b, DT_CENTER | DT_VCENTER | DT_SINGLELINE); }
			else icon_refresh(dc, (b.left + b.right) / 2, H / 2, T->fg);
		}
		icon_search(dc, (c.left + c.right) / 2, H / 2, T->fg);
		icon_more(dc, (d.left + d.right) / 2, H / 2, T->fg);
	}
	if (!has_subrow(v)) fill(dc, 0, H - 1, w, H, T->sep);
	/* ---- chips / tabs row ---- */
	if (has_subrow(v)) {
		static const char *chn[3] = { "동영상", "쇼츠", "지난 라이브" }, *fln[3] = { "전체", "일반", "쇼츠" }, *hsn[3] = { "시청 기록", "저장한 영상", "" };
		RECT r3[3], sr;
		int hs = v->kind == V_HIST || v->kind == V_SAVED;
		int k, on = v->kind == V_CHANNEL ? v->ctab : hs ? g_hsub : v->filt;
		sub_rects(w, r3, &sr);
		fill(dc, 0, sr.top, w, sr.bottom, T->tabbg);
		SelectObject(dc, g_fonts);
		for (k = 0; k < 3; k++) {
			if (IsRectEmpty(&r3[k])) continue;
			if (v->kind == V_CHANNEL) {
				/* channel page: underlined tabs like YouTube's */
				SelectObject(dc, g_fontb);
				SetTextColor(dc, on == k ? T->fg : T->sub);
				text_u8(dc, chn[k], &r3[k], DT_CENTER | DT_VCENTER | DT_SINGLELINE);
				if (on == k) fill(dc, r3[k].left + 4, r3[k].bottom - 2, r3[k].right - 4, r3[k].bottom, T->fg);
				SelectObject(dc, g_fonts);
			} else draw_chip(dc, &r3[k], hs ? hsn[k] : fln[k], on == k);
		}
		draw_chip(dc, &sr, v->sort ? "정렬 *" : "정렬", v->sort != 0);
		{
			RECT lr;
			lay_rect(w, &lr);
			if (!IsRectEmpty(&lr)) {
				fill_pill(dc, lr.left + 2, lr.top + 4, lr.right - 2, lr.bottom - 4, T->ph);
				icon_layout(dc, &lr, T->fg);
			}
		}
		fill(dc, 0, sr.bottom - 1, w, sr.bottom, T->sep);
	}
}

/* bottom navigation, like YouTube's: 홈 (subscriptions) / 검색 / 보관함 (history + saved) */
static void nav_rects(int w, int bottom, RECT r[3])
{
	int k;
	for (k = 0; k < 3; k++) SetRect(&r[k], w * k / 3, bottom - g_nav_h, w * (k + 1) / 3, bottom);
}
static const int g_nav_tab[3] = { 1, 0, 2 };

static void paint_nav(HDC dc, int w, int bottom)
{
	static const char *lab[3] = { "홈", "검색", "보관함" };
	RECT r[3];
	int k;
	nav_rects(w, bottom, r);
	fill(dc, 0, bottom - g_nav_h, w, bottom, T->bar);
	fill(dc, 0, bottom - g_nav_h, w, bottom - g_nav_h + 1, T->sep);
	SetBkMode(dc, TRANSPARENT);
	for (k = 0; k < 3; k++) {
		int on = g_tab == g_nav_tab[k] && !g_nchan && !g_mgr, cx = (r[k].left + r[k].right) / 2;
		int cy = r[k].top + (g_nav_h - g_lh_s - 2) / 2 + 1;
		RECT t = r[k];
		COLORREF c = T->fg;
		if (k == 0) icon_home(dc, cx, cy, c, on);
		else if (k == 1) icon_search(dc, cx, cy, c);
		else icon_library(dc, cx, cy, c, on);
		t.top = t.bottom - g_lh_s - 2;
		SelectObject(dc, on ? g_fontb : g_fonts);
		SetTextColor(dc, T->fg);
		text_u8(dc, lab[k], &t, DT_CENTER | DT_TOP | DT_SINGLELINE);
	}
}

static void paint_main(HDC dc)
{
	RECT cr, r;
	GetClientRect(g_hwnd, &cr);
	sync_edit();
	paint_tabbar(dc, cr.right);
	ime_paint(dc, cr.right);
	paint_list(dc, cr.right, list_height());
	/* status line */
	fill(dc, 0, cr.bottom - g_nav_h - g_status_h, cr.right, cr.bottom - g_nav_h, T->stbg);
	SelectObject(dc, g_fonts);
	SetTextColor(dc, T->stfg);
	SetRect(&r, 6, cr.bottom - g_nav_h - g_status_h, cr.right - 6, cr.bottom - g_nav_h);
	text_u8(dc, g_status, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | TXT_ELLIPSIS);
	paint_nav(dc, cr.right, cr.bottom);
}

static void layout_children(void)
{
	RECT cr;
	GetClientRect(g_hwnd, &cr);
	MoveWindow(g_edit, 8, 5, cr.right - 104, g_topbar - 10, TRUE);
	clamp_scroll();
}

/* the search box shows only on the search screen (elsewhere the bar shows the logo) */
static void sync_edit(void)
{
	static int shown = -1;
	int want = cur()->kind == V_SEARCH;
	if (want != shown) { shown = want; ShowWindow(g_edit, want ? SW_SHOW : SW_HIDE); }
}

static void apply_theme(void)
{
	T = g_dark ? &g_darkt : &g_light;
	if (g_editbr) DeleteObject(g_editbr);
	g_editbr = CreateSolidBrush(T->editbg);
	InvalidateRect(g_edit, NULL, TRUE);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

/* ---------------- menus ---------------- */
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
	HMENU m = CreatePopupMenu(), q = CreatePopupMenu(), s = CreatePopupMenu();
	int cmd;
	AppendMenuW(q, MF_STRING | (g_quality == 0 ? MF_CHECKED : 0), M_Q240, L"240p (기본)");
	AppendMenuW(q, MF_STRING | (g_quality == 1 ? MF_CHECKED : 0), M_Q144, L"144p (빠름)");
	AppendMenuW(q, MF_STRING | (g_quality == 2 ? MF_CHECKED : 0), M_Q360, L"360p (느릴 수 있음)");
	AppendMenuW(s, MF_STRING | (g_grid == 0 ? MF_CHECKED : 0), M_LIST, L"목록으로 보기 (기본)");
	AppendMenuW(s, MF_STRING | (g_grid == 2 ? MF_CHECKED : 0), M_CARD, L"큰 카드로 보기");
	AppendMenuW(s, MF_STRING | (g_grid == 1 ? MF_CHECKED : 0), M_GRID, L"격자로 보기");
	AppendMenuW(s, MF_SEPARATOR, 0, NULL);
	AppendMenuW(s, MF_STRING | (g_dark ? MF_CHECKED : 0), M_DARK, L"다크 모드");
	AppendMenuW(s, MF_SEPARATOR, 0, NULL);
	AppendMenuW(s, MF_STRING | (g_start_ori == ORI_PORTRAIT ? MF_CHECKED : 0), M_ORI_P, L"재생 화면: 세로");
	AppendMenuW(s, MF_STRING | (g_start_ori != ORI_PORTRAIT ? MF_CHECKED : 0), M_ORI_L, L"재생 화면: 가로");
	AppendMenuW(s, MF_STRING | (g_stats ? MF_CHECKED : 0), M_STATS, L"재생 중 초당 프레임 표시");
	AppendMenuW(m, MF_POPUP, (UINT_PTR)s, L"화면");
	AppendMenuW(m, MF_POPUP, (UINT_PTR)q, L"화질");
	AppendMenuW(m, MF_SEPARATOR, 0, NULL);
	AppendMenuW(m, MF_STRING, M_SUBMGR, L"구독 관리 (피드에 넣을 채널)");
	AppendMenuW(m, MF_STRING, M_IMPORT, L"구독 목록 가져오기");
	AppendMenuW(m, MF_STRING, M_CLEARHIST, L"시청 기록 모두 지우기");
	AppendMenuW(m, MF_STRING, M_UPDATE, L"유튜브 연결 설정 다시 받기");
	AppendMenuW(m, MF_STRING, M_SELFTEST, L"재생 엔진 자가진단");
	AppendMenuW(m, MF_STRING, M_ABOUT, L"정보");
	AppendMenuW(m, MF_STRING, M_EXIT, L"종료");
	cmd = popup_at(m, client_w() - 4, g_topbar, TPM_RIGHTALIGN | TPM_TOPALIGN);
	DestroyMenu(m); /* also destroys the submenus */
	if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
}

static int g_ctx_idx = -1;

/* ---------------- saved videos (offline) ----------------
   video and audio are downloaded side by side as <id>.v / <id>.a on the memory card
   (\<card>\M480Tube\saved), and played from there with "file:" URLs */
enum { SV_QUEUED, SV_LOADING, SV_DONE, SV_FAIL };
#define SV_MAX 200
#define SAVE_QUALITY 1          /* 144p: about 30-37 MB for 20 minutes */
typedef struct {
	char id[16];
	int state, tries;
	long vsize, asize, vgot, agot, dur_ms;
	int vitag, aitag, w, h;
} Saved;
static Saved g_sv[SV_MAX];
static int g_nsv;
static HANDLE g_dl_ev;
static volatile int g_dl_abort;          /* quit / delete the one being downloaded */
static char g_dl_cur[16];                /* id being downloaded */
static WCHAR g_save_dir[MAX_PATH];

static int saved_find(const char *id)
{
	int i;
	for (i = 0; i < g_nsv; i++) if (!strcmp(g_sv[i].id, id)) return i;
	return -1;
}

/* the memory card if there is one (storage cards carry the 'temporary' attribute) */
static void save_dir_init(void)
{
	WIN32_FIND_DATAW fd;
	HANDLE f;
	WCHAR p[MAX_PATH];
	if (g_save_dir[0]) return;
	f = FindFirstFileW(L"\\*", &fd);
	if (f != INVALID_HANDLE_VALUE) {
		do {
			if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && (fd.dwFileAttributes & FILE_ATTRIBUTE_TEMPORARY)) {
				_snwprintf(g_save_dir, MAX_PATH, L"\\%s\\M480Tube", fd.cFileName);
				break;
			}
		} while (FindNextFileW(f, &fd));
		FindClose(f);
	}
	if (!g_save_dir[0]) {
		app_path(p, L"saved");
		wcscpy(g_save_dir, p);
	} else {
		CreateDirectoryW(g_save_dir, NULL);
		wcscat(g_save_dir, L"\\saved");
	}
	CreateDirectoryW(g_save_dir, NULL);
	tube_log("saved videos go to %S", g_save_dir);
}

static void saved_path(WCHAR *out, const char *id, int audio)
{
	WCHAR wid[20];
	MultiByteToWideChar(CP_UTF8, 0, id, -1, wid, 20);
	save_dir_init();
	_snwprintf(out, MAX_PATH, L"%s\\%s.%s", g_save_dir, wid, audio ? L"a" : L"v");
}

static long file_size_w(const WCHAR *p)
{
	FILE *f = _wfopen(p, L"rb");
	long n;
	if (!f) return 0;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fclose(f);
	return n;
}

static void saved_save(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	int i;
	app_path(p, L"m480tube_saved.txt");
	f = _wfopen(p, L"wb");
	if (!f) return;
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < g_nsv; i++) {
		Saved *s = &g_sv[i];
		int k;
		YtItem *it = NULL;
		for (k = 0; k < g_vsaved.list.n; k++) if (!strcmp(g_vsaved.list.items[k].id, s->id)) { it = &g_vsaved.list.items[k]; break; }
		fprintf(f, "%s\t%d\t%ld\t%ld\t%d\t%d\t%d\t%d\t%ld\t", s->id, s->state == SV_LOADING ? SV_QUEUED : s->state,
		        s->vsize, s->asize, s->vitag, s->aitag, s->w, s->h, s->dur_ms);
		hist_field(f, it ? it->title : "");
		hist_field(f, it ? it->channel : "");
		hist_field(f, it ? it->chid : "");
		hist_field(f, it ? it->length : "");
		fputs("\r\n", f);
	}
	LeaveCriticalSection(&g_lcs);
	fclose(f);
}

static void saved_meta(int si, char *out, int n)
{
	Saved *s = &g_sv[si];
	long tot = s->vsize + s->asize, got = s->vgot + s->agot;
	switch (s->state) {
	case SV_DONE: _snprintf(out, n, "저장됨 · %ld.%ldMB", tot / 1048576, tot % 1048576 * 10 / 1048576); break;
	case SV_FAIL: _snprintf(out, n, "받기 실패 · 길게 눌러 '다시 받기'"); break;
	case SV_LOADING:
		if (tot > 0) _snprintf(out, n, "받는 중 %d%% · %ld.%ld / %ld.%ldMB", (int)((double)got * 100 / tot),
		                       got / 1048576, got % 1048576 * 10 / 1048576, tot / 1048576, tot % 1048576 * 10 / 1048576);
		else _snprintf(out, n, "받는 중...");
		break;
	default: _snprintf(out, n, g_player_busy ? "대기 중 (영상 재생이 끝나면 받음)" : "대기 중"); break;
	}
	out[n - 1] = 0;
}

static void saved_refresh_item(int si)
{
	int k;
	char meta[120];
	saved_meta(si, meta, sizeof meta);
	EnterCriticalSection(&g_lcs);
	for (k = 0; k < g_vsaved.list.n + g_vsaved.hid.n; k++) {
		YtItem *it = k < g_vsaved.list.n ? &g_vsaved.list.items[k] : &g_vsaved.hid.items[k - g_vsaved.list.n];
		if (!strcmp(it->id, g_sv[si].id)) { free(it->meta); it->meta = xstrdup(meta); }
	}
	LeaveCriticalSection(&g_lcs);
	if (cur() == &g_vsaved) list_invalidate();
}

static void saved_list_add(const YtItem *src, int front)
{
	YtList *l = &g_vsaved.list;
	YtItem it;
	memset(&it, 0, sizeof it);
	strcpy(it.id, src->id);
	strcpy(it.chid, src->chid);
	it.title = xstrdup(src->title ? src->title : "");
	it.channel = src->channel ? xstrdup(src->channel) : NULL;
	it.length = src->length ? xstrdup(src->length) : NULL;
	it.shorts = src->shorts;
	EnterCriticalSection(&g_lcs);
	l->items = (YtItem *)realloc(l->items, (l->n + 1) * sizeof(YtItem));
	if (front) {
		memmove(&l->items[1], &l->items[0], l->n * sizeof(YtItem));
		l->items[0] = it;
		l->items[0].ord = -(g_vsaved.ord_next++);
	} else {
		l->items[l->n] = it;
		l->items[l->n].ord = g_vsaved.ord_next++;
	}
	l->n++;
	LeaveCriticalSection(&g_lcs);
}

static void saved_load(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	char line[2048];
	app_path(p, L"m480tube_saved.txt");
	f = _wfopen(p, L"rb");
	if (!f) return;
	while (g_nsv < SV_MAX && fgets(line, sizeof line, f)) {
		char *fld[13], *s = line;
		int n = 0;
		Saved *sv;
		YtItem it;
		while (n < 13) {
			char *t = strchr(s, '\t');
			fld[n++] = s;
			if (!t) break;
			*t = 0;
			s = t + 1;
		}
		if (n < 10 || strlen(fld[0]) > 15) continue;
		sv = &g_sv[g_nsv++];
		memset(sv, 0, sizeof *sv);
		strcpy(sv->id, fld[0]);
		sv->state = atoi(fld[1]);
		sv->vsize = atol(fld[2]); sv->asize = atol(fld[3]);
		sv->vitag = atoi(fld[4]); sv->aitag = atoi(fld[5]);
		sv->w = atoi(fld[6]); sv->h = atoi(fld[7]);
		sv->dur_ms = atol(fld[8]);
		{
			WCHAR fp[MAX_PATH];
			saved_path(fp, sv->id, 0); sv->vgot = file_size_w(fp);
			saved_path(fp, sv->id, 1); sv->agot = file_size_w(fp);
		}
		memset(&it, 0, sizeof it);
		strcpy(it.id, sv->id);
		it.title = fld[9];
		it.channel = n > 10 && fld[10][0] ? fld[10] : NULL;
		if (n > 11 && strlen(fld[11]) < 32) strcpy(it.chid, fld[11]);
		{
			char *e = n > 12 ? fld[12] : NULL;
			if (e) { char *z = e + strlen(e); while (z > e && (z[-1] == '\r' || z[-1] == '\n')) *--z = 0; }
			it.length = e && e[0] ? e : NULL;
		}
		saved_list_add(&it, 0);
		saved_refresh_item(g_nsv - 1);
	}
	fclose(f);
}

static void saved_add(const YtItem *src)
{
	Saved *s;
	if (saved_find(src->id) >= 0) { status_set("이미 저장한 영상입니다"); return; }
	if (g_nsv >= SV_MAX) { status_set("저장은 200개까지 됩니다. 저장한 영상을 지워 주세요"); return; }
	s = &g_sv[g_nsv++];
	memset(s, 0, sizeof *s);
	strcpy(s->id, src->id);
	s->state = SV_QUEUED;
	saved_list_add(src, 1);
	saved_refresh_item(g_nsv - 1);
	saved_save();
	SetEvent(g_dl_ev);
	status_set("저장 목록에 넣었습니다 ([보관함] > [저장한 영상])");
}

static void saved_delete(const char *id)
{
	int si = saved_find(id), k;
	WCHAR p[MAX_PATH];
	if (si < 0) return;
	if (g_dl_cur[0]) {
		/* pause the running download while the list shifts (it starts again by itself) */
		int t;
		g_dl_abort = 2;
		for (t = 0; t < 80 && g_dl_cur[0]; t++) Sleep(100);
	}
	si = saved_find(id);
	if (si < 0) return;
	saved_path(p, id, 0); DeleteFileW(p);
	saved_path(p, id, 1); DeleteFileW(p);
	memmove(&g_sv[si], &g_sv[si + 1], (g_nsv - si - 1) * sizeof(Saved));
	g_nsv--;
	EnterCriticalSection(&g_lcs);
	view_unfilter(&g_vsaved);
	for (k = 0; k < g_vsaved.list.n; k++)
		if (!strcmp(g_vsaved.list.items[k].id, id)) {
			free_item(&g_vsaved.list.items[k]);
			memmove(&g_vsaved.list.items[k], &g_vsaved.list.items[k + 1], (g_vsaved.list.n - k - 1) * sizeof(YtItem));
			g_vsaved.list.n--;
			break;
		}
	LeaveCriticalSection(&g_lcs);
	saved_save();
	clamp_scroll();
	InvalidateRect(g_hwnd, NULL, FALSE);
	status_set("저장한 영상을 지웠습니다");
}

/* one file: continue from what is already on the card */
static int dl_file(Saved *sv, const char *url, long size, const WCHAR *path, int audio, YtStreams *ys)
{
	HStream *hs;
	NetCtl ctl;
	FILE *f;
	long pos = file_size_w(path);
	unsigned char *buf;
	int fails = 0;
	DWORD last = 0;
	if (size > 0 && pos >= size) return 1;
	memset(&ctl, 0, sizeof ctl);
	ctl.ua = ys->ua[0] ? ys->ua : NULL;
	hs = hs_new(&ctl);
	f = _wfopen(path, L"ab");
	buf = (unsigned char *)malloc(32768);
	if (!hs || !f || !buf) { if (hs) hs_free(hs); if (f) fclose(f); free(buf); return 0; }
	while (!g_quit && (size <= 0 || pos < size)) {
		long end = pos + 1024 * 1024 - 1;
		int st, r;
		if (g_dl_abort) break;
		while (g_player_busy && !g_dl_abort && !g_quit) Sleep(500);    /* a video is streaming: give it the network */
		if (size > 0 && end >= size) end = size - 1;
		hs_options(hs, ys->media_post, ys->media_rn, 0);
		st = hs_get(hs, url, pos, end);
		if (st == 403 || st == 410) { tube_log("save %s: HTTP %d (links expired?)", sv->id, st); break; }
		if (st != 206 && st != 200) {
			if (++fails > 6) break;
			Sleep(1000 * fails);
			continue;
		}
		if (size <= 0) { size = hs_total(hs); if (audio) sv->asize = size; else sv->vsize = size; }
		while ((r = hs_read(hs, buf, 32768)) > 0) {
			if (fwrite(buf, 1, r, f) != (size_t)r) { tube_log("save: write failed (card full?)"); r = -2; break; }
			pos += r;
			if (audio) sv->agot = pos; else sv->vgot = pos;
			if (GetTickCount() - last > 700) { last = GetTickCount(); PostMessageW(g_hwnd, WM_APP_DL, 0, 0); }
			if (g_dl_abort || g_quit) break;
		}
		if (r == -2) break;
		if (r < 0) { if (++fails > 6) break; Sleep(1000 * fails); }
		else fails = 0;
		if (size <= 0 && r == 0) break;
	}
	fclose(f);
	hs_free(hs);
	free(buf);
	return size > 0 && pos >= size;
}

static DWORD WINAPI dl_thread(LPVOID arg)
{
	(void)arg;
	while (!g_quit) {
		int i, si = -1;
		char id[16];
		Saved *sv;
		YtStreams ys;
		NetCtl ctl;
		WCHAR vp[MAX_PATH], ap[MAX_PATH];
		int ok = 0;
		if (g_dl_abort == 2) g_dl_abort = 0;
		for (i = 0; i < g_nsv; i++) if (g_sv[i].state == SV_QUEUED || g_sv[i].state == SV_LOADING) { si = i; break; }
		if (si < 0 || g_player_busy) { WaitForSingleObject(g_dl_ev, 3000); continue; }
		sv = &g_sv[si];
		strcpy(id, sv->id);
		strcpy(g_dl_cur, id);
		sv->state = SV_LOADING;
		PostMessageW(g_hwnd, WM_APP_DL, 0, 0);
		memset(&ys, 0, sizeof ys);
		memset(&ctl, 0, sizeof ctl);
		/* fresh links every time (they expire after a few hours) */
		if (yt_streams(id, SAVE_QUALITY, &ys, &ctl)) {
			saved_path(vp, id, 0);
			saved_path(ap, id, 1);
			if (sv->vitag && (sv->vitag != ys.vitag || (sv->vsize && sv->vsize != ys.vsize))) { DeleteFileW(vp); sv->vgot = 0; }
			if (sv->aitag && (sv->aitag != ys.aitag || (sv->asize && sv->asize != ys.asize))) { DeleteFileW(ap); sv->agot = 0; }
			sv->vitag = ys.vitag; sv->aitag = ys.aitag;
			sv->vsize = ys.vsize; sv->asize = ys.asize;
			sv->w = ys.w; sv->h = ys.h;
			sv->dur_ms = ys.dur_ms;
			PostMessageW(g_hwnd, WM_APP_DL, 1, 0);   /* save the index */
			ok = dl_file(sv, ys.vurl, ys.vsize, vp, 0, &ys) && (!ys.aurl || dl_file(sv, ys.aurl, ys.asize, ap, 1, &ys));
		} else tube_log("save %s: no streams (%s)", id, ys.err);
		yt_streams_free(&ys);
		if (g_dl_abort == 2 || g_quit) { g_dl_cur[0] = 0; continue; }
		si = saved_find(id);
		if (si >= 0) {
			if (ok) g_sv[si].state = SV_DONE;
			else if (g_player_busy) g_sv[si].state = SV_QUEUED;           /* interrupted by playback: later */
			else if (++g_sv[si].tries >= 3) g_sv[si].state = SV_FAIL;
			else { g_sv[si].state = SV_QUEUED; Sleep(3000); }
		}
		g_dl_cur[0] = 0;
		PostMessageW(g_hwnd, WM_APP_DL, 1, 0);
	}
	return 0;
}

static void on_dl_progress(int save)
{
	int i;
	for (i = 0; i < g_nsv; i++) saved_refresh_item(i);
	if (save) saved_save();
}

/* play a finished download from the card */
static void saved_play(int idx)
{
	YtItem *it = &g_vsaved.list.items[idx];
	int si = saved_find(it->id);
	StreamJob *j;
	char path[MAX_PATH * 3];
	WCHAR wp[MAX_PATH];
	char *u;
	if (si < 0) return;
	if (g_sv[si].state != SV_DONE) {
		char meta[120];
		saved_meta(si, meta, sizeof meta);
		status_set(meta);
		return;
	}
	if (g_opening || g_player) { if (g_pip) close_player(); else return; }
	j = (StreamJob *)calloc(1, sizeof(StreamJob));
	strcpy(j->id, it->id);
	j->ok = 1;
	j->s.title = xstrdup(it->title ? it->title : "");
	j->s.dur_ms = g_sv[si].dur_ms;
	saved_path(wp, it->id, 0);
	u = w_to_utf8(wp, -1);
	_snprintf(path, sizeof path, "file:%s", u ? u : "");
	free(u);
	j->s.vurl = xstrdup(path);
	saved_path(wp, it->id, 1);
	u = w_to_utf8(wp, -1);
	_snprintf(path, sizeof path, "file:%s", u ? u : "");
	free(u);
	j->s.aurl = g_sv[si].aitag ? xstrdup(path) : NULL;
	j->s.vsize = g_sv[si].vsize;
	j->s.asize = g_sv[si].asize;
	j->s.vitag = g_sv[si].vitag;
	j->s.aitag = g_sv[si].aitag;
	j->s.w = g_sv[si].w;
	j->s.h = g_sv[si].h;
	strcpy(j->s.client, "saved");
	strcpy(j->s.id, it->id);
	{
		YtItem copy = *it;   /* goes into the watch history too */
		copy.meta = NULL;
		hist_add(&copy);
	}
	on_streams(j);
}

static void item_menu(int idx, int x, int y)
{
	View *v = cur();
	YtItem *it;
	HMENU m;
	int cmd;
	if (idx < 0 || idx >= v->list.n) return;
	it = &v->list.items[idx];
	m = CreatePopupMenu();
	if (resume_find(it->id) >= 0) {
		AppendMenuW(m, MF_STRING, C_PLAY, L"이어서 재생");
		AppendMenuW(m, MF_STRING, C_FROMSTART, L"처음부터 재생");
	} else AppendMenuW(m, MF_STRING, C_PLAY, L"재생");
	if (v->kind == V_HIST) AppendMenuW(m, MF_STRING, C_DELHIST, L"기록에서 삭제");
	if (v->kind == V_SAVED) {
		int si = saved_find(it->id);
		if (si >= 0 && g_sv[si].state == SV_FAIL) AppendMenuW(m, MF_STRING, C_SAVERETRY, L"다시 받기");
		AppendMenuW(m, MF_STRING, C_SAVEDEL, L"저장한 영상 삭제");
	} else if (saved_find(it->id) < 0) AppendMenuW(m, MF_STRING, C_SAVE, L"저장하기 (오프라인)");
	if (it->chid[0]) {
		if (v->kind != V_CHANNEL) AppendMenuW(m, MF_STRING, C_CHANNEL, L"채널 보기");
		if (sub_index(it->chid) >= 0) AppendMenuW(m, MF_STRING, C_UNSUB, L"채널 구독 취소");
		else AppendMenuW(m, MF_STRING, C_SUB, L"채널 구독");
	}
	g_ctx_idx = idx;
	cmd = popup_at(m, x, y, TPM_LEFTALIGN | TPM_TOPALIGN);
	DestroyMenu(m);
	if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
}

static DWORD WINAPI config_thread(LPVOID arg)
{
	NetCtl ctl;
	int r;
	memset(&ctl, 0, sizeof ctl);
	if (!arg) net_time_sync(&ctl);
	r = yt_config_update(&ctl);
	PostMessageW(g_hwnd, WM_APP_CONFIG, (WPARAM)r, (LPARAM)arg);
	return 0;
}

static void start_config_update(int verbose)
{
	HANDLE th = CreateThread(NULL, 0x10000, config_thread, (LPVOID)(LONG_PTR)verbose, THREAD_FLAGS, NULL);
	if (th) CloseHandle(th);
}

/* imports every .csv in the usual folders that contains channel ids
   (the Takeout file may be named subscriptions.csv, 구독정보.csv, ...) */
typedef struct { int added, found, files, scanned; char checked[400]; } ImportScan;

static int name_has(const WCHAR *name, const WCHAR *sub)
{
	int n = (int)wcslen(sub), i;
	for (i = 0; name[i]; i++) if (!_wcsnicmp(name + i, sub, n)) return 1;
	return 0;
}

/* walks the file system (not \\Windows) for *.csv with channel ids, depth-limited */
static void import_scan_dir(const WCHAR *dir, int depth, ImportScan *st)
{
	WCHAR pat[MAX_PATH];
	WIN32_FIND_DATAW fd;
	HANDLE fh;
	if (depth > 4 || st->scanned > 3000 || wcslen(dir) + 3 >= MAX_PATH) return;
	wcscpy(pat, dir);
	wcscat(pat, L"*");
	fh = FindFirstFileW(pat, &fd);
	if (fh == INVALID_HANDLE_VALUE) return;
	do {
		WCHAR path[MAX_PATH];
		WCHAR *dot;
		st->scanned++;
		if (wcslen(dir) + wcslen(fd.cFileName) + 2 >= MAX_PATH) continue;
		wcscpy(path, dir);
		wcscat(path, fd.cFileName);
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
			if (depth == 0 && !_wcsicmp(fd.cFileName, L"Windows")) continue;
			if (fd.cFileName[0] == L'.') continue;
			wcscat(path, L"\\");
			import_scan_dir(path, depth + 1, st);
			continue;
		}
		dot = wcsrchr(fd.cFileName, L'.');
		/* .csv files, or files named like an export even if the extension got lost
		   (e.g. "subscriptions." after a rename on the phone) */
		if ((!dot || _wcsicmp(dot, L".csv")) && !name_has(fd.cFileName, L"subscri") && !name_has(fd.cFileName, L"\uAD6C\uB3C5")) continue;
		if (!_wcsnicmp(fd.cFileName, L"m480tube", 8)) continue;
		if (fd.nFileSizeLow > 2 * 1024 * 1024) continue;
		{
			int f = 0, r = subs_import_file(path, &f);
			char *nm = w_to_utf8(path, -1);
			if (nm && strlen(st->checked) + strlen(nm) + 30 < sizeof st->checked) {
				char one[300];
				_snprintf(one, sizeof one, "\n%s (채널 %d)", nm, f);
				one[sizeof one - 1] = 0;
				strcat(st->checked, one);
			}
			tube_log("import: %s r=%d found=%d", nm ? nm : "?", r, f);
			free(nm);
			if (r >= 0 && f > 0) { st->added += r; st->found += f; st->files++; }
		}
	} while (FindNextFileW(fh, &fd));
	FindClose(fh);
}

static void import_subs(void)
{
	ImportScan st;
	char s[700];
	HCURSOR old = SetCursor(LoadCursor(NULL, IDC_WAIT));
	memset(&st, 0, sizeof st);
	status_set("구독 목록 파일을 찾는 중...");
	import_scan_dir(L"\\", 0, &st);
	SetCursor(old);
	if (!st.files) {
		_snprintf(s, sizeof s, "구독 목록에서 채널을 찾지 못했습니다.\n찾은 .csv 파일:%s", st.checked[0] ? st.checked : "\n(없음)");
		s[sizeof s - 1] = 0;
		msgbox_u8(s, MB_OK);
		status_set("");
		return;
	}
	subs_save();
	if (st.added) _snprintf(s, sizeof s, "채널 %d개를 새로 구독했습니다.\n(전체 구독 %d개)\n\n가져온 채널은 아직 피드에 없습니다.\n구독 관리에서 영상을 받아 볼\n채널만 체크하세요.", st.added, g_nsubs);
	else _snprintf(s, sizeof s, "이미 모두 구독 중입니다.\n(전체 구독 %d개)", g_nsubs);
	msgbox_u8(s, MB_OK);
	g_subs_loaded_once = 0;
	set_tab(1);
	if (st.added) mgr_open();
}

/* ---------------- Japanese input ----------------
   romaji typed into the search box turns into hiragana as you type; a bar of kanji
   candidates (from Google's input tools service) replaces the tab bar while composing */
#define IME_MAXC 10
static char *g_cand[IME_MAXC];
static int g_cand_ml[IME_MAXC];        /* how many composing characters each candidate covers */
static RECT g_cand_rc[IME_MAXC];
static int g_ncand, g_ime_busy, g_ime_commit, g_ime_req;
static WCHAR g_comp_sent[128];         /* composing text the candidates are for */
static WCHAR g_rest_src[64], g_rest_dst[64];   /* look-alikes shown in the box -> real characters */
static int g_nrest;

typedef struct { int id, n; char *cand[IME_MAXC]; int ml[IME_MAXC]; } ImeRes;

static void ime_clear_cands(void)
{
	int i;
	for (i = 0; i < g_ncand; i++) free(g_cand[i]);
	g_ncand = 0;
	g_comp_sent[0] = 0;
	g_ime_req++;
}

static void ime_clear(void)
{
	ime_clear_cands();
	g_ime_commit = 0;
	KillTimer(g_hwnd, TM_IME);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void ime_restore(WCHAR *w)
{
	int i, k;
	for (; *w; w++)
		for (k = 0; k < g_nrest; k++) if (*w == g_rest_dst[k]) { *w = g_rest_src[k]; break; }
	(void)i;
}

/* start of the composing part of t[0..n) */
static int ime_comp_start(const WCHAR *t, int n)
{
	int s = n;
	if (g_ime_commit > n) g_ime_commit = n;
	while (s > g_ime_commit && ime_is_comp(t[s - 1])) s--;
	return s;
}

static void ime_set_text(const WCHAR *t)
{
	int n = (int)wcslen(t);
	g_ime_busy = 1;
	SetWindowTextW(g_edit, t);
	SendMessageW(g_edit, EM_SETSEL, n, n);
	g_ime_busy = 0;
}

static void ime_local_cands(const WCHAR *comp)
{
	WCHAR k[128];
	int n = (int)wcslen(comp);
	ime_clear_cands();
	wcscpy(g_comp_sent, comp);
	g_cand[g_ncand] = w_to_utf8(comp, -1); g_cand_ml[g_ncand++] = n;
	wcscpy(k, comp);
	ime_katakana(k, n);
	if (wcscmp(k, comp)) { g_cand[g_ncand] = w_to_utf8(k, -1); g_cand_ml[g_ncand++] = n; }
}

static void ime_on_change(void)
{
	WCHAR t[300], comp[128];
	int n, s, i, kana = 0;
	DWORD a = 0, b = 0;
	if (!g_ime || g_ime_busy) return;
	n = GetWindowTextW(g_edit, t, 299);
	if (n < 0) n = 0;
	t[n] = 0;
	if (!n) { g_nrest = 0; ime_clear(); return; }
	SendMessageW(g_edit, EM_GETSEL, (WPARAM)&a, (LPARAM)&b);
	if ((int)b != n) return;                       /* only while typing at the end */
	s = ime_comp_start(t, n);
	{
		WCHAR before[300];
		wcscpy(before, t);
		n = ime_romaji(t, n, s);
		if (wcscmp(before, t)) ime_set_text(t);
	}
	for (i = s; i < n && i - s < 120; i++) { comp[i - s] = t[i]; if (t[i] >= 0x3041 && t[i] <= 0x30FF) kana = 1; }
	comp[i - s] = 0;
	if (!kana) { if (g_ncand) { ime_clear_cands(); InvalidateRect(g_hwnd, NULL, FALSE); } return; }
	{
		WCHAR f[128];
		wcscpy(f, comp);
		ime_finish(f, (int)wcslen(f));
		if (!wcscmp(f, g_comp_sent)) return;
		ime_local_cands(f);
	}
	SetTimer(g_hwnd, TM_IME, 350, NULL);           /* ask for kanji once typing pauses */
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static DWORD WINAPI ime_thread(LPVOID arg)
{
	ImeRes *r = (ImeRes *)arg;
	char *u = (char *)r->cand[0], *q = url_encode(u), url[900];
	HttpResp hr;
	NetCtl ctl;
	r->cand[0] = NULL;
	memset(&hr, 0, sizeof hr);
	memset(&ctl, 0, sizeof ctl);
	_snprintf(url, sizeof url, "https://inputtools.google.com/request?text=%s&itc=ja-t-i0-und&num=8&cp=0&cs=1&ie=utf-8&oe=utf-8&app=m480tube", q ? q : "");
	url[sizeof url - 1] = 0;
	free(q);
	free(u);
	if (http_request(url, "GET", NULL, 0, NULL, NULL, &hr, &ctl, 64 * 1024) && hr.status == 200) {
		JDoc *d = json_parse(hr.body.p, hr.body.len);
		JNode *root = d ? json_root(d) : NULL;
		const char *ok = jstr(jidx(root, 0));
		JNode *seg = jidx(jidx(root, 1), 0), *cl = jidx(seg, 1), *ml = jpath(seg, "3.matched_length");
		int i;
		if (ok && !strcmp(ok, "SUCCESS"))
			for (i = 0; i < IME_MAXC && jidx(cl, i); i++) {
				const char *c = jstr(jidx(cl, i));
				if (!c || !c[0]) continue;
				r->cand[r->n] = xstrdup(c);
				r->ml[r->n] = ml ? (int)jnum(jidx(ml, i), -1) : -1;
				r->n++;
			}
		if (d) json_free(d);
	} else tube_log("ime: request failed (%d) %s", hr.status, hr.err);
	http_resp_free(&hr);
	PostMessageW(g_hwnd, WM_APP_IME, 0, (LPARAM)r);
	return 0;
}

static void ime_fetch(void)
{
	ImeRes *r;
	HANDLE th;
	if (!g_ime || !g_comp_sent[0]) return;
	r = (ImeRes *)calloc(1, sizeof(ImeRes));
	r->id = g_ime_req;
	r->cand[0] = w_to_utf8(g_comp_sent, -1);
	th = CreateThread(NULL, 0, ime_thread, r, 0, NULL);
	if (th) CloseHandle(th); else { free(r->cand[0]); free(r); }
}

static void ime_result(ImeRes *r)
{
	int i;
	if (r->id == g_ime_req && g_ime && r->n) {
		int full = (int)wcslen(g_comp_sent);
		WCHAR keep[128];
		wcscpy(keep, g_comp_sent);
		for (i = 0; i < g_ncand; i++) free(g_cand[i]);
		g_ncand = 0;
		for (i = 0; i < r->n && g_ncand < IME_MAXC; i++) {
			g_cand[g_ncand] = r->cand[i];
			g_cand_ml[g_ncand] = (r->ml[i] > 0 && r->ml[i] <= full) ? r->ml[i] : full;
			g_ncand++;
			r->cand[i] = NULL;
		}
		wcscpy(g_comp_sent, keep);
		InvalidateRect(g_hwnd, NULL, FALSE);
	}
	for (i = 0; i < r->n; i++) free(r->cand[i]);
	free(r);
}

/* put candidate i in place of the composing text it covers */
static void ime_pick(int i)
{
	WCHAR t[300], *cw, out[300];
	int n, s, ml, k, o;
	if (i < 0 || i >= g_ncand) return;
	n = GetWindowTextW(g_edit, t, 299);
	if (n < 0) n = 0;
	t[n] = 0;
	n = ime_finish(t, n);
	s = ime_comp_start(t, n);
	ml = g_cand_ml[i];
	if (s + ml > n) ml = n - s;
	cw = utf8_to_w(g_cand[i], -1, NULL);
	if (!cw) return;
	/* the box can't draw some kanji: show a look-alike, remember the real one for searching */
	for (k = 0; cw[k]; k++) {
		WCHAR m = glyph_map(cw[k]);
		if (m && m != cw[k] && g_nrest < 64) {
			int j;
			for (j = 0; j < g_nrest && g_rest_dst[j] != m; j++) ;
			if (j == g_nrest) { g_rest_src[g_nrest] = cw[k]; g_rest_dst[g_nrest++] = m; }
			cw[k] = m;
		}
	}
	o = 0;
	for (k = 0; k < s && o < 290; k++) out[o++] = t[k];
	for (k = 0; cw[k] && o < 290; k++) out[o++] = cw[k];
	g_ime_commit = o;
	for (k = s + ml; k < n && o < 298; k++) out[o++] = t[k];
	out[o] = 0;
	free(cw);
	ime_clear_cands();
	ime_set_text(out);
	SetFocus(g_edit);
	/* something left to convert? */
	if (g_ime_commit < o) ime_on_change();
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void ime_toggle(void)
{
	g_ime = !g_ime;
	ime_clear();
	settings_save();
	status_set(g_ime ? "일본어 입력: 영문 자판으로 로마자를 치세요 (sakura -> さくら), 위 줄에서 한자 고르기"
	                 : "일본어 입력 끔");
	SetFocus(g_edit);
	InvalidateRect(g_hwnd, NULL, FALSE);
}

/* the candidate bar, drawn over the tab bar while composing */
static void ime_paint(HDC dc, int w)
{
	int i, x = 2, y0 = g_topbar, y1 = g_topbar + g_tabbar;
	if (!g_ime || !g_ncand) return;
	fill(dc, 0, y0, w, y1, T->editbg);
	fill(dc, 0, y1 - 1, w, y1, T->barbtn);
	SelectObject(dc, g_fontb);
	SetBkMode(dc, TRANSPARENT);
	for (i = 0; i < g_ncand; i++) {
		WCHAR *cw = utf8_to_w(g_cand[i], -1, NULL);
		SIZE sz;
		int bw;
		SetRectEmpty(&g_cand_rc[i]);
		if (!cw) continue;
		glyph_fix(cw);
		GetTextExtentPoint32W(dc, cw, (int)wcslen(cw), &sz);
		bw = sz.cx + 14;
		if (x + bw > w - 2) { free(cw); break; }
		SetRect(&g_cand_rc[i], x, y0 + 2, x + bw, y1 - 3);
		fill(dc, x, y0 + 2, x + bw, y1 - 3, i == 0 ? T->barbtn : T->ph);
		SetTextColor(dc, i == 0 ? RGB(255, 255, 255) : T->fg);
		DrawTextW(dc, cw, -1, &g_cand_rc[i], DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
		free(cw);
		x += bw + 3;
	}
}

/* ---------------- input ---------------- */
static LRESULT CALLBACK edit_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	if (m == WM_KEYDOWN && w == VK_RETURN) { do_search_from_edit(); return 0; }
	if (m == WM_CHAR && (w == '\r' || w == '\n')) return 0;
	if (m == WM_SETFOCUS) sip_show(1);
	return CallWindowProcW(g_edit_proc, h, m, w, l);
}

static void maybe_load_more(void)
{
	View *v = cur();
	if (!v->list.cont || v->busy || v->busy_more) return;
	if (v->scroll + list_height() < content_height(v) - ROW_H) return;
	if (v->kind == V_SEARCH) start_search(NULL, 1);
	else if (v->kind == V_CHANNEL) load_channel(v, 1);
}

/* ---------------- Shorts in the subscription feed ----------------
   the feed doesn't say which uploads are Shorts: once a filter is picked on the
   subscription tab, ask youtube.com/shorts/ID about each unknown video, newest
   first, one at a time; the answers are kept in the feed file */
static HANDLE g_shorts_ev;
typedef struct { char id[16]; int res; } ShortsRes;

static DWORD WINAPI shorts_thread(LPVOID arg)
{
	(void)arg;
	while (!g_quit) {
		char id[16];
		int i, best = -1;
		long bp = 0;
		ShortsRes *r;
		NetCtl ctl;
		if (g_player_busy || !g_vsubs.filt) { WaitForSingleObject(g_shorts_ev, 2000); continue; }
		id[0] = 0;
		EnterCriticalSection(&g_lcs);
		for (i = 0; i < g_vsubs.list.n + g_vsubs.hid.n; i++) {
			YtItem *it = i < g_vsubs.list.n ? &g_vsubs.list.items[i] : &g_vsubs.hid.items[i - g_vsubs.list.n];
			if (!it->shorts && (best < 0 || it->pub > bp)) { best = i; bp = it->pub; strcpy(id, it->id); }
		}
		LeaveCriticalSection(&g_lcs);
		if (!id[0]) { WaitForSingleObject(g_shorts_ev, 5000); continue; }
		memset(&ctl, 0, sizeof ctl);
		r = (ShortsRes *)calloc(1, sizeof(ShortsRes));
		strcpy(r->id, id);
		r->res = yt_is_shorts(id, &ctl);
		if (!r->res) { tube_log("shorts check failed for %s", id); r->res = 1; Sleep(3000); }
		PostMessageW(g_hwnd, WM_APP_SHORTS, 0, (LPARAM)r);
		Sleep(400);      /* gently: bursts trigger YouTube's bot check */
	}
	return 0;
}

static void on_shorts_res(ShortsRes *r)
{
	static int unsaved;
	int i, left = 0;
	EnterCriticalSection(&g_lcs);
	for (i = 0; i < g_vsubs.list.n + g_vsubs.hid.n; i++) {
		YtItem *it = i < g_vsubs.list.n ? &g_vsubs.list.items[i] : &g_vsubs.hid.items[i - g_vsubs.list.n];
		if (!strcmp(it->id, r->id)) it->shorts = r->res;
		if (!it->shorts) left++;
	}
	if (g_vsubs.filt) { view_unfilter(&g_vsubs); view_refilter(&g_vsubs); }
	LeaveCriticalSection(&g_lcs);
	if (++unsaved >= 15 || !left) { unsaved = 0; feed_save(); }
	if (cur() == &g_vsubs) {
		char s[120];
		if (left) _snprintf(s, sizeof s, "쇼츠인지 확인하는 중... (남은 영상 %d개)", left);
		else _snprintf(s, sizeof s, "%s %d개", g_vsubs.filt == 2 ? "쇼츠" : "일반 영상", g_vsubs.list.n);
		s[sizeof s - 1] = 0;
		status_set(s);
		clamp_scroll();
		list_invalidate();
	}
	free(r);
}

/* [전체] [일반] [쇼츠] on the search / subscription tabs */
static void set_filter(View *v, int f)
{
	char s[120];
	if (v->filt == f) { scroll_top(); return; }
	EnterCriticalSection(&g_lcs);
	view_unfilter(v);
	v->filt = f;
	view_refilter(v);
	LeaveCriticalSection(&g_lcs);
	v->auto_more = 0;
	v->scroll = 0;
	clamp_scroll();
	if (v->kind == V_SUBS && f) {
		int i, left = 0;
		for (i = 0; i < v->list.n + v->hid.n; i++)
			if (!(i < v->list.n ? v->list.items[i].shorts : v->hid.items[i - v->list.n].shorts)) left++;
		if (left) {
			_snprintf(s, sizeof s, "쇼츠인지 확인하는 중... (남은 영상 %d개)", left);
			SetEvent(g_shorts_ev);
		} else _snprintf(s, sizeof s, "%s %d개", f == 2 ? "쇼츠" : "일반 영상", v->list.n);
	} else _snprintf(s, sizeof s, "%s %d개", f == 2 ? "쇼츠" : f == 1 ? "일반 영상" : "영상", v->list.n);
	s[sizeof s - 1] = 0;
	status_set(s);
	if (f && v->kind == V_SEARCH && v->list.cont) { v->auto_more++; maybe_load_more(); }
	InvalidateRect(g_hwnd, NULL, FALSE);
}

/* ---------------- subscription manager ---------------- */
static int cmp_name(const void *a, const void *b)
{
	const YtItem *x = (const YtItem *)a, *y = (const YtItem *)b;
	return _stricmp(x->title ? x->title : "", y->title ? y->title : "");
}

static void mgr_build(void)
{
	View *v = &g_vmgr;
	int i;
	EnterCriticalSection(&g_lcs);
	yt_list_free(&v->list);
	v->kind = V_MGR;
	if (g_nsubs) {
		v->list.items = (YtItem *)calloc(g_nsubs, sizeof(YtItem));
		for (i = 0; i < g_nsubs; i++) {
			YtItem *it = &v->list.items[v->list.n++];
			strcpy(it->chid, g_subs[i].chid);
			it->title = xstrdup(g_subs[i].name ? g_subs[i].name : g_subs[i].chid);
		}
		qsort(v->list.items, v->list.n, sizeof(YtItem), cmp_name);
	}
	strcpy(v->msg, "구독한 채널이 없습니다.\n\n메뉴 > '구독 목록 가져오기'로\n유튜브 구독 목록을 옮겨 오거나\n채널에서 [구독]을 누르세요.");
	LeaveCriticalSection(&g_lcs);
	clamp_scroll();
}

static int g_mgr_changed;

static void mgr_open(void)
{
	g_mgr_changed = 0;
	g_vmgr.scroll = 0;
	g_mgr = 1;
	mgr_build();
	status_set("체크한 채널의 새 영상만 구독 탭에 나옵니다");
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void mgr_close(void)
{
	int i, k = 0, changed = g_mgr_changed;
	if (!g_mgr) return;
	g_mgr = 0;
	EnterCriticalSection(&g_lcs);
	yt_list_free(&g_vmgr.list);
	/* drop videos of channels taken out of the feed */
	view_unfilter(&g_vsubs);
	for (i = 0; i < g_vsubs.list.n; i++) {
		int si = sub_index(g_vsubs.list.items[i].chid);
		if (si < 0 || !g_subs[si].feed) { free_item(&g_vsubs.list.items[i]); changed = 1; }
		else g_vsubs.list.items[k++] = g_vsubs.list.items[i];
	}
	g_vsubs.list.n = k;
	view_refilter(&g_vsubs);
	LeaveCriticalSection(&g_lcs);
	subs_save();
	if (changed) {
		feed_save();
		g_vsubs.scroll = 0;
		g_subs_loaded_once = 0;
		g_tab = 1;
		clamp_scroll();
		refresh_subs();
	} else status_set("");
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void mgr_set_all(int on)
{
	int i;
	for (i = 0; i < g_nsubs; i++) {
		/* channels newly put in the feed are fetched right away */
		if (on && !g_subs[i].feed) g_subs[i].fetched = 0;
		if (g_subs[i].feed != on) g_mgr_changed = 1;
		g_subs[i].feed = on;
	}
	status_set(on ? "모든 채널을 피드에 넣었습니다" : "모든 채널을 피드에서 뺐습니다");
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void mgr_toggle(int idx)
{
	int si;
	if (idx < 0 || idx >= g_vmgr.list.n) return;
	si = sub_index(g_vmgr.list.items[idx].chid);
	if (si < 0) return;
	g_subs[si].feed = !g_subs[si].feed;
	if (g_subs[si].feed) g_subs[si].fetched = 0;
	g_mgr_changed = 1;
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void mgr_item_menu(int idx, int x, int y)
{
	HMENU m;
	int cmd, si;
	if (idx < 0 || idx >= g_vmgr.list.n) return;
	si = sub_index(g_vmgr.list.items[idx].chid);
	if (si < 0) return;
	m = CreatePopupMenu();
	AppendMenuW(m, MF_STRING, C_PLAY, g_subs[si].feed ? L"피드에서 빼기" : L"피드에 넣기");
	AppendMenuW(m, MF_STRING, C_CHANNEL, L"채널 보기");
	AppendMenuW(m, MF_STRING, C_MGR_UNSUB, L"구독 취소");
	g_ctx_idx = idx;
	cmd = popup_at(m, x, y, TPM_LEFTALIGN | TPM_TOPALIGN);
	DestroyMenu(m);
	if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
}

/* ---------------- sorting menu ---------------- */
static void sort_menu(int x, int y)
{
	View *v = cur();
	HMENU m = CreatePopupMenu();
	int cmd, i;
	for (i = 0; i < 6; i++) {
		WCHAR wl[40];
		const char *nm = sort_name(i);
		if (i == 0) nm = v->kind == V_SUBS ? "기본순 (새 영상 먼저)" : v->kind == V_HIST ? "기본순 (최근 본 순)" : v->kind == V_SAVED ? "기본순 (저장한 순)" : "기본순 (유튜브 순서)";
		MultiByteToWideChar(CP_UTF8, 0, nm, -1, wl, 40);
		AppendMenuW(m, MF_STRING | (v->sort == i ? MF_CHECKED : 0), M_SORT0 + i, wl);
	}
	cmd = popup_at(m, x, y, TPM_RIGHTALIGN | TPM_TOPALIGN);
	DestroyMenu(m);
	if (cmd) PostMessageW(g_hwnd, WM_COMMAND, cmd, 0);
}

static void set_sort(int s)
{
	View *v = cur();
	char msg[80];
	if (v->kind == V_MGR) return;
	v->sort = s;
	EnterCriticalSection(&g_lcs);
	g_sortv = v;
	if (v->list.n > 1) qsort(v->list.items, v->list.n, sizeof(YtItem), cmp_sort);
	LeaveCriticalSection(&g_lcs);
	_snprintf(msg, sizeof msg, "정렬: %s%s", sort_name(s),
		(s && v->list.cont) ? " (불러온 영상 안에서)" : "");
	msg[sizeof msg - 1] = 0;
	status_set(msg);
	scroll_top();
	InvalidateRect(g_hwnd, NULL, FALSE);
}

static void activate_item(int idx, int on_channel)
{
	View *v = cur();
	if (v->kind == V_MGR) { mgr_toggle(idx); return; }
	if (v->kind == V_SAVED && idx >= 0 && idx < v->list.n) { saved_play(idx); return; }
	if (idx == v->list.n) {
		if (v->kind == V_SEARCH) start_search(NULL, 1);
		else if (v->kind == V_CHANNEL) load_channel(v, 1);
		return;
	}
	if (idx < 0 || idx >= v->list.n) return;
	if (on_channel && v->kind != V_CHANNEL && v->list.items[idx].chid[0]) {
		YtItem *it = &v->list.items[idx];
		open_channel(it->chid, it->channel);
		return;
	}
	open_video(idx);
}

static LRESULT CALLBACK main_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
	switch (m) {
	case WM_CREATE:
		g_hwnd = h;
		g_edit = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | WS_VISIBLE | WS_BORDER | ES_AUTOHSCROLL, 0, 0, 10, 10, h, (HMENU)ID_EDIT, g_inst, NULL);
		g_edit_proc = (WNDPROC)SetWindowLongW(g_edit, GWL_WNDPROC, (LONG)edit_proc);
		SendMessageW(g_edit, WM_SETFONT, (WPARAM)g_font, TRUE);
		return 0;
	case WM_CTLCOLOREDIT:
		SetTextColor((HDC)w, T->editfg);
		SetBkColor((HDC)w, T->editbg);
		return (LRESULT)g_editbr;
	case WM_SIZE:
		layout_children();
		if (g_grid) set_thumb_size();
		InvalidateRect(h, NULL, FALSE);
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT: {
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(h, &ps);
		paint_main(dc);
		EndPaint(h, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN: {
		int x = (short)LOWORD(l), y = (short)HIWORD(l);
		RECT cr, a, b, c, d;
		POINT pt;
		GetClientRect(h, &cr);
		pt.x = x; pt.y = y;
		if (y >= cr.bottom - g_nav_h) {
			/* bottom navigation; tapping the tab you are on jumps back to the top */
			RECT nr[3];
			int k;
			nav_rects(cr.right, cr.bottom, nr);
			for (k = 0; k < 3; k++)
				if (PtInRect(&nr[k], pt)) {
					int t = g_nav_tab[k];
					if (t == g_tab && !g_nchan && !g_mgr) scroll_top(); else set_tab(t);
					if (t == 0) { SetFocus(g_edit); sip_show(1); }
				}
			return 0;
		}
		if (y >= cr.bottom - g_nav_h - g_status_h) return 0;
		if (g_ime && g_ncand && y >= g_topbar && y < g_topbar + g_tabbar) {
			int i;
			for (i = 0; i < g_ncand; i++) if (PtInRect(&g_cand_rc[i], pt)) { ime_pick(i); break; }
			return 0;
		}
		if (y < content_top()) {
			View *v = cur();
			tab_rects(cr.right, &a, &b, &c, &d);
			if (y < g_topbar) {
				if (v->kind == V_MGR) {
					if (PtInRect(&a, pt)) mgr_close();
					else if (PtInRect(&c, pt)) mgr_set_all(1);
					else if (PtInRect(&d, pt)) mgr_set_all(0);
					else if (PtInRect(&b, pt)) scroll_top();
				} else if (v->kind == V_CHANNEL) {
					if (PtInRect(&a, pt)) go_back();
					else if (PtInRect(&c, pt)) toggle_sub(v->chid, v->title);
					else if (PtInRect(&b, pt)) scroll_top();   /* tap the channel name: back to the top */
				} else {
					if (PtInRect(&d, pt)) show_menu();
					else if (PtInRect(&c, pt)) {
						if (v->kind == V_SEARCH) do_search_from_edit();
						else { set_tab(0); SetFocus(g_edit); sip_show(1); }
					} else if (PtInRect(&b, pt)) {
						if (v->kind == V_SEARCH) ime_toggle();
						else if (v->kind == V_SUBS) refresh_subs();
					} else if (v->kind != V_SEARCH) scroll_top();   /* tap the logo: back to the top */
				}
				return 0;
			}
			if (has_subrow(v)) {
				RECT r3[3], sr;
				int k;
				sub_rects(cr.right, r3, &sr);
				for (k = 0; k < 3; k++)
					if (PtInRect(&r3[k], pt)) {
						if (v->kind == V_CHANNEL) chan_set_tab(v, k);
						else if (v->kind == V_HIST || v->kind == V_SAVED) { if (g_hsub == k) scroll_top(); else { g_hsub = k; clamp_scroll(); InvalidateRect(h, NULL, FALSE); } }
						else set_filter(v, k);
					}
				if (PtInRect(&sr, pt)) sort_menu(sr.right, sr.bottom);
				{
					/* layout switch: list -> grid -> big cards -> list */
					RECT lr;
					lay_rect(cr.right, &lr);
					if (!IsRectEmpty(&lr) && PtInRect(&lr, pt)) {
						static const int next_cmd[3] = { M_GRID, M_CARD, M_LIST };
						SendMessageW(h, WM_COMMAND, next_cmd[g_grid < 0 || g_grid > 2 ? 0 : g_grid], 0);
						status_set(g_grid == 1 ? "격자로 보기" : g_grid == 2 ? "큰 카드로 보기" : "목록으로 보기");
					}
				}
			}
			return 0;
		}
		SetFocus(h);
		sip_show(0);
		/* a touch that stops a moving list only stops it */
		g_nofire = g_vel != 0;
		KillTimer(h, TM_KINETIC);
		g_vel = 0;
		{
			View *v = cur();
			int lh = list_height(), chh = content_height(v);
			if (chh > lh && lh > 2 * SB_BS + 3 * SB_GAP && y >= content_top()) {
				RECT up, dn;
				POINT lp;
				lp.x = x; lp.y = y - content_top();
				sb_rects(cr.right, lh, &up, &dn);
				InflateRect(&up, 4, 3);
				InflateRect(&dn, 4, 3);
				if (PtInRect(&up, lp) || PtInRect(&dn, lp)) {
					g_sbdrag = PtInRect(&up, lp) ? 1 : 2;
					g_down = 0;
					g_pressed = -1;
					SetCapture(h);
					g_sbt0 = GetTickCount();
					sb_step(g_sbdrag == 1 ? -1 : 1);
					SetTimer(h, TM_SBREP, 25, NULL);    /* scrolls smoothly while held */
					list_invalidate();
					return 0;
				}
			}
		}
		g_down = 1;
		g_dragging = 0;
		g_down_x = x;
		g_down_y = g_last_y = y;
		g_last_t = GetTickCount();
		g_down_scroll = cur()->scroll;
		g_pressed = g_nofire ? -1 : item_at(x, y, &g_pressed_ch);
		SetCapture(h);
		if (!g_nofire) SetTimer(h, TM_HOLD, 650, NULL);
		list_invalidate();
		return 0;
	}
	case WM_MOUSEMOVE:
		if (g_sbdrag) return 0;
		if (g_down) {
			int x = (short)LOWORD(l), y = (short)HIWORD(l);
			DWORD t = GetTickCount();
			/* any real movement means scrolling, never a tap */
			if (!g_dragging && (abs(y - g_down_y) > 6 || abs(x - g_down_x) > 10)) { g_dragging = 1; g_pressed = -1; KillTimer(h, TM_HOLD); }
			if (g_dragging) {
				int dt = (int)(t - g_last_t);
				if (dt > 0) g_vel = (g_last_y - y) * 16 * 25 / dt;
				cur()->scroll = g_down_scroll + (g_down_y - y);
				clamp_scroll();
				g_last_y = y;
				g_last_t = t;
				list_invalidate();
			}
		}
		return 0;
	case WM_LBUTTONUP:
		KillTimer(h, TM_HOLD);
		if (g_sbdrag) {
			int dir = g_sbdrag == 1 ? -1 : 1;
			g_sbdrag = 0;
			KillTimer(h, TM_SBREP);
			ReleaseCapture();
			/* a quick tap glides about a third of a screen; a hold stops right where let go */
			if (GetTickCount() - g_sbt0 < 220) {
				g_vel = dir * (list_height() / 3) * 16 * 7 / 100;
				SetTimer(h, TM_KINETIC, 25, NULL);
			}
			maybe_load_more();
			list_invalidate();
			return 0;
		}
		if (g_down) {
			int x = (short)LOWORD(l), y = (short)HIWORD(l);
			g_down = 0;
			ReleaseCapture();
			if (!g_dragging) {
				int ch, idx = item_at(x, y, &ch);
				if (idx >= 0 && idx == g_pressed && !g_nofire) { g_pressed = -1; activate_item(idx, ch); }
			} else if (abs(g_vel) > 24 && GetTickCount() - g_last_t < 100) {
				SetTimer(h, TM_KINETIC, 25, NULL);
			} else maybe_load_more();
			g_pressed = -1;
			list_invalidate();
		}
		return 0;
	case WM_TIMER:
		if (w == TM_IME) { KillTimer(h, TM_IME); ime_fetch(); return 0; }
		if (w == TM_SBREP) {
			if (!g_sbdrag) { KillTimer(h, TM_SBREP); return 0; }
			sb_step(g_sbdrag == 1 ? -1 : 1);
			return 0;
		}
		if (w == TM_KINETIC) {
			View *v = cur();
			int before = v->scroll;
			v->scroll += g_vel / 16;
			clamp_scroll();
			g_vel = g_vel * 93 / 100;
			list_invalidate();
			if (v->scroll == before || abs(g_vel) < 16) { KillTimer(h, TM_KINETIC); g_vel = 0; maybe_load_more(); }
		} else if (w == TM_HOLD) {
			KillTimer(h, TM_HOLD);
			if (g_down && !g_dragging && g_pressed >= 0 && g_pressed < cur()->list.n) {
				int idx = g_pressed;
				g_down = 0;
				ReleaseCapture();
				list_invalidate();
				if (cur()->kind == V_MGR) mgr_item_menu(idx, g_down_x, g_down_y);
				else item_menu(idx, g_down_x, g_down_y);
				g_pressed = -1;
				list_invalidate();
			}
		}
		return 0;
	case WM_KEYDOWN: {
		View *v = cur();
		int step = v->kind == V_MGR ? MGR_H : g_grid ? 140 : ROW_H;
		if (w == VK_DOWN) { v->scroll += step; clamp_scroll(); list_invalidate(); maybe_load_more(); }
		else if (w == VK_UP) { v->scroll -= step; clamp_scroll(); list_invalidate(); }
		else if (w == VK_ESCAPE || w == VK_BACK) go_back();
		else if (w == VK_RETURN && v->kind == V_MGR) mgr_toggle(v->scroll / MGR_H);
		else if (w == VK_RETURN) {
			int idx = g_grid ? 0 : v->scroll / ROW_H;
			if (g_grid) { int cw, tw, th, ch; grid_geom(client_w(), &cw, &tw, &th, &ch); idx = (v->scroll / ch) * grid_cols(); }
			if (idx < v->list.n) open_video(idx);
		}
		return 0;
	}
	case WM_COMMAND:
		if (LOWORD(w) == ID_EDIT) {
			if (HIWORD(w) == EN_CHANGE) ime_on_change();
			return 0;
		}
		switch (LOWORD(w)) {
		case M_Q240: g_quality = 0; settings_save(); return 0;
		case M_Q144: g_quality = 1; settings_save(); return 0;
		case M_Q360: g_quality = 2; settings_save(); return 0;
		case M_ORI_P: g_start_ori = ORI_PORTRAIT; settings_save(); return 0;
		case M_ORI_L: g_start_ori = ORI_LAND_LEFT; settings_save(); return 0;
		case M_STATS: g_stats = !g_stats; settings_save(); return 0;
		case M_LIST: case M_GRID: case M_CARD: {
			View *v = cur();
			int ng = LOWORD(w) == M_GRID ? 1 : LOWORD(w) == M_CARD ? 2 : 0;
			if (ng != g_grid) {
				/* keep roughly the same item at the top */
				int cw, tw, th, ch, idx;
				grid_geom(client_w(), &cw, &tw, &th, &ch);
				idx = g_grid ? (v->scroll / ch) * grid_cols() : v->scroll / ROW_H;
				g_grid = ng;
				set_thumb_size();
				grid_geom(client_w(), &cw, &tw, &th, &ch);
				v->scroll = g_grid ? (idx / grid_cols()) * ch : idx * ROW_H;
				clamp_scroll();
				settings_save();
				InvalidateRect(h, NULL, FALSE);
			}
			return 0;
		}
		case M_DARK: g_dark = !g_dark; settings_save(); apply_theme(); return 0;
		case M_IMPORT: import_subs(); return 0;
		case M_UPDATE: status_set("설정을 받는 중..."); start_config_update(1); return 0;
		case M_SELFTEST: {
			char r[300];
			player_selftest(r, sizeof r);
			msgbox_u8(r, MB_OK);
			return 0;
		}
		case M_ABOUT:
			msgbox_u8("M480Tube " VERSION "\nSCH-M480용 유튜브 뷰어\n\n채널 이름을 누르면 채널로,\n영상을 길게 누르면 메뉴가 나옵니다.", MB_OK);
			return 0;
		case M_EXIT: DestroyWindow(h); return 0;
		case M_SORT0: case M_SORT1: case M_SORT2: case M_SORT3: case M_SORT4: case M_SORT5:
			set_sort(LOWORD(w) - M_SORT0);
			return 0;
		case M_SUBMGR:
			set_tab(1);
			mgr_open();
			return 0;
		case C_MGR_UNSUB:
			if (cur() == &g_vmgr && g_ctx_idx >= 0 && g_ctx_idx < g_vmgr.list.n) {
				char chid[32], *name = xstrdup(g_vmgr.list.items[g_ctx_idx].title);
				strcpy(chid, g_vmgr.list.items[g_ctx_idx].chid);
				toggle_sub(chid, name);
				free(name);
				g_mgr_changed = 1;
				mgr_build();
				InvalidateRect(h, NULL, FALSE);
			}
			return 0;
		case C_FROMSTART:
			open_video_ex(g_ctx_idx, 1);
			return 0;
		case C_PLAY:
			if (cur() == &g_vmgr) { mgr_toggle(g_ctx_idx); return 0; }
			open_video(g_ctx_idx);
			return 0;
		case C_SAVE:
			if (g_ctx_idx >= 0 && g_ctx_idx < cur()->list.n) saved_add(&cur()->list.items[g_ctx_idx]);
			return 0;
		case C_SAVEDEL:
			if (cur() == &g_vsaved && g_ctx_idx >= 0 && g_ctx_idx < g_vsaved.list.n) {
				char id[16];
				strcpy(id, g_vsaved.list.items[g_ctx_idx].id);
				if (MessageBoxW(h, L"저장한 영상 파일을 지울까요?", APPNAME, MB_YESNO | MB_ICONQUESTION) == IDYES) saved_delete(id);
			}
			return 0;
		case C_SAVERETRY:
			if (cur() == &g_vsaved && g_ctx_idx >= 0 && g_ctx_idx < g_vsaved.list.n) {
				int si = saved_find(g_vsaved.list.items[g_ctx_idx].id);
				if (si >= 0) { g_sv[si].state = SV_QUEUED; g_sv[si].tries = 0; saved_save(); saved_refresh_item(si); SetEvent(g_dl_ev); }
			}
			return 0;
		case C_DELHIST:
			if (cur() == &g_vhist) { hist_remove(g_ctx_idx); clamp_scroll(); InvalidateRect(h, NULL, FALSE); }
			return 0;
		case M_CLEARHIST:
			if (MessageBoxW(h, L"시청 기록을 모두 지울까요?", APPNAME, MB_YESNO | MB_ICONQUESTION) == IDYES) {
				EnterCriticalSection(&g_lcs);
				yt_list_free(&g_vhist.list);
				g_vhist.scroll = 0;
				LeaveCriticalSection(&g_lcs);
				hist_save();
				InvalidateRect(h, NULL, FALSE);
			}
			return 0;
		case C_CHANNEL: case C_SUB: case C_UNSUB: {
			View *v = cur();
			if (g_ctx_idx >= 0 && g_ctx_idx < v->list.n) {
				YtItem *it = &v->list.items[g_ctx_idx];
				char chid[32], *name = xstrdup(it->channel ? it->channel : "");
				strcpy(chid, it->chid);
				if (v->kind == V_MGR) { free(name); name = xstrdup(it->title ? it->title : ""); }
				if (LOWORD(w) == C_CHANNEL) open_channel(chid, name[0] ? name : NULL);
				else toggle_sub(chid, (v->kind == V_CHANNEL && v->title) ? v->title : name);
				free(name);
			}
			return 0;
		}
		}
		break;
	case WM_APP_JOB:
		on_job((Job *)l);
		return 0;
	case WM_APP_IME:
		ime_result((ImeRes *)l);
		return 0;
	case WM_APP_SHORTS:
		on_shorts_res((ShortsRes *)l);
		return 0;
	case WM_APP_DL:
		on_dl_progress((int)w);
		return 0;
	case WM_APP_PART:
		on_feed_part((FeedPart *)l);
		return 0;
	case WM_APP_PROGRESS: {
		char s[80];
		if (cur() == &g_vsubs) {
			_snprintf(s, sizeof s, "구독 피드를 불러오는 중... %d/%d", (int)w, (int)l);
			status_set(s);
		}
		return 0;
	}
	case WM_APP_THUMB:
		list_invalidate();
		return 0;
	case WM_APP_STREAMS:
		on_streams((StreamJob *)l);
		return 0;
	case WM_APP_CONFIG:
		if (l) status_set(w ? "새 연결 설정을 적용했습니다" : "이미 최신 설정입니다 (또는 받기 실패)");
		else if (g_tune.notice[0]) status_set(g_tune.notice);
		return 0;
	case WM_SETTINGCHANGE:
		if (w == 224 || w == SPI_SETWORKAREA) fit_window();
		break;
	case WM_ACTIVATE:
		if (LOWORD(w) != WA_INACTIVE) fit_window();
		break;
	case WM_CLOSE:
		DestroyWindow(h);
		return 0;
	case WM_DESTROY:
		close_player();
		feed_save();
		g_quit = 1;
		SetEvent(g_thumb_ev);
		SetEvent(g_shorts_ev);
		g_dl_abort = 1;
		SetEvent(g_dl_ev);
		settings_save();
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

#ifndef _WIN32_WCE
/* desktop test mode, see README in the repo history */
static char *g_script;
static DWORD g_script_t0;

static void dump_bmp(const char *fn, const unsigned short *bits, int w, int h, int stride)
{
	FILE *f = fopen(fn, "wb");
	BITMAPFILEHEADER fh;
	struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
	int yy;
	if (!f) return;
	memset(&fh, 0, sizeof fh); memset(&bi, 0, sizeof bi);
	fh.bfType = 0x4D42; fh.bfOffBits = sizeof fh + sizeof bi;
	fh.bfSize = fh.bfOffBits + stride * 2 * h;
	bi.h.biSize = sizeof(BITMAPINFOHEADER); bi.h.biWidth = w; bi.h.biHeight = -h;
	bi.h.biPlanes = 1; bi.h.biBitCount = 16; bi.h.biCompression = BI_BITFIELDS;
	bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
	fwrite(&fh, sizeof fh, 1, f); fwrite(&bi, sizeof bi, 1, f);
	for (yy = 0; yy < h; yy++) fwrite(bits + yy * stride, 2, stride, f);
	fclose(f);
}

static void shot_window(const char *fn)
{
	/* render the whole main window into a DIB */
	RECT cr;
	HDC dc, mdc;
	HBITMAP bm, old;
	unsigned short *bits;
	struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
	GetClientRect(g_hwnd, &cr);
	memset(&bi, 0, sizeof bi);
	bi.h.biSize = sizeof(BITMAPINFOHEADER); bi.h.biWidth = cr.right; bi.h.biHeight = -cr.bottom;
	bi.h.biPlanes = 1; bi.h.biBitCount = 16; bi.h.biCompression = BI_BITFIELDS;
	bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
	dc = GetDC(g_hwnd);
	bm = CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&bits, NULL, 0);
	mdc = CreateCompatibleDC(dc);
	old = (HBITMAP)SelectObject(mdc, bm);
	paint_main(mdc);
	{
		/* the edit control */
		RECT er;
		if (!IsWindowVisible(g_edit)) goto no_edit;
		GetWindowRect(g_edit, &er);
		MapWindowPoints(NULL, g_hwnd, (POINT *)&er, 2);
		fill(mdc, er.left, er.top, er.right, er.bottom, T->editbg);
		er.left += 3;
		{
			WCHAR t[200];
			int n = GetWindowTextW(g_edit, t, 199);
			SetTextColor(mdc, T->editfg);
			SelectObject(mdc, g_font);
			DrawTextW(mdc, t, n, &er, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		}
	}
no_edit:
	GdiFlush();
	dump_bmp(fn, bits, cr.right, cr.bottom, ((cr.right * 2 + 3) & ~3) / 2);
	SelectObject(mdc, old);
	DeleteDC(mdc);
	DeleteObject(bm);
	ReleaseDC(g_hwnd, dc);
}

static void CALLBACK script_timer(HWND h, UINT m, UINT_PTR id, DWORD t)
{
	char *s = g_script, *next;
	(void)h; (void)m; (void)id; (void)t;
	while (s && *s) {
		long at = atol(s);
		char *colon = strchr(s, ':');
		next = strchr(s, ',');
		if (!colon) break;
		if (GetTickCount() - g_script_t0 >= (DWORD)at && *s != '#') {
			char act[200];
			int n = next ? (int)(next - colon - 1) : (int)strlen(colon + 1);
			if (n > 199) n = 199;
			memcpy(act, colon + 1, n);
			act[n] = 0;
			*s = '#';
			tube_log("script: %s", act);
			if (!strncmp(act, "seek=", 5) && g_player) player_debug(g_player, "seek", atol(act + 5));
			else if (!strcmp(act, "pause") && g_player) player_key(g_player, VK_RETURN);
			else if (!strncmp(act, "shot=", 5) && g_player) player_debug(g_player, act + 5, 0);
			else if (!strncmp(act, "tap=", 4)) {
				int x = atoi(act + 4), y = atoi(strchr(act, '/') + 1);
				if (g_player) player_tap(g_player, x, y);
				else { SendMessageW(g_hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y)); SendMessageW(g_hwnd, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); }
			}
			else if (!strcmp(act, "stat") && g_player) player_debug(g_player, "stat", 0);
			else if (!strcmp(act, "quit")) PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
			else if (!strncmp(act, "winshot=", 8)) shot_window(act + 8);
			else if (!strncmp(act, "scroll=", 7)) { cur()->scroll = atoi(act + 7); clamp_scroll(); list_invalidate(); }
			else if (!strcmp(act, "grid")) SendMessageW(g_hwnd, WM_COMMAND, M_GRID, 0);
			else if (!strcmp(act, "list")) SendMessageW(g_hwnd, WM_COMMAND, M_LIST, 0);
			else if (!strcmp(act, "dark")) SendMessageW(g_hwnd, WM_COMMAND, M_DARK, 0);
			else if (!strncmp(act, "menu=", 5)) { g_ctx_idx = atoi(act + 5); }
			else if (!strncmp(act, "cmd=", 4)) SendMessageW(g_hwnd, WM_COMMAND, atoi(act + 4), 0);
			else if (!strncmp(act, "tab=", 4)) set_tab(atoi(act + 4));
		}
		s = next ? next + 1 : NULL;
	}
}

static char *slurp(const char *fn, long *len)
{
	FILE *fp = fopen(fn, "rb");
	char *d;
	if (!fp) return NULL;
	fseek(fp, 0, SEEK_END); *len = ftell(fp); fseek(fp, 0, SEEK_SET);
	d = (char *)malloc(*len + 1); fread(d, 1, *len, fp); d[*len] = 0; fclose(fp);
	return d;
}

static void start_script(void)
{
	if (getenv("M480TUBE_SCRIPT")) {
		g_script = xstrdup(getenv("M480TUBE_SCRIPT"));
		g_script_t0 = GetTickCount();
		SetTimer(NULL, 0, 100, script_timer);
	}
}

static void test_hook(void)
{
	char *t = getenv("M480TUBE_TEST");
	StreamJob *j;
	char *f[5];
	int n = 0;
	char *p;
	if (getenv("M480TUBE_LISTMOCK")) {
		long len;
		char *d = slurp(getenv("M480TUBE_LISTMOCK"), &len);
		Job *jb = (Job *)calloc(1, sizeof(Job));
		if (!d) return;
		g_vsearch.uid = g_next_uid++;
		g_vsearch.query = xstrdup("test");
		jb->type = J_SEARCH;
		jb->uid = g_vsearch.uid;
		jb->ok = yt_parse_search(d, (int)len, &jb->res);
		free(d);
		if (getenv("M480TUBE_CHANMOCK")) {
			/* channel page from a saved browse response, pushed on top */
			View *v;
			Job *jc = (Job *)calloc(1, sizeof(Job));
			d = slurp(getenv("M480TUBE_CHANMOCK"), &len);
			open_channel("UCTwECeGqMZee77BjdoYtI2Q", NULL);
			v = cur();
			v->busy = 0;
			jc->type = J_CHANNEL;
			jc->uid = v->uid;
			jc->ok = d ? yt_parse_channel(d, (int)len, &jc->res, &jc->name) : 0;
			free(d);
			on_job(jc);
		}
		on_job(jb);
		start_script();
		return;
	}
	if (getenv("M480TUBE_PARSE") || getenv("M480TUBE_PARSEP")) {
		const char *fn = getenv("M480TUBE_PARSE") ? getenv("M480TUBE_PARSE") : getenv("M480TUBE_PARSEP");
		long len;
		char *d = slurp(fn, &len);
		int i, q;
		if (!d) { tube_log("cannot open %s", fn); PostMessageW(g_hwnd, WM_CLOSE, 0, 0); return; }
		if (getenv("M480TUBE_PARSE")) {
			YtList l;
			memset(&l, 0, sizeof l);
			yt_parse_search(d, (int)len, &l);
			tube_log("parsed %d items, cont=%s", l.n, l.cont ? "yes" : "no");
			for (i = 0; i < l.n; i++) tube_log("%s | %s | %s | %s | %s | %s", l.items[i].id, l.items[i].chid, l.items[i].title, l.items[i].channel ? l.items[i].channel : "-", l.items[i].length ? l.items[i].length : "-", l.items[i].meta ? l.items[i].meta : "-");
			yt_list_free(&l);
		} else {
			for (q = 0; q < 3; q++) {
				YtStreams s;
				int r;
				memset(&s, 0, sizeof s);
				r = yt_parse_player(d, (int)len, q, &s);
				tube_log("q%d: r=%d v=%d a=%d %dx%d dur=%ld title=%s err=%s vsize=%ld asize=%ld", q, r, s.vitag, s.aitag, s.w, s.h, s.dur_ms, s.title ? s.title : "", s.err, s.vsize, s.asize);
				yt_streams_free(&s);
			}
		}
		free(d);
		PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
		return;
	}
	if (!t) { start_script(); return; }
	t = xstrdup(t);
	p = t;
	f[n++] = p;
	while (*p && n < 5) { if (*p == '|') { *p = 0; f[n++] = p + 1; } p++; }
	j = (StreamJob *)calloc(1, sizeof(StreamJob));
	j->ok = 1;
	j->s.vurl = xstrdup(f[0]);
	if (n > 1 && f[1][0]) j->s.aurl = xstrdup(f[1]);
	j->s.dur_ms = n > 2 ? atol(f[2]) : 60000;
	j->s.w = n > 3 ? atoi(f[3]) : 426;
	j->s.h = n > 4 ? atoi(f[4]) : 240;
	j->s.vsize = j->s.asize = -1;
	j->s.vitag = 133; j->s.aitag = 140;
	if (getenv("M480TUBE_ALT")) {
		j->s.alt[0].url = xstrdup(j->s.vurl); j->s.alt[0].itag = 133; j->s.alt[0].size = -1;
		j->s.alt[1].url = xstrdup(getenv("M480TUBE_ALT")); j->s.alt[1].itag = 160; j->s.alt[1].size = -1;
		j->s.alt[1].w = 426; j->s.alt[1].h = 240;
		j->s.nalt = 2;
	}
	j->s.media_post = getenv("M480TUBE_POST") ? 1 : 0;
	j->s.media_rn = j->s.media_post;
	j->s.title = xstrdup("테스트 영상 Test video title that is fairly long");
	strcpy(j->s.client, "TEST");
	free(t);
	on_streams(j);
	start_script();
}
#endif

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
	(void)hp; (void)cmd;
	prev = FindWindowW(APPNAME, NULL);
	if (prev) { SetForegroundWindow((HWND)((ULONG_PTR)prev | 1)); return 0; }
	g_inst = hi;
	tube_log_init();
	tube_log("M480Tube %s start", VERSION);
	InitializeCriticalSection(&g_lcs);
	settings_load();
	subs_load();
	yt_config_init();
	net_init();
	entropy_stir(&hi, sizeof hi);
	g_vsearch.kind = V_SEARCH;
	g_vsearch.uid = g_next_uid++;
	g_vsubs.kind = V_SUBS;
	g_vsubs.uid = g_next_uid++;
	g_vhist.kind = V_HIST;
	g_vhist.uid = g_next_uid++;
	g_vsaved.kind = V_SAVED;
	g_vsaved.uid = g_next_uid++;
	hist_load();
	saved_load();
	resume_load();
	feed_load();
	g_tab = g_vhist.list.n ? 2 : 0;   /* open on the watch history when there is one */

	memset(&lf, 0, sizeof lf);
#ifndef _WIN32_WCE
	/* desktop screenshots: a Korean font close to the phone's */
	if (getenv("M480TUBE_FONT")) MultiByteToWideChar(CP_UTF8, 0, getenv("M480TUBE_FONT"), -1, lf.lfFaceName, 32);
#endif
	lf.lfHeight = -14;
	lf.lfQuality = 5;
	g_font = CreateFontIndirectW(&lf);
	lf.lfWeight = FW_BOLD;
	lf.lfHeight = -13;
	g_fontb = CreateFontIndirectW(&lf);
	lf.lfWeight = FW_NORMAL;
	lf.lfHeight = -12;
	g_fonts = CreateFontIndirectW(&lf);
	{
		HDC sdc = GetDC(NULL);
		TEXTMETRICW tm;
		HFONT of = (HFONT)SelectObject(sdc, g_fontb);
		if (GetTextMetricsW(sdc, &tm)) g_lh_b = tm.tmHeight;
		SelectObject(sdc, g_fonts);
		if (GetTextMetricsW(sdc, &tm)) g_lh_s = tm.tmHeight;
		SelectObject(sdc, of);
		ReleaseDC(NULL, sdc);
		if (g_lh_s + 26 > g_nav_h) g_nav_h = g_lh_s + 26;
	}

	g_thumb_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
	g_shorts_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
	{
		HANDLE th = CreateThread(NULL, 0x10000, shorts_thread, NULL, 0, NULL);
		if (th) CloseHandle(th);
	}
	g_dl_ev = CreateEventW(NULL, FALSE, FALSE, NULL);
	{
		HANDLE th = CreateThread(NULL, 0x20000, dl_thread, NULL, THREAD_FLAGS, NULL);
		if (th) CloseHandle(th);
	}
	T = g_dark ? &g_darkt : &g_light;
	g_editbr = CreateSolidBrush(T->editbg);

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
	g_hwnd = CreateWindowW(APPNAME, APPNAME, WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, NULL, NULL, hi, NULL);
	fit_window();
#else
	{
		int sw = getenv("M480TUBE_W") ? atoi(getenv("M480TUBE_W")) : 320;
		int sh = getenv("M480TUBE_H") ? atoi(getenv("M480TUBE_H")) : 320;
		RECT r = { 0, 0, 0, 0 };
		r.right = sw; r.bottom = sh;
		AdjustWindowRect(&r, WS_POPUP | WS_BORDER, FALSE);
		g_hwnd = CreateWindowW(APPNAME, APPNAME, WS_POPUP | WS_BORDER | WS_VISIBLE, 0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, hi, NULL);
	}
#endif
	if (!g_hwnd) return 1;
	layout_children();
	set_thumb_size();
	ShowWindow(g_hwnd, show);
	UpdateWindow(g_hwnd);
	/* two loaders: hides network latency */
	th = CreateThread(NULL, 0x20000, thumb_thread, NULL, THREAD_FLAGS, NULL);
	if (th) CloseHandle(th);
	th = CreateThread(NULL, 0x20000, thumb_thread, NULL, THREAD_FLAGS, NULL);
	if (th) CloseHandle(th);
	start_config_update(0);
	status_set(g_tab == 2 ? "M480Tube " VERSION " - 최근 본 영상" : "M480Tube " VERSION " - 검색어를 입력하세요");
#ifndef _WIN32_WCE
	test_hook();
#endif
	while (GetMessageW(&msg, NULL, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	net_shutdown();
	return 0;
}
