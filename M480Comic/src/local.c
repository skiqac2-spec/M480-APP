/* M480Comic - SD카드 만화책 읽기
 * 이미지 폴더 또는 압축 파일(ZIP/CBZ, RAR/CBR, 7Z/CB7, TAR) 안의 그림을
 * 자연 정렬(1, 2, 10 순서)로 모아 한 권으로 만든다. */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "local.h"
#include "arc.h"
#include "util.h"

struct Book {
	volatile LONG ref;
	Archive *arc;          /* NULL: folder */
	int n;
	char **names;          /* UTF-8 display names */
	WCHAR **files;         /* folder: full paths */
	int *ent;              /* archive: entry index */
};

static int ext_is(const WCHAR *n, const WCHAR *e)
{
	size_t a = wcslen(n), b = wcslen(e);
	return a > b && !_wcsicmp(n + a - b, e);
}

int is_image_name(const WCHAR *n)
{
	static const WCHAR *E[] = { L".jpg", L".jpeg", L".jpe", L".png", L".gif", L".bmp", L".webp", NULL };
	int i;
	for (i = 0; E[i]; i++) if (ext_is(n, E[i])) return 1;
	return 0;
}

int is_comic_arc_name(const WCHAR *n)
{
	static const WCHAR *E[] = { L".zip", L".cbz", L".rar", L".cbr", L".7z", L".cb7", L".tar", L".cbt", NULL };
	int i;
	for (i = 0; E[i]; i++) if (ext_is(n, E[i])) return 1;
	return 0;
}

static WCHAR lower(WCHAR c)
{
	if (c >= L'A' && c <= L'Z') return c + 32;
	if (c >= 0xFF21 && c <= 0xFF3A) return c + 32;   /* full width */
	return c;
}

static int isdig(WCHAR c) { return (c >= L'0' && c <= L'9') || (c >= 0xFF10 && c <= 0xFF19); }
static int digval(WCHAR c) { return c >= 0xFF10 ? c - 0xFF10 : c - L'0'; }

/* natural order: "2.jpg" < "10.jpg", case-insensitive, '/' and '\\' sort first */
int natcmp(const WCHAR *a, const WCHAR *b)
{
	while (*a && *b) {
		if (isdig(*a) && isdig(*b)) {
			const WCHAR *sa, *sb;
			int la, lb, za = 0, zb = 0;
			while (*a == L'0' && isdig(a[1])) { a++; za++; }
			while (*b == L'0' && isdig(b[1])) { b++; zb++; }
			for (sa = a; isdig(*a); a++) ;
			for (sb = b; isdig(*b); b++) ;
			la = (int)(a - sa); lb = (int)(b - sb);
			if (la != lb) return la - lb;
			for (; sa < a; sa++, sb++) if (digval(*sa) != digval(*sb)) return digval(*sa) - digval(*sb);
			if (za != zb) return za - zb;
		} else {
			WCHAR x = lower(*a), y = lower(*b);
			if (x == L'\\') x = L'/';
			if (y == L'\\') y = L'/';
			if (x != y) {
				if (x == L'/') return -1;
				if (y == L'/') return 1;
				return (int)x - (int)y;
			}
			a++; b++;
		}
	}
	return (int)lower(*a) - (int)lower(*b);
}

void path_join(WCHAR *out, const WCHAR *dir, const WCHAR *name)
{
	size_t n = wcslen(dir);
	if (n && dir[n - 1] == L'\\') _snwprintf(out, MAX_PATH - 1, L"%s%s", dir, name);
	else _snwprintf(out, MAX_PATH - 1, L"%s\\%s", dir, name);
	out[MAX_PATH - 1] = 0;
}

int path_parent(WCHAR *p)
{
	WCHAR *s;
	size_t n = wcslen(p);
	while (n > 1 && p[n - 1] == L'\\') p[--n] = 0;
	if (n <= 1) { wcscpy(p, L"\\"); return 0; }
	s = wcsrchr(p, L'\\');
	if (!s) { wcscpy(p, L"\\"); return 1; }
	if (s == p) p[1] = 0; else *s = 0;
	return 1;
}

int path_is_dir(const WCHAR *p)
{
	DWORD a = GetFileAttributesW(p);
	return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
}

/* ------------------------------------------------------------------ */
static int de_cmp(const void *x, const void *y)
{
	const DirEnt *a = (const DirEnt *)x, *b = (const DirEnt *)y;
	int ka = a->kind == DE_DIR ? 0 : 1, kb = b->kind == DE_DIR ? 0 : 1;
	if (ka != kb) return ka - kb;
	return natcmp(a->name, b->name);
}

