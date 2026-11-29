/*
 * M480CapHook.dll - 다른 앱의 소리를 녹화에 넣기 위한 작은 모듈
 *
 * M480Cap이 녹화를 시작할 때 앞에 있는 앱 안으로 이 DLL을 불러 넣고(HookInit),
 * 그 앱의 가져오기 표(IAT)에서 waveOutOpen / waveOutWrite / waveOutClose 를
 * 여기 함수로 바꿔 둔다. 앱이 소리를 내보낼 때마다 같은 PCM을 공유 메모리
 * "M480CapAudio" 링에 복사하고, 원래 함수를 그대로 부른다 (앱 소리는 그대로 남).
 *
 * 소리 형식은 waveOutOpen 을 보면 정확히 알고, 이미 열려 있었다면
 * waveOutGetPosition(바이트/샘플)으로 1.5초쯤 재서 알아낸다.
 *
 * 안전: 셸·시스템 DLL(\Windows\…)은 건드리지 않고, 앱 exe 와 앱 폴더 DLL만 바꾼다.
 */
#include <windows.h>
#include <mmsystem.h>
#include <tlhelp32.h>
#include "hookshm.h"

typedef MMRESULT (WINAPI *PFN_wOpen)(LPHWAVEOUT, UINT, LPCWAVEFORMATEX, DWORD, DWORD, DWORD);
typedef MMRESULT (WINAPI *PFN_wWrite)(HWAVEOUT, LPWAVEHDR, UINT);
typedef MMRESULT (WINAPI *PFN_wClose)(HWAVEOUT);
typedef MMRESULT (WINAPI *PFN_wPos)(HWAVEOUT, LPMMTIME, UINT);
typedef HANDLE (WINAPI *PFN_Snap)(DWORD, DWORD);
typedef BOOL (WINAPI *PFN_Mod)(HANDLE, LPMODULEENTRY32);
typedef BOOL (WINAPI *PFN_Proc)(HANDLE, LPPROCESSENTRY32);
typedef BOOL (WINAPI *PFN_CloseSnap)(HANDLE);

static PFN_wOpen  rOpen;
static PFN_wWrite rWrite;
static PFN_wClose rClose;
static PFN_wPos   rPos;
static CapShm *g_shm;
static HANDLE g_map;
static DWORD g_pid;
static int g_inited;
static CRITICAL_SECTION g_cs;
static volatile int g_csInit;

/* 이 함수들은 대상 앱 스레드에서 불림. HookInit 이 다른 자리에서 돌았어도
   안전하도록 필요한 것을 여기서 다시 확인함 */
static int ensure(void)
{
    if (!rWrite || !rOpen || !rClose) {
        HMODULE core = GetModuleHandleW(L"coredll.dll");
        if (!core) return 0;
        rOpen = (PFN_wOpen)GetProcAddressW(core, L"waveOutOpen");
        rWrite = (PFN_wWrite)GetProcAddressW(core, L"waveOutWrite");
        rClose = (PFN_wClose)GetProcAddressW(core, L"waveOutClose");
        rPos = (PFN_wPos)GetProcAddressW(core, L"waveOutGetPosition");
    }
    if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = 1; }
    if (!g_shm) {
        if (!g_map) g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(CapShm), CAP_SHM_NAME);
        if (g_map) g_shm = (CapShm *)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    }
    g_pid = GetCurrentProcessId();
    return rWrite && rOpen && rClose;
}

/* 지금 따라가는 소리 장치 */
static HWAVEOUT g_hwo;
static DWORD g_written;          /* 이 장치에 쓴 총 바이트 */
static DWORD g_t0, g_p0;         /* 형식 재기 시작 시각/위치 */
static int g_fmtKnown;

static void shm_format(DWORD rate, DWORD ch, DWORD bits, DWORD state)
{
    if (!g_shm) return;
    g_shm->rate = rate; g_shm->ch = ch; g_shm->bits = bits;
    g_shm->fmt_state = state;
    g_shm->fmt_pid = g_pid;
}

