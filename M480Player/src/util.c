/* M480Player - small utilities (from M480Web/M480Tube) */
#include "util.h"
#include <stdio.h>

char *xstrdup(const char *s) { return s ? xstrndup(s, (int)strlen(s)) : NULL; }
char *xstrndup(const char *s, int n)
{
	char *p = (char *)malloc(n + 1);
	if (!p) return NULL;
	memcpy(p, s, n); p[n] = 0;
	return p;
}
WCHAR *xwcsdup(const WCHAR *s)
{
	int n = 0; WCHAR *p;
	if (!s) return NULL;
	while (s[n]) n++;
	p = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
	if (p) memcpy(p, s, (n + 1) * sizeof(WCHAR));
	return p;
}

static int lc(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
int strieq(const char *a, const char *b)
{
	while (*a && *b) { if (lc((unsigned char)*a) != lc((unsigned char)*b)) return 0; a++; b++; }
	return *a == *b;
}
int strnieq(const char *a, const char *b, int n)
{
	int i;
	for (i = 0; i < n; i++) {
		if (lc((unsigned char)a[i]) != lc((unsigned char)b[i])) return 0;
		if (!a[i]) return 1;
	}
	return 1;
}
const char *stristr(const char *h, const char *n)
{
	int nl = (int)strlen(n);
	for (; *h; h++) if (strnieq(h, n, nl)) return h;
	return NULL;
}
int wcsieq_a(const WCHAR *w, int wlen, const char *a)
{
	int i;
	for (i = 0; i < wlen; i++) {
		if (!a[i]) return 0;
		if (w[i] > 127 || lc(w[i]) != lc((unsigned char)a[i])) return 0;
	}
	return a[wlen] == 0;
}

WCHAR *cp_to_w(const char *s, int len, UINT cp, int *outlen)
{
	int n;
	WCHAR *w;
	if (len < 0) len = (int)strlen(s);
	if (len == 0) { w = (WCHAR *)malloc(2); w[0] = 0; if (outlen) *outlen = 0; return w; }
	n = MultiByteToWideChar(cp, 0, s, len, NULL, 0);
	if (n <= 0) {
		/* fallback: latin1 */
		int i;
		w = (WCHAR *)malloc((len + 1) * sizeof(WCHAR));
		for (i = 0; i < len; i++) w[i] = (unsigned char)s[i];
		w[len] = 0;
		if (outlen) *outlen = len;
		return w;
	}
	w = (WCHAR *)malloc((n + 1) * sizeof(WCHAR));
	if (!w) return NULL;
	MultiByteToWideChar(cp, 0, s, len, w, n);
	w[n] = 0;
	if (outlen) *outlen = n;
	return w;
}
WCHAR *utf8_to_w(const char *s, int len, int *outlen) { return cp_to_w(s, len, CP_UTF8, outlen); }

char *w_to_cp(const WCHAR *w, int len, UINT cp)
{
	int n;
	char *s;
	if (len < 0) { len = 0; while (w[len]) len++; }
	if (len == 0) return xstrdup("");
	n = WideCharToMultiByte(cp, 0, w, len, NULL, 0, NULL, NULL);
	if (n <= 0) return xstrdup("");
	s = (char *)malloc(n + 1);
	if (!s) return NULL;
	WideCharToMultiByte(cp, 0, w, len, s, n, NULL, NULL);
	s[n] = 0;
	return s;
}
char *w_to_utf8(const WCHAR *w, int len) { return w_to_cp(w, len, CP_UTF8); }

void app_path(WCHAR *out, const WCHAR *file)
{
	int i, n;
	GetModuleFileNameW(NULL, out, MAX_PATH);
	n = (int)wcslen(out);
	for (i = n - 1; i >= 0; i--) if (out[i] == L'\\' || out[i] == L'/') break;
	out[i + 1] = 0;
	wcscat(out, file);
}

DWORD now_unix(void)
{
	SYSTEMTIME st;
	int y, m, d;
	long days;
	GetSystemTime(&st);
	y = st.wYear; m = st.wMonth; d = st.wDay;
	/* days from civil (Howard Hinnant) */
	y -= m <= 2;
	{
		long era = (y >= 0 ? y : y - 399) / 400;
		unsigned yoe = (unsigned)(y - era * 400);
		unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
		unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
		days = era * 146097 + (long)doe - 719468;
	}
	return (DWORD)(days * 86400L + st.wHour * 3600L + st.wMinute * 60L + st.wSecond);
}


/* ---------------- characters the phone font lacks ---------------- */
#include "glyphmap.h"
WCHAR glyph_map(WCHAR c)
{
	WCHAR t[2];
	t[0] = c; t[1] = 0;
	glyph_fix(t);
	return t[0];
}

void glyph_fix(WCHAR *w)
{
	WCHAR *o = w;
	if (!w) return;
	for (; *w; w++) {
		unsigned c = *w;
		int lo, hi;
		if (c >= 0xD800 && c <= 0xDFFF) continue;                  /* emoji etc. (outside the BMP) */
		if ((c >= 0xFE00 && c <= 0xFE0F) || (c >= 0x200B && c <= 0x200F) || c == 0x2060 || c == 0xFEFF) continue;   /* invisible joiners */
		if (c >= 0x2600 && c <= 0x27BF) {                          /* symbol/emoji block: keep only the ones mapped */
			int found = 0;
			/* in the phone font (KS X 1001): stars, phones, hands, card suits, notes */
			static const unsigned short keep[] = { 0x2605, 0x2606, 0x260E, 0x260F, 0x261C, 0x261E, 0x2640, 0x2642, 0x2660, 0x2661,
			                                       0x2663, 0x2664, 0x2665, 0x2667, 0x2668, 0x2669, 0x266A, 0x266C, 0x266D, 0 };
			int k;
			for (k = 0; keep[k]; k++) if (keep[k] == c) break;
			if (keep[k]) { *o++ = (WCHAR)c; continue; }
			lo = 0; hi = (int)(sizeof g_glyph_src / sizeof g_glyph_src[0]) - 1;
			while (lo <= hi) { int m = (lo + hi) / 2; if (g_glyph_src[m] == c) { found = 1; c = g_glyph_dst[m]; break; } if (g_glyph_src[m] < c) lo = m + 1; else hi = m - 1; }
			if (!found) continue;
			*o++ = (WCHAR)c;
			continue;
		}
		if (c >= 0x80) {
			lo = 0; hi = (int)(sizeof g_glyph_src / sizeof g_glyph_src[0]) - 1;
			while (lo <= hi) { int m = (lo + hi) / 2; if (g_glyph_src[m] == c) { c = g_glyph_dst[m]; break; } if (g_glyph_src[m] < c) lo = m + 1; else hi = m - 1; }
		}
		*o++ = (WCHAR)c;
	}
	*o = 0;
}