int dir_list(const WCHAR *dir, DirEnt **out)
{
	WCHAR pat[MAX_PATH];
	WIN32_FIND_DATAW fd;
	HANDLE h;
	DirEnt *d = NULL;
	int n = 0, cap = 0;
	*out = NULL;
	path_join(pat, dir, L"*");
	h = FindFirstFileW(pat, &fd);
	if (h == INVALID_HANDLE_VALUE) {
		DWORD e = GetLastError();
		return (e == ERROR_FILE_NOT_FOUND || e == ERROR_NO_MORE_FILES) ? 0 : -1;
	}
	do {
		int kind = 0;
		if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_HIDDEN) continue;
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) kind = DE_DIR;
		else if (is_comic_arc_name(fd.cFileName)) kind = DE_ARC;
		else if (is_image_name(fd.cFileName)) kind = DE_IMG;
		if (!kind) continue;
		if (n == cap) {
			DirEnt *nd;
			cap = cap ? cap * 2 : 64;
			nd = (DirEnt *)realloc(d, sizeof(DirEnt) * cap);
			if (!nd) break;
			d = nd;
		}
		d[n].name = (WCHAR *)malloc((wcslen(fd.cFileName) + 1) * sizeof(WCHAR));
		if (!d[n].name) break;
		wcscpy(d[n].name, fd.cFileName);
		d[n].kind = kind;
		d[n].size = fd.nFileSizeLow;
		n++;
	} while (FindNextFileW(h, &fd));
	FindClose(h);
	if (n > 1) qsort(d, n, sizeof(DirEnt), de_cmp);
	*out = d;
	return n;
}

void dir_free(DirEnt *d, int n)
{
	int i;
	for (i = 0; i < n; i++) free(d[i].name);
	free(d);
}

/* ------------------------------------------------------------------ */
typedef struct { const WCHAR *key; int pos; } SortEnt;
static int se_cmp(const void *x, const void *y)
{
	const SortEnt *a = (const SortEnt *)x, *b = (const SortEnt *)y;
	int c = natcmp(a->key, b->key);
	return c ? c : a->pos - b->pos;
}

static int skip_arc_name(const WCHAR *n)
{
	/* mac resource forks, hidden files, thumbnails */
	const WCHAR *base = wcsrchr(n, L'\\');
	base = base ? base + 1 : n;
	if (!wcsncmp(n, L"__MACOSX", 8)) return 1;
	if (base[0] == L'.') return 1;
	if (!_wcsicmp(base, L"thumbs.db")) return 1;
	return 0;
}

static void set_err(char *err, int errlen, const char *s) { if (err && errlen > 0) { strncpy(err, s, errlen - 1); err[errlen - 1] = 0; } }

static void book_free(Book *b)
{
	int i;
	if (!b) return;
	if (b->arc) arc_close(b->arc);
	for (i = 0; i < b->n; i++) {
		if (b->names) free(b->names[i]);
		if (b->files) free(b->files[i]);
	}
	free(b->names); free(b->files); free(b->ent);
	free(b);
}

Book *book_open(const WCHAR *path, char *err, int errlen)
{
	Book *b = (Book *)calloc(1, sizeof(Book));
	int i, n = 0;
	SortEnt *se = NULL;
	if (!b) { set_err(err, errlen, "메모리 부족"); return NULL; }
	b->ref = 1;
	if (path_is_dir(path)) {
		DirEnt *d;
		int nd = dir_list(path, &d), k = 0;
		if (nd < 0) { set_err(err, errlen, "폴더를 열 수 없습니다"); book_free(b); return NULL; }
		for (i = 0; i < nd; i++) if (d[i].kind == DE_IMG) n++;
		b->names = (char **)calloc(n + 1, sizeof(char *));
		b->files = (WCHAR **)calloc(n + 1, sizeof(WCHAR *));
		if (!b->names || !b->files) { dir_free(d, nd); set_err(err, errlen, "메모리 부족"); book_free(b); return NULL; }
		for (i = 0; i < nd; i++) if (d[i].kind == DE_IMG) {
			WCHAR full[MAX_PATH];
			path_join(full, path, d[i].name);
			b->files[k] = (WCHAR *)malloc((wcslen(full) + 1) * sizeof(WCHAR));
			if (b->files[k]) wcscpy(b->files[k], full);
			b->names[k] = w_to_utf8(d[i].name, -1);
			k++;
		}
		b->n = k;
		dir_free(d, nd);
		if (!b->n) { set_err(err, errlen, "이 폴더에는 그림 파일이 없습니다\n(JPG·PNG·GIF·BMP·WebP)"); book_free(b); return NULL; }
		return b;
	} else {
		WCHAR werr[160];
		int na, k;
		werr[0] = 0;
		b->arc = arc_open(path, werr, 160);
		if (!b->arc) {
			char *e = w_to_utf8(werr[0] ? werr : L"압축 파일을 열 수 없습니다", -1);
			set_err(err, errlen, e ? e : "압축 파일을 열 수 없습니다");
			free(e);
			book_free(b);
			return NULL;
		}
		na = arc_count(b->arc);
		se = (SortEnt *)malloc(sizeof(SortEnt) * (na + 1));
		if (!se) { set_err(err, errlen, "메모리 부족"); book_free(b); return NULL; }
		for (i = 0; i < na; i++) {
			const ArcEnt *e = arc_ent(b->arc, i);
			if (!e || e->isdir || !e->size || !is_image_name(e->name) || skip_arc_name(e->name)) continue;
			se[n].key = e->name;
			se[n].pos = i;
			n++;
		}
		if (!n) {
			free(se);
			set_err(err, errlen, "압축 파일 안에 그림 파일이 없습니다\n(JPG·PNG·GIF·BMP·WebP)");
			book_free(b);
			return NULL;
		}
		qsort(se, n, sizeof(SortEnt), se_cmp);
		b->names = (char **)calloc(n, sizeof(char *));
		b->ent = (int *)malloc(sizeof(int) * n);
		if (!b->names || !b->ent) { free(se); set_err(err, errlen, "메모리 부족"); book_free(b); return NULL; }
		for (i = 0; i < n; i++) {
			b->ent[i] = se[i].pos;
			b->names[i] = w_to_utf8(se[i].key, -1);
			if (b->names[i]) for (k = 0; b->names[i][k]; k++) if (b->names[i][k] == '\\') b->names[i][k] = '/';
		}
		b->n = n;
		free(se);
		return b;
	}
}