static void ring_put(const char *p, DWORD n)
{
    DWORD w, off, first;
    if (!g_shm || !n) return;
    if (n > CAP_RING) { p += n - CAP_RING; n = CAP_RING; }
    w = g_shm->wpos;
    off = w % CAP_RING;
    first = CAP_RING - off;
    if (first > n) first = n;
    memcpy(g_shm->data + off, p, first);
    if (n > first) memcpy(g_shm->data, p + first, n - first);
    g_shm->wpos = w + n;   /* 읽는 쪽은 이 값만 봄 */
}

static const DWORD RATES[] = {8000, 11025, 12000, 16000, 22050, 24000, 32000, 44100, 48000};

/* 이미 열려 있던 장치: 재생 위치로 형식 추정 */
static void measure(HWAVEOUT h)
{
    MMTIME tb, ts;
    DWORD now = GetTickCount(), dt, bps, align = 4, rate, best = 22050, bd = 0xFFFFFFFF;
    int i;
    if (g_fmtKnown || !rPos) return;
    tb.wType = TIME_BYTES;
    if (rPos(h, &tb, sizeof(tb)) != MMSYSERR_NOERROR || tb.wType != TIME_BYTES) return;
    if (!g_t0) { g_t0 = now; g_p0 = tb.u.cb; return; }
    dt = now - g_t0;
    if (dt < 1500 || tb.u.cb <= g_p0) return;
    bps = (DWORD)(((unsigned long long)(tb.u.cb - g_p0) * 1000) / dt);
    ts.wType = TIME_SAMPLES;
    if (rPos(h, &ts, sizeof(ts)) == MMSYSERR_NOERROR && ts.wType == TIME_SAMPLES && ts.u.sample > 100) {
        /* 같은 순간의 바이트/샘플 비 = 한 묶음 바이트 */
        DWORD a;
        tb.wType = TIME_BYTES;
        rPos(h, &tb, sizeof(tb));
        a = (tb.u.cb + ts.u.sample / 2) / ts.u.sample;
        if (a == 1 || a == 2 || a == 4) align = a;
    } else {
        /* 모르면 흔한 쪽: 22050 이상은 스테레오 16비트 */
        if (bps < 30000) align = 2;
    }
    rate = bps / align;
    for (i = 0; i < (int)(sizeof(RATES) / sizeof(RATES[0])); i++) {
        DWORD d = rate > RATES[i] ? rate - RATES[i] : RATES[i] - rate;
        if (d < bd) { bd = d; best = RATES[i]; }
    }
    g_fmtKnown = 1;
    shm_format(best, align == 4 ? 2 : 1, align == 1 ? 8 : 16, 1);
}

static MMRESULT WINAPI my_open(LPHWAVEOUT ph, UINT dev, LPCWAVEFORMATEX f, DWORD cb, DWORD inst, DWORD fl)
{
    MMRESULT r;
    if (!ensure()) return MMSYSERR_ERROR;
    r = rOpen(ph, dev, f, cb, inst, fl);
    if (r == MMSYSERR_NOERROR && ph && !(fl & WAVE_FORMAT_QUERY) && f && f->wFormatTag == WAVE_FORMAT_PCM &&
        (f->wBitsPerSample == 8 || f->wBitsPerSample == 16) && f->nChannels >= 1 && f->nChannels <= 2) {
        EnterCriticalSection(&g_cs);
        g_hwo = *ph;
        g_written = 0; g_t0 = 0;
        g_fmtKnown = 1;
        shm_format(f->nSamplesPerSec, f->nChannels, f->wBitsPerSample, 2);
        LeaveCriticalSection(&g_cs);
    }
    return r;
}

