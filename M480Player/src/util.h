/* M480Player - small utilities */
#ifndef M480_UTIL_H
#define M480_UTIL_H

#include <windows.h>
#include <stdlib.h>
#include <string.h>

char *xstrdup(const char *s);
char *xstrndup(const char *s, int n);
WCHAR *xwcsdup(const WCHAR *s);
int  strieq(const char *a, const char *b);
int  strnieq(const char *a, const char *b, int n);
const char *stristr(const char *hay, const char *needle);
int  wcsieq_a(const WCHAR *w, int wlen, const char *a); /* compare wide (len) with ascii, case-insens */

WCHAR *utf8_to_w(const char *s, int len, int *outlen);
WCHAR *cp_to_w(const char *s, int len, UINT cp, int *outlen);
char  *w_to_utf8(const WCHAR *w, int len);
char  *w_to_cp(const WCHAR *w, int len, UINT cp);
/* swap characters the phone font can't draw (shown as boxes) for look-alikes, drop emoji */
void glyph_fix(WCHAR *w);
WCHAR glyph_map(WCHAR c);

void   app_path(WCHAR *out, const WCHAR *file); /* file next to exe */
DWORD  now_unix(void);

#endif
