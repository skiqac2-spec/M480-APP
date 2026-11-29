/* 앱별 데이터 사용량 기록 (M480 홈 '데이터' 위젯이 읽음)
 * HKCU\Software\M480Data\Apps\<실행 파일 이름>
 *   Day(YYYYMMDD) TodayKB  Month(YYYYMM) MonthKB  TotalKB   — 받은 양(KB)
 * 받을 때마다 더해 두었다가 256KB 또는 5초마다 한 번만 레지스트리에 씀 (빠르게)
 */
#ifndef DATACOUNT_H
#define DATACOUNT_H
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static volatile LONG dc_pending;      /* 아직 안 쓴 바이트 */
static DWORD dc_lastFlush;
static LONG dc_flushing;

static void dc_flush(void)
{
	LONG bytes;
	HKEY k;
	DWORD disp, v, t, sz, day, mon, kb;
	SYSTEMTIME st;
	wchar_t path[MAX_PATH], key[160], *b, *dot;
	if (InterlockedExchange(&dc_flushing, 1)) return;
	bytes = InterlockedExchange((LONG *)&dc_pending, 0);
	dc_lastFlush = GetTickCount();
	if (bytes <= 0) { dc_flushing = 0; return; }
	GetModuleFileNameW(NULL, path, MAX_PATH);
	b = wcsrchr(path, L'\\');
	b = b ? b + 1 : path;
	dot = wcsrchr(b, L'.');
	if (dot) *dot = 0;
	_snwprintf(key, 160, L"Software\\M480Data\\Apps\\%s", b);
	key[159] = 0;
	if (RegCreateKeyExW(HKEY_CURRENT_USER, key, 0, NULL, 0, 0, NULL, &k, &disp) != ERROR_SUCCESS) {
		InterlockedExchangeAdd((LONG *)&dc_pending, bytes);
		dc_flushing = 0;
		return;
	}
	GetLocalTime(&st);
	day = st.wYear * 10000 + st.wMonth * 100 + st.wDay;
	mon = st.wYear * 100 + st.wMonth;
	kb = (DWORD)((bytes + 1023) / 1024);
#define DC_GET(name, out) do { sz = sizeof(v); v = 0; if (RegQueryValueExW(k, name, NULL, &t, (BYTE *)&v, &sz) != ERROR_SUCCESS) v = 0; out = v; } while (0)
#define DC_SET(name, val) do { v = (val); RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE *)&v, sizeof(v)); } while (0)
	{
		DWORD oday, omon, today, month, total;
		DC_GET(L"Day", oday); DC_GET(L"TodayKB", today);
		DC_GET(L"Month", omon); DC_GET(L"MonthKB", month);
		DC_GET(L"TotalKB", total);
		if (oday != day) today = 0;
		if (omon != mon) month = 0;
		DC_SET(L"Day", day); DC_SET(L"TodayKB", today + kb);
		DC_SET(L"Month", mon); DC_SET(L"MonthKB", month + kb);
		DC_SET(L"TotalKB", total + kb);
	}
#undef DC_GET
#undef DC_SET
	RegCloseKey(k);
	dc_flushing = 0;
}

static void dc_add(int n)
{
	if (n <= 0) return;
	if (InterlockedExchangeAdd((LONG *)&dc_pending, n) + n >= 256 * 1024 || GetTickCount() - dc_lastFlush > 5000) dc_flush();
}
#endif