int book_count(Book *b) { return b ? b->n : 0; }
const char *book_name(Book *b, int i) { return (b && i >= 0 && i < b->n && b->names[i]) ? b->names[i] : ""; }
const WCHAR *book_file(Book *b, int i) { return (b && b->files && i >= 0 && i < b->n) ? b->files[i] : NULL; }
int book_is_folder(Book *b) { return b && !b->arc; }

int book_extract(Book *b, int i, const WCHAR *outpath, char *err, int errlen)
{
	WCHAR werr[160];
	int ok;
	if (!b || !b->arc || i < 0 || i >= b->n) { set_err(err, errlen, "항목 오류"); return 0; }
	werr[0] = 0;
	ok = arc_extract_one(b->arc, b->ent[i], outpath, werr, 160);
	if (!ok) {
		char *e = w_to_utf8(werr[0] ? werr : L"꺼내기 실패", -1);
		set_err(err, errlen, e ? e : "꺼내기 실패");
		free(e);
	}
	return ok;
}

void book_ref(Book *b) { if (b) InterlockedIncrement((LONG *)&b->ref); }
void book_unref(Book *b) { if (b && InterlockedDecrement((LONG *)&b->ref) == 0) book_free(b); }

/* ------------------------------------------------------------------ */
void book_neighbors(const WCHAR *path, WCHAR **prev, WCHAR **next)
{
	WCHAR dir[MAX_PATH], full[MAX_PATH];
	const WCHAR *base;
	DirEnt *d;
	int n, i, cur = -1, want, last = -1;
	*prev = *next = NULL;
	wcsncpy(dir, path, MAX_PATH - 1); dir[MAX_PATH - 1] = 0;
	{ size_t l = wcslen(dir); while (l > 1 && dir[l - 1] == L'\\') dir[--l] = 0; }
	base = wcsrchr(dir, L'\\');
	if (!base) return;
	base++;
	{
		WCHAR nm[MAX_PATH];
		wcscpy(nm, base);
		want = path_is_dir(dir) ? DE_DIR : DE_ARC;
		if (!path_parent(dir)) return;
		n = dir_list(dir, &d);
		if (n <= 0) return;
		for (i = 0; i < n; i++) if (d[i].kind == want && !_wcsicmp(d[i].name, nm)) { cur = i; break; }
	}
	if (cur >= 0) {
		for (i = cur - 1; i >= 0; i--) if (d[i].kind == want) { last = i; break; }
		if (last >= 0) {
			path_join(full, dir, d[last].name);
			*prev = (WCHAR *)malloc((wcslen(full) + 1) * sizeof(WCHAR));
			if (*prev) wcscpy(*prev, full);
		}
		for (i = cur + 1; i < n; i++) if (d[i].kind == want) {
			path_join(full, dir, d[i].name);
			*next = (WCHAR *)malloc((wcslen(full) + 1) * sizeof(WCHAR));
			if (*next) wcscpy(*next, full);
			break;
		}
	}
	dir_free(d, n);
}