static MMRESULT WINAPI my_write(HWAVEOUT h, LPWAVEHDR wh, UINT cb)
{
    if (!ensure()) return MMSYSERR_ERROR;
    if (g_shm) g_shm->d_calls++;
    if (g_shm && wh && wh->lpData && wh->dwBufferLength) {
        EnterCriticalSection(&g_cs);
        if (!g_hwo) { g_hwo = h; g_written = 0; g_t0 = 0; g_fmtKnown = 0; }
        if (h == g_hwo) {
            g_written += wh->dwBufferLength;
            measure(h);
            if (g_shm->target_pid == g_pid && g_shm->active) {
                ring_put(wh->lpData, wh->dwBufferLength);
                /* 앱이 미리 쌓아 둔 양 = 소리가 실제로 나기까지 지연 */
                if (rPos) {
                    MMTIME t;
                    t.wType = TIME_BYTES;
                    if (rPos(h, &t, sizeof(t)) == MMSYSERR_NOERROR && t.wType == TIME_BYTES && g_written > t.u.cb)
                        g_shm->queued = g_written - t.u.cb;
                }
                g_shm->writes++;
            }
        }
        LeaveCriticalSection(&g_cs);
    }
    return rWrite(h, wh, cb);
}

static MMRESULT WINAPI my_close(HWAVEOUT h)
{
    if (!ensure()) return MMSYSERR_ERROR;
    EnterCriticalSection(&g_cs);
    if (h == g_hwo) {
        g_hwo = NULL; g_fmtKnown = 0; g_t0 = 0;
        if (g_shm && g_shm->fmt_pid == g_pid) g_shm->fmt_state = 0;
    }
    LeaveCriticalSection(&g_cs);
    return rClose(h);
}

/* 모듈 하나의 IAT 에서 coredll 소리 함수를 바꿈. 바꾼 개수 */
static int patch_module(BYTE *base)
{
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)base;
    IMAGE_NT_HEADERS *nt;
    IMAGE_IMPORT_DESCRIPTOR *imp;
    MEMORY_BASIC_INFORMATION mi;
    DWORD rva, size;
    int n = 0;
    if (!base) return 0;
    if (!VirtualQuery(base, &mi, sizeof(mi)) || mi.State != MEM_COMMIT) return 0;
    if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0 || dos->e_lfanew > 4096) return 0;
    nt = (IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    if (nt->Signature != IMAGE_NT_SIGNATURE) return 0;
    rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    size = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size;
    if (!rva || !size) return 0;
    for (imp = (IMAGE_IMPORT_DESCRIPTOR *)(base + rva); imp->Name && imp->FirstThunk; imp++) {
        const char *nm = (const char *)(base + imp->Name);
        DWORD *t;
        if (_stricmp(nm, "coredll.dll") && _stricmp(nm, "coredll")) continue;
        for (t = (DWORD *)(base + imp->FirstThunk); *t; t++) {
            DWORD nv = 0;
            if (*t == (DWORD)rWrite) nv = (DWORD)my_write;
            else if (*t == (DWORD)rOpen) nv = (DWORD)my_open;
            else if (*t == (DWORD)rClose) nv = (DWORD)my_close;
            if (nv) {
                DWORD old;
                if (VirtualProtect(t, 4, PAGE_READWRITE, &old)) {
                    *t = nv;
                    VirtualProtect(t, 4, old, &old);
                    n++;
                } else if (VirtualProtect(t, 4, PAGE_EXECUTE_READWRITE, &old)) {
                    *t = nv;
                    VirtualProtect(t, 4, old, &old);
                    n++;
                }
            }
        }
    }
    return n;
}

static int starts_with_windows(const WCHAR *p)
{
    return !_wcsnicmp(p, L"\\Windows\\", 9);
}

/*
 * M480Cap 이 대상 앱 안에서 부름 (PerformCallBack4).
 * pid: 대상 앱 프로세스 번호. 돌려줌: 바꾼 함수 개수 (이미 했으면 이전 값 + 0x10000)
 */
