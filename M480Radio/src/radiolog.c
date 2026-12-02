/* radiolog.c - exe 옆 작은 기록 파일 (문제 확인용). M480Tube 네트워크 코드가 tube_log 를 부름 */
#include "util.h"
#include "tubelog.h"
#include <stdio.h>
#include <stdarg.h>

static CRITICAL_SECTION g_lcs;
static int g_linit;
static long g_lsize;

void tube_log_init(void)
{
	WCHAR p[MAX_PATH];
	FILE *f;
	InitializeCriticalSection(&g_lcs);
	g_linit = 1;
	app_path(p, L"m480radio_log.txt");
	f = _wfopen(p, L"wb");
	if (f) { fputs("M480Radio log\r\n", f); fclose(f); }
}

void tube_log(const char *fmt, ...)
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
	if (g_lsize < 100000) {
		app_path(p, L"m480radio_log.txt");
		f = _wfopen(p, L"ab");
		if (f) { fputs(line, f); fclose(f); g_lsize += (long)strlen(line); }
	}
	LeaveCriticalSection(&g_lcs);
}