static int g_patched;
__declspec(dllexport) DWORD HookInit(DWORD pid)
{
    HMODULE core, th;
    PFN_Snap pSnap = NULL;
    PFN_Mod pM1 = NULL, pM2 = NULL;
    PFN_Proc pP1 = NULL, pP2 = NULL;
    PFN_CloseSnap pCl = NULL;
    BYTE *exeBase = NULL;
    if (g_inited) return 0x10000 | (DWORD)g_patched;
    g_inited = 1;
    g_pid = pid;
    if (!g_csInit) { InitializeCriticalSection(&g_cs); g_csInit = 1; }
    core = GetModuleHandleW(L"coredll.dll");
    if (!core) return 0;
    rOpen = (PFN_wOpen)GetProcAddressW(core, L"waveOutOpen");
    rWrite = (PFN_wWrite)GetProcAddressW(core, L"waveOutWrite");
    rClose = (PFN_wClose)GetProcAddressW(core, L"waveOutClose");
    rPos = (PFN_wPos)GetProcAddressW(core, L"waveOutGetPosition");
    if (!rOpen || !rWrite || !rClose) return 0;
    g_map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, sizeof(CapShm), CAP_SHM_NAME);
    if (g_map) g_shm = (CapShm *)MapViewOfFile(g_map, FILE_MAP_ALL_ACCESS, 0, 0, 0);
    if (!g_shm) return 0;

    th = LoadLibraryW(L"toolhelp.dll");
    if (th) {
        pSnap = (PFN_Snap)GetProcAddressW(th, L"CreateToolhelp32Snapshot");
        pM1 = (PFN_Mod)GetProcAddressW(th, L"Module32First");
        pM2 = (PFN_Mod)GetProcAddressW(th, L"Module32Next");
        pP1 = (PFN_Proc)GetProcAddressW(th, L"Process32First");
        pP2 = (PFN_Proc)GetProcAddressW(th, L"Process32Next");
        pCl = (PFN_CloseSnap)GetProcAddressW(th, L"CloseToolhelp32Snapshot");
    }
    /* exe: 프로세스 자리(slot) 시작 + 0x10000 */
    if (pSnap && pP1 && pP2) {
        HANDLE s = pSnap(TH32CS_SNAPPROCESS, 0);
        if (s != INVALID_HANDLE_VALUE) {
            PROCESSENTRY32 pe;
            memset(&pe, 0, sizeof(pe));
            pe.dwSize = sizeof(pe);
            if (pP1(s, &pe)) do {
                if (pe.th32ProcessID == pid) { exeBase = (BYTE *)pe.th32MemoryBase + 0x10000; break; }
            } while (pP2(s, &pe));
            if (pCl) pCl(s); else CloseHandle(s);
        }
    }
    g_patched = patch_module(exeBase);
    if (!g_patched) g_patched = patch_module((BYTE *)0x10000);   /* 지금 자리 기준 주소 */
    g_shm->d_exe = (DWORD)g_patched;
    g_shm->d_mods = 0; g_shm->d_flags = 0; g_shm->d_dll = 0;
    /* 앱 폴더의 DLL (SDL.dll 같은 것) */
    if (pSnap && pM1 && pM2) {
        HANDLE s = pSnap(TH32CS_SNAPMODULE, pid);
        if (s != INVALID_HANDLE_VALUE) {
            MODULEENTRY32 me;
            HMODULE self = GetModuleHandleW(L"M480CapHook.dll");
            memset(&me, 0, sizeof(me));
            me.dwSize = sizeof(me);
            if (pM1(s, &me)) do {
                int k;
                WCHAR low[MAX_PATH];
                g_shm->d_mods++;
                for (k = 0; me.szModule[k] && k < MAX_PATH - 1; k++)
                    low[k] = (me.szModule[k] >= 'A' && me.szModule[k] <= 'Z') ? me.szModule[k] + 32 : me.szModule[k];
                low[k] = 0;
                if (wcsstr(low, L"dsound")) g_shm->d_flags |= 1;
                if (wcsstr(low, L"sdl")) g_shm->d_flags |= 2;
                if (!wcsncmp(low, L"gx", 2)) g_shm->d_flags |= 4;
                if (me.hModule == self || starts_with_windows(me.szExePath) || !me.szExePath[0]) continue;
                k = patch_module(me.modBaseAddr);
                g_patched += k;
                g_shm->d_dll += (DWORD)k;
            } while (pM2(s, &me));
            if (pCl) pCl(s); else CloseHandle(s);
        }
    }
    g_shm->hooked++;
    return (DWORD)g_patched;
}

BOOL WINAPI DllMain(HANDLE h, DWORD reason, LPVOID r)
{
    (void)h; (void)reason; (void)r;
    return TRUE;
}
