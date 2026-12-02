/* main.c - M480 라디오 (SCH-M480, Windows Mobile 6.1)
 *
 * 인터넷으로 국내 방송사 라디오(KBS·MBC·SBS·EBS·CBS 등)를 실시간으로 듣는 앱.
 * 화면 모양과 소리 내보내는 방식은 M480 뮤직과 같다:
 *  - 22050Hz 16bit 로 낮춰 출력, 레벨 낮춤 + 리미터, 저음 컷 → 이어폰에서 깨지지 않게
 *  - 블루투스 이어폰이면 44.1kHz 스테레오
 *  - 화면을 꺼도 계속 들림 (무인 모드)
 */
#ifndef PREVIEW_LINUX
#include <winsock2.h>
#include <windows.h>
#include <mmsystem.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "engine.h"
#include "chan.h"
#include "fetch.h"
#ifndef PREVIEW
#include "util.h"
#include "net.h"
#include "tubelog.h"
#endif

#define APP_CLASS   L"M480RadioWnd"
#define APP_TITLE   L"M480 라디오"
#define APP_VER     L"0.1"
#define LIST_FILE   L"m480radio_channels.txt"
#define SET_FILE    L"m480radio.dat"
#define LIST_URL    "https://raw.githubusercontent.com/skiqac2-spec/M480-APP/main/M480Radio/m480radio_channels.txt"

#define WM_APP_LIST   (WM_APP + 5)    /* 새 채널 목록 (lParam = ChanList*) */
#define WM_APP_REMOTE (WM_APP + 30)   /* 다른 앱에서 조작: 1 재생/정지 2 다음 3 이전 */

#define NBUF 8                        /* 200ms × 8 */

/* ------------------------------------------------------------ 음질 단계 */
typedef struct { int rate, ch; const wchar_t *name; } QLevel;
static const QLevel g_levels[4] = {
    { 44100, 2, L"높음" },
    { 22050, 2, L"보통" },
    { 22050, 1, L"낮음" },
    { 11025, 1, L"최저" },
};
static const int g_levelPct[4] = { 45, 60, 75, 90 };
static const wchar_t *g_levelPctName[4] = { L"작게", L"보통", L"크게", L"최대" };
static const int g_sleepMin[6] = { 0, 15, 30, 60, 90, 120 };

/* ------------------------------------------------------------ 설정 */
#define MAX_FAV 64
typedef struct {
    DWORD magic;
    int qmode;        /* 0 자동, 1..4 고정 */
    int earphone;
    int levelIdx;
    int btMode;       /* 0 자동 1 켬44.1 2 끔 3 켬48 4 켬32 5 켬22 */
    int autoLevel;
    int tab;          /* 0 전체 1 즐겨찾기 */
    unsigned lastChan;/* 마지막 채널 (이름 해시) */
    int nfav;
    unsigned fav[MAX_FAV];
} Settings;
#define SET_MAGIC 0x4D345231 /* 'M4R1' */
static Settings g_set = { SET_MAGIC, 0, 1, 1, 0, 1, 0, 0, 0, { 0 } };
static wchar_t g_exeDir[MAX_PATH];

/* ------------------------------------------------------------ 채널 목록 */
static ChanList *g_list;
static int g_listFromFile;

static unsigned chan_hash(const Channel *c)
{
    unsigned h = 5381;
    const char *s;
    for (s = c->group; *s; s++) h = h * 33 + (unsigned char)*s;
    h = h * 33 + '|';
    for (s = c->name; *s; s++) h = h * 33 + (unsigned char)*s;
    return h ? h : 1;
}

static int is_fav(const Channel *c)
{
    unsigned h = chan_hash(c);
    int i;
    for (i = 0; i < g_set.nfav; i++) if (g_set.fav[i] == h) return 1;
    return 0;
}

static void toggle_fav(const Channel *c)
{
    unsigned h = chan_hash(c);
    int i;
    for (i = 0; i < g_set.nfav; i++) if (g_set.fav[i] == h) {
        memmove(g_set.fav + i, g_set.fav + i + 1, sizeof(unsigned) * (size_t)(g_set.nfav - i - 1));
        g_set.nfav--;
        return;
    }
    if (g_set.nfav < MAX_FAV) g_set.fav[g_set.nfav++] = h;
}

/* ------------------------------------------------------------ 오디오 스레드 공유 상태 */
enum { CMD_PLAY = 1, CMD_STOP, CMD_RECONFIG, CMD_QUIT };
typedef struct { int cmd; int arg; Channel ch; } Cmd;
#define CMDQ 6
static Cmd g_cmdq[CMDQ];
static int g_cmdHead, g_cmdTail;
static CRITICAL_SECTION g_cs;
static HANDLE g_cmdEvent, g_waveEvent, g_audioThread;
static Engine *g_en;

typedef struct {
    int on;               /* 재생(연결 시도 포함) 중 */
    int outRate, outCh, level;
    int bt, btDetected;
    int openFailed;
    int reopens;
    wchar_t err[80];      /* 멈춘 이유 (마지막 오류) */
} Status;
static Status g_st;
static HWND g_hwnd;

static void post_cmd(int cmd, int arg, const Channel *c)
{
    EnterCriticalSection(&g_cs);
    if (((g_cmdTail + 1) % CMDQ) != g_cmdHead) {
        g_cmdq[g_cmdTail].cmd = cmd;
        g_cmdq[g_cmdTail].arg = arg;
        if (c) g_cmdq[g_cmdTail].ch = *c;
        g_cmdTail = (g_cmdTail + 1) % CMDQ;
    }
    LeaveCriticalSection(&g_cs);
    SetEvent(g_cmdEvent);
}

static void u2w(const char *s, wchar_t *o, int n)
{
    int r = MultiByteToWideChar(CP_UTF8, 0, s, -1, o, n);
    if (r <= 0) o[0] = 0;
    o[n - 1] = 0;
#ifndef PREVIEW
    glyph_fix(o);
#endif
}

/* ============================================================ 전원 관리 (M480 뮤직과 같음) */
typedef BOOL (WINAPI *PFN_PPN)(DWORD, DWORD);
typedef HANDLE (WINAPI *PFN_SPR)(PVOID, int, ULONG, PVOID, ULONG);
typedef DWORD (WINAPI *PFN_RPR)(HANDLE);
static PFN_PPN pPowerPolicyNotify;
static PFN_SPR pSetPowerRequirement;
static PFN_RPR pReleasePowerRequirement;
static HANDLE g_powerReq;
static int g_unattended, g_powerBt;

static void power_init(void)
{
#ifdef _WIN32_WCE
    HMODULE h = LoadLibraryW(L"coredll.dll");
    if (!h) return;
    pPowerPolicyNotify = (PFN_PPN)GetProcAddressW(h, L"PowerPolicyNotify");
    pSetPowerRequirement = (PFN_SPR)GetProcAddressW(h, L"SetPowerRequirement");
    pReleasePowerRequirement = (PFN_RPR)GetProcAddressW(h, L"ReleasePowerRequirement");
#endif
}

static void power_keep(int on)
{
    if (on && g_powerBt && g_powerReq) {
        if (pReleasePowerRequirement) pReleasePowerRequirement(g_powerReq);
        g_powerReq = NULL;
    }
    if (on && !g_powerBt && !g_powerReq && pSetPowerRequirement)
        g_powerReq = pSetPowerRequirement((PVOID)L"wav1:", 0, 0x00000001 | 0x00001000, NULL, 0);
    if (on && !g_unattended) {
        if (pPowerPolicyNotify) pPowerPolicyNotify(0x0003 /* PPN_UNATTENDEDMODE */, TRUE);
        g_unattended = 1;
    } else if (!on && (g_unattended || g_powerReq)) {
        if (pPowerPolicyNotify && g_unattended) pPowerPolicyNotify(0x0003, FALSE);
        if (pReleasePowerRequirement && g_powerReq) pReleasePowerRequirement(g_powerReq);
        g_powerReq = NULL;
        g_unattended = 0;
    }
}

/* ============================================================ 오디오 스레드 */
typedef struct {
    HWAVEOUT hwo;
    int outRate, outCh, bufFrames;
    WAVEHDR hdr[NBUF];
    short *buf[NBUF];
    int queued[NBUF];
    int silent[NBUF];
    int playing;
    Channel ch;
    int curLevel;
    UINT devCount, devBase;
    int btDetected;
    DWORD lastPoll, lastDone, lastReopen, lastDrop, startTick;
    int prio;
} Audio;
static Audio A;

static void out_close(void)
{
    int i;
    if (!A.hwo) return;
    waveOutReset(A.hwo);
    for (i = 0; i < NBUF; i++) {
        if (A.hdr[i].dwFlags & WHDR_PREPARED) waveOutUnprepareHeader(A.hwo, &A.hdr[i], sizeof(WAVEHDR));
        free(A.buf[i]); A.buf[i] = NULL;
        A.queued[i] = 0;
    }
    waveOutClose(A.hwo);
    A.hwo = NULL;
    A.outRate = A.outCh = 0;
}

static int out_open(int rate, int ch)
{
    WAVEFORMATEX wf;
    int i;
    if (A.hwo && A.outRate == rate && A.outCh == ch) return 1;
    out_close();
    memset(&wf, 0, sizeof(wf));
    wf.wFormatTag = WAVE_FORMAT_PCM;
    wf.nChannels = (WORD)ch;
    wf.nSamplesPerSec = (DWORD)rate;
    wf.wBitsPerSample = 16;
    wf.nBlockAlign = (WORD)(2 * ch);
    wf.nAvgBytesPerSec = (DWORD)(rate * 2 * ch);
    if (waveOutOpen(&A.hwo, WAVE_MAPPER, &wf, (DWORD_PTR)g_waveEvent, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
        A.hwo = NULL;
        return 0;
    }
    A.outRate = rate;
    A.outCh = ch;
    A.bufFrames = (rate / 5) & ~511;
    for (i = 0; i < NBUF; i++) {
        A.buf[i] = (short *)malloc((size_t)(A.bufFrames * ch) * sizeof(short));
        memset(&A.hdr[i], 0, sizeof(WAVEHDR));
        A.hdr[i].lpData = (LPSTR)A.buf[i];
        A.hdr[i].dwBufferLength = (DWORD)(A.bufFrames * ch * 2);
        waveOutPrepareHeader(A.hwo, &A.hdr[i], sizeof(WAVEHDR));
        A.queued[i] = 0;
    }
    return 1;
}

static int open_any(int rate, int ch)
{
    return out_open(rate, ch) || out_open(44100, 2) || out_open(48000, 2) || out_open(22050, 2) || out_open(11025, 1);
}

static int lc_has(const wchar_t *s, const char *needle)
{
    int i, j;
    for (i = 0; s[i]; i++) {
        for (j = 0; needle[j]; j++) {
            wchar_t c = s[i + j];
            if (c >= L'A' && c <= L'Z') c = (wchar_t)(c + 32);
            if (!c || c != (wchar_t)needle[j]) break;
        }
        if (!needle[j]) return 1;
    }
    return 0;
}

static int bt_detect(UINT n)
{
    UINT i;
    for (i = 0; i < n && i < 16; i++) {
        WAVEOUTCAPS wc;
        memset(&wc, 0, sizeof(wc));
        if (waveOutGetDevCaps(i, &wc, sizeof(wc)) == MMSYSERR_NOERROR) {
            const wchar_t *nm = wc.szPname;
            if (lc_has(nm, "bluetooth") || lc_has(nm, "a2dp") || lc_has(nm, "bt ") || lc_has(nm, "bt_") ||
                wcsstr(nm, L"블루투스")) return 1;
        }
    }
    return n > A.devBase;
}

static int bt_active(void)
{
    if (g_set.btMode == 2) return 0;
    if (g_set.btMode != 0) return 1;
    return A.btDetected;
}

static int bt_rate(void)
{
    switch (g_set.btMode) {
    case 3: return 48000;
    case 4: return 32000;
    case 5: return 22050;
    default: return 44100;
    }
}

static int level_now(void) { return g_set.qmode == 0 ? A.curLevel : g_set.qmode - 1; }

static void publish(void)
{
    EnterCriticalSection(&g_cs);
    g_st.on = A.playing;
    g_st.outRate = A.outRate;
    g_st.outCh = A.outCh;
    g_st.level = A.curLevel;
    g_st.bt = bt_active();
    g_st.btDetected = A.btDetected;
    LeaveCriticalSection(&g_cs);
}

static void set_err(const wchar_t *s)
{
    EnterCriticalSection(&g_cs);
    if (s) { wcsncpy(g_st.err, s, 79); g_st.err[79] = 0; } else g_st.err[0] = 0;
    LeaveCriticalSection(&g_cs);
}

/* 채널 (다시) 시작: 출력 장치 열고 엔진 시작 */
static void start_stream(void)
{
    EnCfg cfg;
    int lvl = level_now();
    int rate = g_levels[lvl].rate, ch = g_levels[lvl].ch;
    if (bt_active()) { rate = bt_rate(); ch = 2; }
    out_close();     /* 매번 새로 열어야 그 사이 연결된 블루투스로 소리가 감 */
    if (!open_any(rate, ch)) {
        EnterCriticalSection(&g_cs); g_st.openFailed = 1; LeaveCriticalSection(&g_cs);
        set_err(L"오디오 장치를 열 수 없음");
        A.playing = 0;
        en_stop(g_en);
        power_keep(0);
        return;
    }
    EnterCriticalSection(&g_cs); g_st.openFailed = 0; LeaveCriticalSection(&g_cs);
    memset(&cfg, 0, sizeof cfg);
    cfg.outRate = A.outRate;
    cfg.outCh = A.outCh;
    cfg.levelPct = g_levelPct[g_set.levelIdx & 3];
    cfg.hpfHz = g_set.earphone ? 90 : 160;
    cfg.prebufMs = 2500;
    cfg.maxBw = 200000;
    en_play(g_en, &A.ch, &cfg);
    A.playing = 1;
    A.lastDone = GetTickCount();
    A.startTick = GetTickCount();
    set_err(NULL);
    power_keep(1);
    waveOutRestart(A.hwo);
}

static void stop_stream(void)
{
    int i;
    en_stop(g_en);
    if (A.hwo) {
        waveOutReset(A.hwo);
        for (i = 0; i < NBUF; i++) A.queued[i] = 0;
    }
    out_close();
    A.playing = 0;
    power_keep(0);
}

static void write_buf(int i, int frames, int silent)
{
    A.hdr[i].dwBufferLength = (DWORD)(frames * A.outCh * 2);
    A.hdr[i].dwFlags &= ~WHDR_DONE;
    if (waveOutWrite(A.hwo, &A.hdr[i], sizeof(WAVEHDR)) == MMSYSERR_NOERROR) {
        A.queued[i] = 1;
        A.silent[i] = silent;
    }
}

static void service(void)
{
    int i, queuedNow = 0, sound = 0, freed = 0;
    EnStatus es;
    for (i = 0; i < NBUF; i++) {
        if (A.queued[i] && (A.hdr[i].dwFlags & WHDR_DONE)) { A.queued[i] = 0; freed++; }
        if (A.queued[i]) { queuedNow++; if (!A.silent[i]) sound++; }
    }
    if (freed) A.lastDone = GetTickCount();
    else if (queuedNow > 0 && GetTickCount() - A.lastDone > 6000 && GetTickCount() - A.lastReopen > 20000) {
        /* 6초 넘게 버퍼가 안 끝남 = 출력 장치가 바뀌었거나 멈춤 → 다시 열기 */
        A.lastReopen = GetTickCount();
        EnterCriticalSection(&g_cs); g_st.reopens++; LeaveCriticalSection(&g_cs);
        start_stream();
        return;
    }
    for (i = 0; i < NBUF; i++) {
        int n;
        if (A.queued[i]) continue;
        n = en_read(g_en, A.buf[i], A.bufFrames);
        if (n > 0) {
            if (n < A.bufFrames) memset(A.buf[i] + n * A.outCh, 0, (size_t)((A.bufFrames - n) * A.outCh) * sizeof(short));
            write_buf(i, A.bufFrames, 0);
            sound++;
        } else {
            /* 버퍼링 중: 조용한 소리를 조금만 넣어 장치를 계속 돌림 (블루투스 끊김 방지) */
            if (queuedNow + sound >= 2) break;
            memset(A.buf[i], 0, (size_t)(A.bufFrames * A.outCh) * sizeof(short));
            write_buf(i, A.bufFrames / 2, 1);
            queuedNow++;
            break;
        }
    }
    en_status(g_en, &es);
    if (es.state == EN_ERROR) {
        wchar_t w[80];
        u2w(es.msg, w, 80);
        stop_stream();
        set_err(w);
        return;
    }
    /* 디코딩이 재생 시간의 75% 이상 CPU 를 쓰면 (자동 음질일 때) 한 단계 낮춤 */
    if (g_set.qmode == 0 && !bt_active() && es.loadPct >= 75 && A.curLevel < 3 &&
        GetTickCount() - A.lastDrop > 20000 && GetTickCount() - A.startTick > 10000) {
        A.lastDrop = GetTickCount();
        A.curLevel++;
        g_set.autoLevel = A.curLevel;
        start_stream();
    }
}

static DWORD WINAPI audio_thread(LPVOID unused)
{
    (void)unused;
    A.prio = THREAD_PRIORITY_ABOVE_NORMAL;
    SetThreadPriority(GetCurrentThread(), A.prio);
    A.curLevel = (g_set.autoLevel >= 1 && g_set.autoLevel <= 3) ? g_set.autoLevel : 1;
    A.devCount = waveOutGetNumDevs();
    A.devBase = 0xFFFF;
    A.btDetected = bt_detect(A.devCount);
    A.devBase = A.btDetected ? A.devCount - 1 : A.devCount;
    A.lastPoll = GetTickCount();
    for (;;) {
        Cmd c;
        int have;
        {
            HANDLE hs[2];
            hs[0] = g_cmdEvent; hs[1] = g_waveEvent;
            WaitForMultipleObjects(2, hs, FALSE, A.playing ? 50 : 400);
        }
        for (;;) {
            EnterCriticalSection(&g_cs);
            have = (g_cmdHead != g_cmdTail);
            if (have) { c = g_cmdq[g_cmdHead]; g_cmdHead = (g_cmdHead + 1) % CMDQ; }
            LeaveCriticalSection(&g_cs);
            if (!have) break;
            switch (c.cmd) {
            case CMD_PLAY:
                A.ch = c.ch;
                start_stream();
                break;
            case CMD_STOP:
                stop_stream();
                set_err(NULL);
                break;
            case CMD_RECONFIG:
                if (g_set.qmode != 0) A.curLevel = g_set.qmode - 1;
                else if (c.arg >= 0) A.curLevel = c.arg;
                if (c.arg == -2) A.btDetected = bt_detect(A.devCount);
                if (A.playing) start_stream();
                break;
            case CMD_QUIT:
                stop_stream();
                return 0;
            }
        }
        /* 1.5초마다 출력 장치 수 확인 (블루투스 연결/해제) */
        if (GetTickCount() - A.lastPoll > 1500) {
            UINT n = waveOutGetNumDevs();
            A.lastPoll = GetTickCount();
            if (n != A.devCount) {
                A.devCount = n;
                A.btDetected = bt_detect(n);
                if (A.playing) start_stream();
            }
        }
        {
            int want = bt_active() ? THREAD_PRIORITY_NORMAL : THREAD_PRIORITY_ABOVE_NORMAL;
            if (want != A.prio) { SetThreadPriority(GetCurrentThread(), want); A.prio = want; }
            if (g_powerBt != bt_active()) {
                g_powerBt = bt_active();
                if (A.playing) power_keep(1);
            }
        }
        if (A.playing && A.hwo) service();
        publish();
    }
}

/* ============================================================ 파일 */
static void path_in_exe_dir(wchar_t *out, const wchar_t *name)
{
    wcscpy(out, g_exeDir);
    wcscat(out, name);
}

static void save_settings(void)
{
    wchar_t p[MAX_PATH];
    FILE *f;
    path_in_exe_dir(p, SET_FILE);
    f = _wfopen(p, L"wb");
    if (!f) return;
    fwrite(&g_set, sizeof(g_set), 1, f);
    fclose(f);
}

static void load_settings(void)
{
    wchar_t p[MAX_PATH];
    FILE *f;
    Settings s;
    path_in_exe_dir(p, SET_FILE);
    f = _wfopen(p, L"rb");
    if (!f) return;
    if (fread(&s, sizeof(s), 1, f) == 1 && s.magic == SET_MAGIC) {
        if (s.nfav < 0 || s.nfav > MAX_FAV) s.nfav = 0;
        g_set = s;
    }
    fclose(f);
}

static char *read_file(const wchar_t *path, long *len)
{
    FILE *f = _wfopen(path, L"rb");
    char *b;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n <= 0 || n > 512 * 1024) { fclose(f); return NULL; }
    b = (char *)malloc((size_t)n + 1);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    if (b) b[n] = 0;
    fclose(f);
    if (len) *len = n;
    return b;
}

/* 폰에 저장된 목록과 내장 목록 중 판 번호가 높은 것 */
static void load_list(void)
{
    wchar_t p[MAX_PATH];
    char *t;
    ChanList *fl = (ChanList *)calloc(1, sizeof(ChanList));
    g_list = (ChanList *)calloc(1, sizeof(ChanList));
    chan_parse(chan_builtin(), g_list);
    path_in_exe_dir(p, LIST_FILE);
    t = read_file(p, NULL);
    if (t && fl && chan_parse(t, fl) > 0 && fl->ver >= g_list->ver) {
        ChanList *tmp = g_list;
        g_list = fl;
        fl = tmp;
        g_listFromFile = 1;
    }
    free(t);
    free(fl);
}

/* ---------------------------------------------------------------- 목록 업데이트 스레드 */
static volatile int g_updBusy;
static DWORD WINAPI update_thread(LPVOID arg)
{
    Fetch *f = fetch_new();
    RBuf b;
    char err[160];
    int st, verbose = (int)(LONG_PTR)arg;
    ChanList *nl = (ChanList *)calloc(1, sizeof(ChanList));
    memset(&b, 0, sizeof b);
    st = f ? fetch_get(f, LIST_URL, &b, 256 * 1024, err, sizeof err) : 0;
    if (st == 200 && nl && b.p && chan_parse((const char *)b.p, nl) > 0) {
        if (nl->ver > g_list->ver || (verbose && nl->ver == g_list->ver)) {
            wchar_t p[MAX_PATH];
            FILE *o;
            path_in_exe_dir(p, LIST_FILE);
            o = _wfopen(p, L"wb");
            if (o) { fwrite(b.p, 1, (size_t)b.len, o); fclose(o); }
            PostMessageW(g_hwnd, WM_APP_LIST, nl->ver > g_list->ver ? 1 : 0, (LPARAM)nl);
            nl = NULL;
        } else {
            PostMessageW(g_hwnd, WM_APP_LIST, 2 | (verbose << 4), 0);    /* 이미 최신 */
        }
    } else {
        PostMessageW(g_hwnd, WM_APP_LIST, 3 | (verbose << 4), 0);        /* 실패 */
    }
    free(nl);
    rb_free(&b);
    if (f) fetch_free(f);
    g_updBusy = 0;
    return 0;
}

static void start_update(int verbose)
{
    HANDLE th;
    if (g_updBusy) return;
    g_updBusy = 1;
    th = CreateThread(NULL, 0x10000, update_thread, (LPVOID)(LONG_PTR)verbose, 0, NULL);
    if (th) CloseHandle(th); else g_updBusy = 0;
}

/* ============================================================ 화면 */
#define SCR_LIST 0
#define SCR_NOW  1
#define SCR_SET  2

#define C_BG      RGB(12, 12, 14)
#define C_CARD    RGB(30, 30, 34)
#define C_PRESS   RGB(46, 46, 52)
#define C_TEXT    RGB(246, 246, 248)
#define C_SUB     RGB(150, 150, 158)
#define C_DIM     RGB(105, 105, 112)
#define C_SEP     RGB(38, 38, 42)
#define C_ACCENT  RGB(255, 112, 84)
#define C_MINI    RGB(28, 28, 32)
#define C_LIVE    RGB(235, 64, 64)

static int g_scale = 1;
#define S(x) ((x) * g_scale)

static HFONT fTitle, fHead, fBold, fNorm, fSmall, fTiny, fBadgeS, fBadgeB;
static int W, H;
static int g_scr = SCR_LIST;
static int g_cur = -1;                /* 지금 채널 (g_list 번호) */
static int g_sel = -1, g_selVisible;
static int g_scroll[3];
static int g_rows[MAX_CHAN], g_nrows;
static RECT g_hit[4];                 /* 머리말: 탭0, 탭1, ••• */
static HBITMAP g_bb;
static unsigned short *g_bbBits;
static int g_bbStride, g_bbW, g_bbH;
static DWORD g_tick;
static DWORD g_sleepEnd;              /* 꺼짐 예약 시각 (0 = 없음) */
static int g_sleepIdx;
static wchar_t g_toast[80];
static DWORD g_toastEnd;

static int L_listTop, L_listBot, L_rowH, L_miniH;
static int N_art, N_artX, N_artY, N_txtX, N_txtY, N_txtW, N_ctrlY, N_chipY;

static int t_down, t_drag, t_y0, t_lastY, t_prevY, t_scroll0, t_pressRow = -1;
static DWORD t_lastT, t_prevT;
static int t_vel;

static const COLORREF g_pal[8][2] = {
    { RGB(236, 72, 98),  RGB(120, 24, 60) },
    { RGB(255, 140, 60), RGB(150, 50, 20) },
    { RGB(90, 160, 255), RGB(30, 50, 140) },
    { RGB(120, 210, 150), RGB(20, 90, 70) },
    { RGB(180, 110, 255), RGB(70, 30, 140) },
    { RGB(255, 200, 70), RGB(160, 90, 10) },
    { RGB(70, 200, 220), RGB(20, 80, 110) },
    { RGB(240, 110, 180), RGB(110, 30, 90) },
};

static Status get_status(void)
{
    Status st;
    EnterCriticalSection(&g_cs); st = g_st; LeaveCriticalSection(&g_cs);
    return st;
}

static void toast(const wchar_t *s)
{
    wcsncpy(g_toast, s, 79);
    g_toast[79] = 0;
    g_toastEnd = GetTickCount() + 2500;
}

static void build_rows(void)
{
    int i;
    g_nrows = 0;
    for (i = 0; i < g_list->n; i++)
        if (g_set.tab == 0 || is_fav(&g_list->ch[i])) g_rows[g_nrows++] = i;
}

static int find_chan(unsigned h)
{
    int i;
    for (i = 0; i < g_list->n; i++) if (chan_hash(&g_list->ch[i]) == h) return i;
    return -1;
}

/* ---------------------------------------------------------------- 그리기 도구 */
static COLORREF mix(COLORREF a, COLORREF b, int t256)
{
    int r = (GetRValue(a) * (256 - t256) + GetRValue(b) * t256) >> 8;
    int g = (GetGValue(a) * (256 - t256) + GetGValue(b) * t256) >> 8;
    int bl = (GetBValue(a) * (256 - t256) + GetBValue(b) * t256) >> 8;
    return RGB(r, g, bl);
}

static void fill(HDC dc, int x, int y, int w, int h, COLORREF c)
{
    RECT r;
    HBRUSH b = CreateSolidBrush(c);
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    FillRect(dc, &r, b);
    DeleteObject(b);
}

static void rrect(HDC dc, int x, int y, int w, int h, int rad, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN op = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
    ob = (HBRUSH)SelectObject(dc, b);
    RoundRect(dc, x, y, x + w + 1, y + h + 1, rad * 2, rad * 2);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
}

static void circle(HDC dc, int cx, int cy, int r, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN op = (HPEN)SelectObject(dc, GetStockObject(NULL_PEN));
    ob = (HBRUSH)SelectObject(dc, b);
    Ellipse(dc, cx - r, cy - r, cx + r + 1, cy + r + 1);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
}

static void poly(HDC dc, POINT *p, int n, COLORREF c)
{
    HBRUSH b = CreateSolidBrush(c), ob;
    HPEN pen = CreatePen(PS_SOLID, 1, c), op;
    ob = (HBRUSH)SelectObject(dc, b);
    op = (HPEN)SelectObject(dc, pen);
    Polygon(dc, p, n);
    SelectObject(dc, ob);
    SelectObject(dc, op);
    DeleteObject(b);
    DeleteObject(pen);
}

static void lines(HDC dc, POINT *p, int n, int width, COLORREF c)
{
    HPEN pen = CreatePen(PS_SOLID, width, c), op;
    op = (HPEN)SelectObject(dc, pen);
    Polyline(dc, p, n);
    SelectObject(dc, op);
    DeleteObject(pen);
}

static void text(HDC dc, const wchar_t *s, int x, int y, int w, int h, HFONT f, COLORREF c, UINT fmt)
{
    RECT r;
    r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
    SelectObject(dc, f);
    SetTextColor(dc, c);
    DrawTextW(dc, s, -1, &r, fmt | DT_NOPREFIX);
}
#define TL (DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS)
#define TC (DT_CENTER | DT_SINGLELINE | DT_VCENTER)
#define TR (DT_RIGHT | DT_SINGLELINE | DT_VCENTER)

static int text_w(HDC dc, const wchar_t *s, HFONT f)
{
    RECT r;
    r.left = r.top = 0; r.right = 2000; r.bottom = 100;
    SelectObject(dc, f);
    DrawTextW(dc, s, -1, &r, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
    return r.right;
}

static void icon_play(HDC dc, int cx, int cy, int sz, COLORREF c)
{
    POINT p[3];
    p[0].x = cx - sz * 4 / 10; p[0].y = cy - sz / 2;
    p[1].x = cx - sz * 4 / 10; p[1].y = cy + sz / 2;
    p[2].x = cx + sz / 2;      p[2].y = cy;
    poly(dc, p, 3, c);
}

static void icon_stop(HDC dc, int cx, int cy, int sz, COLORREF c)
{
    rrect(dc, cx - sz / 2, cy - sz / 2, sz, sz, S(2), c);
}

static void icon_skip(HDC dc, int cx, int cy, int sz, int dir, COLORREF c)
{
    POINT p[3];
    int h = sz / 2, w = sz / 2, k;
    for (k = 0; k < 2; k++) {
        int x0 = cx + (k ? 0 : -w) * dir;
        p[0].x = x0;            p[0].y = cy - h;
        p[1].x = x0;            p[1].y = cy + h;
        p[2].x = x0 + w * dir;  p[2].y = cy;
        poly(dc, p, 3, c);
    }
}

static void icon_dots(HDC dc, int cx, int cy, COLORREF c)
{
    circle(dc, cx - S(6), cy, S(2), c);
    circle(dc, cx, cy, S(2), c);
    circle(dc, cx + S(6), cy, S(2), c);
}

static void icon_chevron_down(HDC dc, int cx, int cy, COLORREF c)
{
    POINT p[3];
    p[0].x = cx - S(8); p[0].y = cy - S(3);
    p[1].x = cx;        p[1].y = cy + S(4);
    p[2].x = cx + S(8); p[2].y = cy - S(3);
    lines(dc, p, 3, S(3), c);
}

static void icon_chevron_left(HDC dc, int cx, int cy, COLORREF c)
{
    POINT p[3];
    p[0].x = cx + S(4); p[0].y = cy - S(8);
    p[1].x = cx - S(4); p[1].y = cy;
    p[2].x = cx + S(4); p[2].y = cy + S(8);
    lines(dc, p, 3, S(3), c);
}

static void icon_chevron_right(HDC dc, int cx, int cy, COLORREF c)
{
    POINT p[3];
    p[0].x = cx - S(3); p[0].y = cy - S(5);
    p[1].x = cx + S(2); p[1].y = cy;
    p[2].x = cx - S(3); p[2].y = cy + S(5);
    lines(dc, p, 3, S(2), c);
}

/* 별 (즐겨찾기) */
static void icon_star(HDC dc, int cx, int cy, int r, int filled, COLORREF c)
{
    /* 바깥 꼭짓점(위에서 시계 방향 72도 간격)과 그 사이 안쪽 꼭짓점(반지름 40%)의 단위 좌표 ×1000 */
    static const int ox[5] = { 0, 951, 588, -588, -951 }, oy[5] = { -1000, -309, 809, 809, -309 };
    static const int ix[5] = { 588, 951, 0, -951, -588 }, iy[5] = { -809, 309, 1000, 309, -809 };
    POINT p[11];
    int i;
    for (i = 0; i < 5; i++) {
        p[i * 2].x = cx + ox[i] * r / 1000;
        p[i * 2].y = cy + oy[i] * r / 1000;
        p[i * 2 + 1].x = cx + ix[i] * r * 40 / 100000;
        p[i * 2 + 1].y = cy + iy[i] * r * 40 / 100000;
    }
    if (filled) poly(dc, p, 10, c);
    else { p[10] = p[0]; lines(dc, p, 11, S(1) + (g_scale > 1), c); }
}

/* 방송 중 막대 애니메이션 */
static void draw_eq(HDC dc, int x, int y, int s, COLORREF c, int animate)
{
    static const int ph[8] = { 3, 6, 9, 7, 4, 8, 5, 9 };
    int bw = s / 8, gap = s / 12, i, total = bw * 3 + gap * 2;
    int x0 = x + (s - total) / 2, base = y + s * 3 / 4;
    for (i = 0; i < 3; i++) {
        int hh = animate ? ph[(g_tick + i * 3) & 7] : 4;
        hh = s * hh / 20;
        fill(dc, x0 + i * (bw + gap), base - hh, bw, hh, c);
    }
}

static void grad(HDC dc, int x, int y, int w, int h, COLORREF top, COLORREF bot)
{
    int i, steps = h / S(4);
    if (steps < 1) steps = 1;
    for (i = 0; i < steps; i++) {
        int y0 = y + h * i / steps, y1 = y + h * (i + 1) / steps;
        fill(dc, x, y0, w, y1 - y0, mix(top, bot, i * 256 / steps));
    }
}

static void round_corners(HDC dc, int x, int y, int s, int r, COLORREF bgTop, COLORREF bgBot)
{
    int dx, dy;
    for (dy = 0; dy < r; dy++)
        for (dx = 0; dx < r; dx++) {
            int ex = r - dx, ey = r - dy;
            if (ex * ex + ey * ey > r * r + r / 2) {
                SetPixel(dc, x + dx, y + dy, bgTop);
                SetPixel(dc, x + s - 1 - dx, y + dy, bgTop);
                SetPixel(dc, x + dx, y + s - 1 - dy, bgBot);
                SetPixel(dc, x + s - 1 - dx, y + s - 1 - dy, bgBot);
            }
        }
}

static unsigned group_hash(const Channel *c)
{
    unsigned h = 5381;
    const char *s;
    for (s = c->group; *s; s++) h = h * 33 + (unsigned char)*s;
    return h;
}

static const COLORREF *chan_pal(int idx)
{
    if (idx < 0 || idx >= g_list->n) return g_pal[2];
    return g_pal[(group_hash(&g_list->ch[idx]) >> 3) & 7];
}

/* 방송사 표시 (그라데이션 네모 + 방송사 글자) */
static void draw_badge(HDC dc, int idx, int x, int y, int s, int big, COLORREF bgTop, COLORREF bgBot)
{
    const COLORREF *p = chan_pal(idx);
    wchar_t g[24];
    int rad = big ? S(10) : S(5);
    grad(dc, x, y, s, s, p[0], p[1]);
    SetBkMode(dc, TRANSPARENT);
    if (idx >= 0 && idx < g_list->n) {
        u2w(g_list->ch[idx].group, g, 24);
        if (big) {
            wchar_t nm[64];
            text(dc, g, x, y + s / 2 - S(34), s, S(44), fBadgeB, RGB(255, 255, 255), TC);
            u2w(g_list->ch[idx].name, nm, 64);
            text(dc, nm, x + S(6), y + s / 2 + S(10), s - S(12), S(20), fBold, RGB(255, 255, 255), TC | DT_END_ELLIPSIS);
            /* 아래쪽 전파 무늬 */
            {
                int cx = x + s / 2, cy = y + s - S(22), k;
                for (k = 1; k <= 3; k++) {
                    POINT a[3];
                    int rr = S(5) * k;
                    a[0].x = cx - rr; a[0].y = cy - rr / 2;
                    a[1].x = cx;      a[1].y = cy - rr;
                    a[2].x = cx + rr; a[2].y = cy - rr / 2;
                    lines(dc, a, 3, S(2), mix(p[1], RGB(255, 255, 255), 150));
                }
                circle(dc, cx, cy, S(2), RGB(255, 255, 255));
            }
        } else {
            text(dc, g, x, y, s, s, wcslen(g) > 3 ? fTiny : fBadgeS, RGB(255, 255, 255), TC);
        }
    }
    round_corners(dc, x, y, s, rad, bgTop, bgBot);
}

/* ---------------------------------------------------------------- 레이아웃 */
static void layout(void)
{
    int fixed;
    L_rowH = S(44);
    L_miniH = S(50);
    L_listTop = S(46);
    L_listBot = H - ((g_cur >= 0) ? L_miniH : 0);

    fixed = S(38) + S(14) + S(56) + S(14) + S(28) + S(8);
    N_art = H - fixed;
    if (N_art > W / 2) N_art = W / 2;
    if (N_art < S(60)) N_art = S(60);
    N_artX = S(16);
    N_artY = S(38);
    N_txtX = N_artX + N_art + S(12);
    N_txtY = N_artY;
    N_txtW = W - N_txtX - S(12);
    N_ctrlY = N_artY + N_art + S(14) + S(28);
    N_chipY = N_ctrlY + S(28) + S(14);
    if (N_chipY + S(30) > H) N_chipY = H - S(32);
}

static int list_content_h(void) { return L_listTop + (g_nrows ? g_nrows : 3) * L_rowH; }
#define SET_ROWS   9
#define SET_GAP_Y(i) (((i) >= 5 ? S(14) : 0) + ((i) >= 8 ? S(14) : 0))
#define SET_ROWH S(40)
#define SET_TOP  S(48)

static int max_scroll(int scr)
{
    int m = 0;
    if (scr == SCR_LIST) m = list_content_h() - L_listBot;
    if (scr == SCR_SET) m = SET_TOP + SET_ROWS * SET_ROWH + S(28) + S(40) - H;
    return m > 0 ? m : 0;
}

static void clamp_scroll(int scr)
{
    int m = max_scroll(scr);
    if (g_scroll[scr] > m) g_scroll[scr] = m;
    if (g_scroll[scr] < 0) g_scroll[scr] = 0;
}

static void ensure_visible(int row)
{
    int top = L_listTop + row * L_rowH, view = L_listBot;
    if (row < 0) return;
    if (top < g_scroll[SCR_LIST]) g_scroll[SCR_LIST] = top;
    else if (top + L_rowH > g_scroll[SCR_LIST] + view) g_scroll[SCR_LIST] = top + L_rowH - view;
    clamp_scroll(SCR_LIST);
}

/* ---------------------------------------------------------------- 상태 글 */
/* 0 꺼짐, 1 연결 중/버퍼링, 2 방송 중, 3 오류 */
static int live_state(const Status *st, EnStatus *es, wchar_t *msg, int n)
{
    en_status(g_en, es);
    msg[0] = 0;
    if (!st->on) {
        if (st->err[0]) { wcsncpy(msg, st->err, n - 1); msg[n - 1] = 0; return 3; }
        return 0;
    }
    switch (es->state) {
    case EN_PLAY:
        _snwprintf(msg, n, L"생방송 · 여유 %d초", es->bufMs / 1000);
        msg[n - 1] = 0;
        return 2;
    case EN_BUFFER:
        if (es->bufMs > 0) { _snwprintf(msg, n, L"소리 모으는 중 %d%%", es->bufMs * 100 / 2500 > 99 ? 99 : es->bufMs * 100 / 2500); msg[n - 1] = 0; }
        else wcscpy(msg, L"버퍼링 중…");
        return 1;
    case EN_RETRY:
        u2w(es->msg[0] ? es->msg : "다시 연결 중", msg, n);
        return 1;
    case EN_ERROR:
        u2w(es->msg, msg, n);
        return 3;
    default:
        wcscpy(msg, L"연결 중…");
        return 1;
    }
}

static int sleep_left_min(void)
{
    long left;
    if (!g_sleepEnd) return 0;
    left = (long)(g_sleepEnd - GetTickCount());
    if (left <= 0) return 0;
    return (int)((left + 59999) / 60000);
}

/* ---------------------------------------------------------------- 채널 목록 화면 */
static void set_hit(int k, int x, int y, int w, int h)
{
    g_hit[k].left = x; g_hit[k].top = y; g_hit[k].right = x + w; g_hit[k].bottom = y + h;
}

static void paint_list(HDC dc, const Status *st)
{
    int i, first;
    int scroll = g_scroll[SCR_LIST];
    int hy = -scroll;
    int art = L_rowH - S(10);
    EnStatus es;
    wchar_t msg[96];
    int ls = live_state(st, &es, msg, 96);

    fill(dc, 0, 0, W, H, C_BG);
    SetBkMode(dc, TRANSPARENT);
    memset(g_hit, 0, sizeof(g_hit));

    /* 머리말 */
    if (hy + L_listTop > 0) {
        int cy = hy + L_listTop / 2, k, x = S(12);
        static const wchar_t *tabs[2] = { L"전체", L"즐겨찾기" };
        for (k = 0; k < 2; k++) {
            int tw = text_w(dc, tabs[k], fHead) + S(24);
            int on = (g_set.tab == k);
            rrect(dc, x, cy - S(15), tw, S(30), S(15), on ? RGB(245, 245, 248) : C_CARD);
            text(dc, tabs[k], x, cy - S(15), tw, S(30), fHead, on ? C_BG : C_SUB, TC);
            set_hit(k, x, hy, tw, L_listTop);
            x += tw + S(6);
        }
        icon_dots(dc, W - S(22), cy, C_ACCENT);
        set_hit(2, W - S(44), hy, S(44), L_listTop);
    }

    /* 목록 */
    if (g_nrows > 0) {
        first = (scroll - L_listTop) / L_rowH;
        if (first < 0) first = 0;
        for (i = first; i < g_nrows; i++) {
            int ry = L_listTop + i * L_rowH - scroll, c = g_rows[i], playing;
            COLORREF rowbg = C_BG;
            wchar_t t1[64], t2[64];
            if (ry >= L_listBot) break;
            if (ry + L_rowH <= 0) continue;
            if (i == t_pressRow || (i == g_sel && t_pressRow < 0 && g_selVisible)) rowbg = C_PRESS;
            fill(dc, 0, ry, W, L_rowH, rowbg);
            playing = (c == g_cur);
            draw_badge(dc, c, S(12), ry + S(5), art, 0, rowbg, rowbg);
            if (playing && st->on) draw_eq(dc, S(12), ry + S(5), art, RGB(255, 255, 255), ls == 2);
            u2w(g_list->ch[c].name, t1, 64);
            u2w(g_list->ch[c].sub, t2, 64);
            text(dc, t1, S(12) + art + S(10), ry + S(4), W - art - S(70), S(20), fBold, playing ? C_ACCENT : C_TEXT, TL);
            text(dc, t2, S(12) + art + S(10), ry + S(23), W - art - S(70), S(16), fSmall, C_SUB, TL);
            icon_star(dc, W - S(26), ry + L_rowH / 2, S(8), is_fav(&g_list->ch[c]), is_fav(&g_list->ch[c]) ? C_ACCENT : C_DIM);
            fill(dc, S(12) + art + S(10), ry + L_rowH - 1, W, 1, C_SEP);
        }
        if (max_scroll(SCR_LIST) > 0) {
            int view = L_listBot, th = view * view / list_content_h(), ty;
            if (th < S(24)) th = S(24);
            ty = (view - th) * scroll / max_scroll(SCR_LIST);
            rrect(dc, W - S(4), ty, S(3), th, S(1), t_drag ? RGB(140, 140, 150) : RGB(70, 70, 78));
        }
    } else {
        int y = L_listTop - scroll;
        icon_star(dc, W / 2, y + S(40), S(16), 0, C_DIM);
        text(dc, L"즐겨찾기가 없습니다", 0, y + S(62), W, S(22), fHead, C_TEXT, TC);
        text(dc, L"[전체]에서 채널 오른쪽 별을 누르세요", 0, y + S(88), W, S(18), fNorm, C_SUB, TC);
    }

    /* 미니 플레이어 */
    if (g_cur >= 0) {
        int my = H - L_miniH, a = L_miniH - S(14);
        wchar_t nm[64];
        fill(dc, 0, my, W, L_miniH, C_MINI);
        fill(dc, 0, my, W, S(2), ls == 2 ? C_ACCENT : RGB(55, 55, 60));
        draw_badge(dc, g_cur, S(10), my + S(8), a, 0, C_MINI, C_MINI);
        u2w(g_list->ch[g_cur].name, nm, 64);
        text(dc, nm, S(10) + a + S(10), my + S(6), W - a - S(110), S(20), fBold, C_TEXT, TL);
        if (!msg[0]) wcscpy(msg, L"멈춤 · 눌러서 다시 듣기");
        text(dc, msg, S(10) + a + S(10), my + S(25), W - a - S(110), S(16), fSmall, ls == 3 ? C_ACCENT : C_SUB, TL);
        if (st->on) icon_stop(dc, W - S(66), my + L_miniH / 2, S(16), C_TEXT);
        else icon_play(dc, W - S(66), my + L_miniH / 2, S(20), C_TEXT);
        icon_skip(dc, W - S(24), my + L_miniH / 2, S(16), 1, C_TEXT);
    }
}

/* ---------------------------------------------------------------- 재생 화면 */
static void chip(HDC dc, int x, int y, int w, int h, const wchar_t *s, COLORREF bg, COLORREF fg)
{
    rrect(dc, x, y, w, h, h / 2, bg);
    text(dc, s, x + S(2), y, w - S(4), h, fSmall, fg, TC | DT_END_ELLIPSIS);
}

static void chip_texts(const Status *st, wchar_t t[4][32])
{
    if (st->bt && st->outRate) wsprintfW(t[0], L"BT %dk", st->outRate / 1000);
    else if (g_set.qmode == 0) wsprintfW(t[0], L"자동 %dk", st->outRate ? st->outRate / 1000 : g_levels[st->level & 3].rate / 1000);
    else wsprintfW(t[0], L"%s %dk", g_levels[g_set.qmode - 1].name, g_levels[g_set.qmode - 1].rate / 1000);
    wcscpy(t[1], g_set.earphone ? L"이어폰" : L"스피커");
    wsprintfW(t[2], L"소리 %s", g_levelPctName[g_set.levelIdx & 3]);
    if (sleep_left_min()) wsprintfW(t[3], L"%d분 남음", sleep_left_min());
    else wcscpy(t[3], L"꺼짐 예약");
}

static void now_bg(COLORREF *top, COLORREF *bot)
{
    COLORREF t = chan_pal(g_cur)[1];
    *top = mix(C_BG, t, 150);
    *bot = mix(C_BG, t, 30);
}

static COLORREF now_bg_at(int y)
{
    COLORREF t, b;
    now_bg(&t, &b);
    if (y < 0) y = 0;
    if (y > H) y = H;
    return mix(t, b, H ? y * 256 / H : 0);
}

static void paint_now(HDC dc, const Status *st)
{
    COLORREF top, bot;
    wchar_t nm[64], g[24], sub[64], line[96], msg[96], ct[4][32];
    EnStatus es;
    int ls = live_state(st, &es, msg, 96), k, cx, cy, y;
    const Channel *c = &g_list->ch[g_cur];

    now_bg(&top, &bot);
    grad(dc, 0, 0, W, H, top, bot);
    SetBkMode(dc, TRANSPARENT);

    icon_chevron_down(dc, S(22), S(15), RGB(220, 220, 228));
    text(dc, L"지금 듣는 중", 0, 0, W, S(30), fSmall, RGB(210, 210, 218), TC);
    icon_dots(dc, W - S(22), S(15), RGB(220, 220, 228));

    draw_badge(dc, g_cur, N_artX, N_artY, N_art, 1, now_bg_at(N_artY), now_bg_at(N_artY + N_art));

    /* 오른쪽 글 */
    u2w(c->name, nm, 64);
    u2w(c->group, g, 24);
    u2w(c->sub, sub, 64);
    {
        RECT r;
        int th;
        r.left = N_txtX; r.top = N_txtY; r.right = N_txtX + N_txtW; r.bottom = N_txtY + S(48);
        SelectObject(dc, fHead);
        SetTextColor(dc, C_TEXT);
        th = DrawTextW(dc, nm, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX | DT_END_ELLIPSIS);
        if (th > S(44)) th = S(44);
        y = N_txtY + th + S(2);
    }
    text(dc, g, N_txtX, y, N_txtW, S(18), fNorm, RGB(225, 225, 232), TL);
    text(dc, sub, N_txtX, y + S(18), N_txtW, S(16), fSmall, RGB(175, 175, 185), TL);
    y += S(42);
    /* 방송 중 표시 */
    if (ls == 2) {
        int pw = text_w(dc, L"ON AIR", fTiny) + S(14);
        rrect(dc, N_txtX, y, pw, S(16), S(8), (g_tick & 2) ? C_LIVE : mix(C_LIVE, RGB(0, 0, 0), 60));
        text(dc, L"ON AIR", N_txtX, y, pw, S(16), fTiny, RGB(255, 255, 255), TC);
        y += S(20);
    }
    {
        RECT r;
        r.left = N_txtX; r.top = y; r.right = N_txtX + N_txtW; r.bottom = N_artY + N_art - S(16);
        SelectObject(dc, fSmall);
        SetTextColor(dc, ls == 3 ? RGB(255, 160, 140) : RGB(215, 215, 222));
        if (!msg[0]) wcscpy(msg, L"멈춤");
        DrawTextW(dc, msg, -1, &r, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
    }
    if (st->on && es.srcRate) {
        _snwprintf(line, 96, L"AAC %d.%dkHz · %dkbps", es.srcRate / 1000, (es.srcRate % 1000) / 100, es.kbps);
        line[95] = 0;
        text(dc, line, N_txtX, N_artY + N_art - S(16), N_txtW, S(16), fSmall, RGB(150, 150, 160), TL);
    }

    /* 버튼 */
    cx = W / 2; cy = N_ctrlY;
    circle(dc, cx, cy, S(26), RGB(255, 255, 255));
    if (st->on) icon_stop(dc, cx, cy, S(18), RGB(20, 20, 24));
    else icon_play(dc, cx + S(2), cy, S(22), RGB(20, 20, 24));
    icon_skip(dc, cx - S(78), cy, S(22), -1, C_TEXT);
    icon_skip(dc, cx + S(78), cy, S(22), 1, C_TEXT);
    {
        int fav = is_fav(c);
        icon_star(dc, W - S(26), cy, S(10), fav, fav ? C_ACCENT : RGB(200, 200, 208));
    }

    /* 칩 */
    chip_texts(st, ct);
    {
        int gap = S(6), cw = (W - S(16) * 2 - gap * 3) / 4;
        COLORREF cb = mix(now_bg_at(N_chipY), RGB(255, 255, 255), 40);
        for (k = 0; k < 4; k++) {
            int hi = (k == 3 && sleep_left_min());
            chip(dc, S(16) + k * (cw + gap), N_chipY, cw, S(28), ct[k],
                 hi ? RGB(245, 245, 248) : cb, hi ? RGB(20, 20, 24) : RGB(235, 235, 240));
        }
    }
}

/* ---------------------------------------------------------------- 설정 화면 */
static void fmt_mb(wchar_t *o, unsigned long b)
{
    unsigned long kb = b / 1024;
    if (kb < 1024) wsprintfW(o, L"%luKB", kb);
    else wsprintfW(o, L"%lu.%luMB", kb / 1024, (kb % 1024) * 10 / 1024);
}

static void set_row_text(int i, const Status *st, const wchar_t **label, wchar_t *val, int *kind)
{
    EnStatus es;
    *kind = 0;
    val[0] = 0;
    switch (i) {
    case 0: *label = L"음질";
        if (g_set.qmode == 0) wsprintfW(val, L"자동 (%s)", g_levels[st->level & 3].name);
        else wcscpy(val, g_levels[g_set.qmode - 1].name);
        break;
    case 1: *label = L"출력 모드"; wcscpy(val, g_set.earphone ? L"이어폰" : L"스피커"); break;
    case 2: *label = L"소리 크기"; wcscpy(val, g_levelPctName[g_set.levelIdx & 3]); break;
    case 3: *label = L"블루투스";
        switch (g_set.btMode) {
        case 1: wcscpy(val, L"켬 · 44.1k"); break;
        case 2: wcscpy(val, L"끔"); break;
        case 3: wcscpy(val, L"켬 · 48k"); break;
        case 4: wcscpy(val, L"켬 · 32k"); break;
        case 5: wcscpy(val, L"켬 · 22k"); break;
        default: wcscpy(val, st->btDetected ? L"자동 (연결됨)" : L"자동"); break;
        }
        break;
    case 4: *label = L"꺼짐 예약";
        if (sleep_left_min()) wsprintfW(val, L"%d분 남음", sleep_left_min());
        else wcscpy(val, L"끔");
        break;
    case 5: *label = L"채널 목록 업데이트";
        if (g_updBusy) wcscpy(val, L"확인 중…");
        else wsprintfW(val, L"%d개 · %d판", g_list->n, g_list->ver);
        break;
    case 6: *label = L"출력"; *kind = 1;
        en_status(g_en, &es);
        if (st->openFailed) wcscpy(val, L"오디오 장치 오류");
        else if (st->on && st->outRate)
            wsprintfW(val, L"%s%d.%dk %s · 끊김%d · 재연결%d · 부하%d%%", st->bt ? L"BT " : L"", st->outRate / 1000, (st->outRate % 1000) / 100,
                      st->outCh == 2 ? L"스테레오" : L"모노", es.underruns, es.retries + st->reopens, es.loadPct);
        else wcscpy(val, L"-");
        break;
    case 7: *label = L"받은 데이터"; *kind = 1;
        en_status(g_en, &es);
        fmt_mb(val, es.bytes);
        wcscat(val, L" (이번 실행)");
        break;
    default: *label = L"앱 종료"; *kind = 2; break;
    }
}

static void paint_set(HDC dc, const Status *st)
{
    int i, y0 = SET_TOP - g_scroll[SCR_SET];
    fill(dc, 0, 0, W, H, C_BG);
    SetBkMode(dc, TRANSPARENT);
    rrect(dc, S(10), y0, W - S(20), 5 * SET_ROWH, S(10), C_CARD);
    rrect(dc, S(10), y0 + 5 * SET_ROWH + S(14), W - S(20), 3 * SET_ROWH, S(10), C_CARD);
    rrect(dc, S(10), y0 + 8 * SET_ROWH + S(28), W - S(20), SET_ROWH, S(10), C_CARD);
    for (i = 0; i < SET_ROWS; i++) {
        const wchar_t *label;
        wchar_t val[96];
        int kind, ry = y0 + i * SET_ROWH + SET_GAP_Y(i);
        set_row_text(i, st, &label, val, &kind);
        if (i == t_pressRow && kind != 1) rrect(dc, S(10), ry, W - S(20), SET_ROWH, S(10), C_PRESS);
        if (kind == 2) {
            text(dc, label, S(10), ry, W - S(20), SET_ROWH, fNorm, C_ACCENT, TC);
            continue;
        }
        text(dc, label, S(24), ry, W / 2, SET_ROWH, fNorm, C_TEXT, TL);
        if (kind == 0) {
            text(dc, val, W / 2 - S(20), ry, W / 2 - S(20), SET_ROWH, fNorm, C_SUB, TR);
            icon_chevron_right(dc, W - S(26), ry + SET_ROWH / 2, C_DIM);
        } else {
            text(dc, val, S(80), ry, W - S(104), SET_ROWH, fSmall, C_SUB, TR | DT_END_ELLIPSIS);
        }
        if (i != 4 && i != 7 && i != 8) fill(dc, S(24), ry + SET_ROWH - 1, W - S(34), 1, C_SEP);
    }
    text(dc, L"M480 라디오 " APP_VER L" · 인터넷(와이파이) 필요", S(16), y0 + 9 * SET_ROWH + S(34), W - S(32), S(18), fSmall, C_DIM, TC | DT_END_ELLIPSIS);

    fill(dc, 0, 0, W, SET_TOP - S(6), C_BG);
    icon_chevron_left(dc, S(20), S(21), C_ACCENT);
    text(dc, L"설정", 0, 0, W, S(42), fHead, C_TEXT, TC);
}

static void redraw(void) { InvalidateRect(g_hwnd, NULL, FALSE); }

/* ---------------------------------------------------------------- 반투명 스크롤 버튼 */
#define SB_BS  S(40)
#define SB_GAP S(6)
static int g_sbdrag;
static DWORD g_sbt0;

static int sb_view_bottom(void) { return g_scr == SCR_LIST ? L_listBot : H; }

static int sb_visible(void)
{
    if (g_scr == SCR_NOW) return 0;
    return max_scroll(g_scr) > 0 && sb_view_bottom() > 2 * SB_BS + 3 * SB_GAP + S(40);
}

static void sb_rects(RECT *up, RECT *dn)
{
    int b = sb_view_bottom();
    int ofs = g_scr == SCR_LIST ? S(44) : S(4);    /* 목록에서는 별 단추를 가리지 않게 */
    SetRect(dn, W - SB_BS - SB_GAP - ofs, b - SB_BS - SB_GAP, W - SB_GAP - ofs, b - SB_GAP);
    SetRect(up, dn->left, dn->top - SB_BS - SB_GAP, dn->right, dn->top - SB_GAP);
}

static void blend_rect(HDC dc, int x0, int y0, int x1, int y1, unsigned short c, int a)
{
    int x, y, cr = c >> 11, cg = (c >> 5) & 63, cb = c & 31;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > g_bbW) x1 = g_bbW;
    if (y1 > g_bbH) y1 = g_bbH;
    if (x0 >= x1 || y0 >= y1) return;
    if (!g_bbBits) {
        fill(dc, x0, y0, x1 - x0, y1 - y0, RGB((cr << 3) * a / 256, (cg << 2) * a / 256, (cb << 3) * a / 256));
        return;
    }
    for (y = y0; y < y1; y++) {
        unsigned short *p = g_bbBits + y * g_bbStride;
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

static void sb_draw(HDC dc, const RECT *r, int up, int pressed, int enabled)
{
    int cx = (r->left + r->right) / 2, cy = (r->top + r->bottom) / 2, k, rad = S(6), i;
    unsigned short bg = pressed ? 0xFB8A : 0xFFFF, ac = enabled ? 0xFFFF : 0x8410;
    int a = pressed ? 190 : 52;
    for (i = 0; i < r->bottom - r->top; i++) {
        int hgt = r->bottom - r->top, d = 0, inset = 0;
        if (i < rad) d = rad - i;
        else if (i >= hgt - rad) d = i - (hgt - rad) + 1;
        if (d > 0) {
            int q = 0;
            while ((q + 1) * (q + 1) <= rad * rad - (d - 1) * (d - 1)) q++;
            inset = rad - q;
        }
        blend_rect(dc, r->left + inset, r->top + i, r->right - inset, r->top + i + 1, bg, a);
    }
    for (k = 0; k < S(9); k++) {
        int yy = up ? cy - S(5) + k : cy + S(4) - k;
        blend_rect(dc, cx - k, yy, cx + k + 1, yy + 1, ac, enabled ? 235 : 140);
    }
}

static void sb_paint(HDC dc)
{
    RECT up, dn;
    if (!sb_visible()) return;
    sb_rects(&up, &dn);
    sb_draw(dc, &up, 1, g_sbdrag == 1, g_scroll[g_scr] > 0);
    sb_draw(dc, &dn, 0, g_sbdrag == 2, g_scroll[g_scr] < max_scroll(g_scr));
}

static void sb_step(int dir)
{
    int ms = (int)(GetTickCount() - g_sbt0), step = S(3) + S(ms / 45);
    if (step > S(26)) step = S(26);
    g_scroll[g_scr] += dir * step;
    clamp_scroll(g_scr);
    redraw();
}

static void paint_toast(HDC dc)
{
    int tw, x, y, h = S(30);
    if (!g_toast[0] || GetTickCount() > g_toastEnd) { g_toast[0] = 0; return; }
    tw = text_w(dc, g_toast, fNorm) + S(28);
    if (tw > W - S(20)) tw = W - S(20);
    x = (W - tw) / 2;
    y = (g_scr == SCR_LIST && g_cur >= 0 ? H - L_miniH : H) - h - S(12);
    rrect(dc, x, y, tw, h, h / 2, RGB(70, 70, 78));
    text(dc, g_toast, x + S(8), y, tw - S(16), h, fNorm, C_TEXT, TC | DT_END_ELLIPSIS);
}

static void paint_all(HDC hdc)
{
    HDC dc;
    HBITMAP old;
    Status st = get_status();
    if (!g_bb || g_bbW != W || g_bbH != H) {
        struct { BITMAPINFOHEADER h; DWORD m[3]; } bi;
        if (g_bb) DeleteObject(g_bb);
        memset(&bi, 0, sizeof(bi));
        bi.h.biSize = sizeof(BITMAPINFOHEADER);
        bi.h.biWidth = W;
        bi.h.biHeight = -H;
        bi.h.biPlanes = 1;
        bi.h.biBitCount = 16;
        bi.h.biCompression = BI_BITFIELDS;
        bi.m[0] = 0xF800; bi.m[1] = 0x07E0; bi.m[2] = 0x001F;
        g_bbBits = NULL;
        g_bb = CreateDIBSection(hdc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, (void **)&g_bbBits, NULL, 0);
        if (!g_bb) { g_bb = CreateCompatibleBitmap(hdc, W, H); g_bbBits = NULL; }
        g_bbStride = ((W * 2 + 3) & ~3) / 2;
        g_bbW = W; g_bbH = H;
    }
    dc = CreateCompatibleDC(hdc);
    old = (HBITMAP)SelectObject(dc, g_bb);
    if (g_scr == SCR_NOW && g_cur >= 0) paint_now(dc, &st);
    else if (g_scr == SCR_SET) paint_set(dc, &st);
    else paint_list(dc, &st);
    sb_paint(dc);
    paint_toast(dc);
    BitBlt(hdc, 0, 0, W, H, dc, 0, 0, SRCCOPY);
    SelectObject(dc, old);
    DeleteDC(dc);
}

/* ---------------------------------------------------------------- 동작 */
static void go(int scr)
{
    g_scr = scr;
    t_pressRow = -1;
    redraw();
}

static void play_chan(int idx)
{
    if (idx < 0 || idx >= g_list->n) return;
    g_cur = idx;
    g_set.lastChan = chan_hash(&g_list->ch[idx]);
    save_settings();
    layout();
    post_cmd(CMD_PLAY, 0, &g_list->ch[idx]);
    redraw();
}

static void act_stop(void) { post_cmd(CMD_STOP, 0, NULL); }

static void act_playstop(void)
{
    Status st = get_status();
    if (g_cur < 0) { if (g_nrows) play_chan(g_rows[0]); return; }
    if (st.on) act_stop();
    else play_chan(g_cur);
}

/* 지금 보이는 목록(전체/즐겨찾기) 순서로 다음/이전 채널 */
static void act_step(int dir)
{
    int i, pos = -1, n = g_nrows;
    if (n == 0) return;
    for (i = 0; i < n; i++) if (g_rows[i] == g_cur) pos = i;
    if (pos < 0) pos = dir > 0 ? -1 : 0;
    pos = (pos + dir + n) % n;
    play_chan(g_rows[pos]);
}

static void set_action(int row)
{
    switch (row) {
    case 0: g_set.qmode = (g_set.qmode + 1) % 5; post_cmd(CMD_RECONFIG, g_set.qmode == 0 ? 1 : -1, NULL); break;
    case 1: g_set.earphone = !g_set.earphone; post_cmd(CMD_RECONFIG, -1, NULL); break;
    case 2: g_set.levelIdx = (g_set.levelIdx + 1) & 3; post_cmd(CMD_RECONFIG, -1, NULL); break;
    case 3: g_set.btMode = (g_set.btMode + 1) % 6; post_cmd(CMD_RECONFIG, -2, NULL); break;
    case 4:
        g_sleepIdx = (g_sleepIdx + 1) % 6;
        g_sleepEnd = g_sleepMin[g_sleepIdx] ? GetTickCount() + (DWORD)g_sleepMin[g_sleepIdx] * 60000 : 0;
        if (g_sleepEnd) { wchar_t t[48]; wsprintfW(t, L"%d분 뒤에 꺼집니다", g_sleepMin[g_sleepIdx]); toast(t); }
        else toast(L"꺼짐 예약 취소");
        break;
    case 5: start_update(1); toast(L"새 채널 목록 확인 중…"); break;
    case 8: DestroyWindow(g_hwnd); return;
    }
    save_settings();
    redraw();
}

static void chip_action(int k)
{
    switch (k) {
    case 0: set_action(0); break;
    case 1: set_action(1); break;
    case 2: set_action(2); break;
    case 3: set_action(4); break;
    }
}

static void set_tab(int t)
{
    if (g_set.tab == t) { g_scroll[SCR_LIST] = 0; redraw(); return; }
    g_set.tab = t;
    build_rows();
    g_scroll[SCR_LIST] = 0;
    g_sel = -1; g_selVisible = 0;
    save_settings();
    redraw();
}

/* ---------------------------------------------------------------- 터치 */
static int set_row_at(int y)
{
    int i, y0 = SET_TOP - g_scroll[SCR_SET];
    for (i = 0; i < SET_ROWS; i++) {
        int ry = y0 + i * SET_ROWH + SET_GAP_Y(i);
        if (y >= ry && y < ry + SET_ROWH) return i;
    }
    return -1;
}

static int list_row_at(int y)
{
    if (y >= L_listBot) return -1;
    y = y + g_scroll[SCR_LIST] - L_listTop;
    if (y >= 0 && y / L_rowH < g_nrows) return y / L_rowH;
    return -1;
}

static int in_rect(const RECT *r, int x, int y)
{
    return x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

static void on_down(int x, int y)
{
    g_selVisible = 0;
    t_down = 1; t_drag = 0; t_y0 = t_lastY = t_prevY = y;
    t_lastT = t_prevT = GetTickCount();
    t_scroll0 = g_scroll[g_scr];
    t_vel = 0;
    t_pressRow = -1;
    KillTimer(g_hwnd, 2);
    if (sb_visible()) {
        RECT up, dn;
        POINT pt;
        pt.x = x; pt.y = y;
        sb_rects(&up, &dn);
        InflateRect(&up, S(4), S(3));
        InflateRect(&dn, S(4), S(3));
        if (PtInRect(&up, pt) || PtInRect(&dn, pt)) {
            g_sbdrag = PtInRect(&up, pt) ? 1 : 2;
            g_sbt0 = GetTickCount();
            sb_step(g_sbdrag == 1 ? -1 : 1);
            SetTimer(g_hwnd, 3, 25, NULL);
            SetCapture(g_hwnd);
            return;
        }
    }
    if (g_scr == SCR_LIST && x < W - S(44)) t_pressRow = list_row_at(y);
    else if (g_scr == SCR_SET) t_pressRow = set_row_at(y);
    SetCapture(g_hwnd);
    redraw();
}

static void on_move(int x, int y)
{
    DWORD now = GetTickCount();
    (void)x;
    if (g_sbdrag || !t_down) return;
    if (!t_drag && (y - t_y0 > S(7) || t_y0 - y > S(7)) && (g_scr == SCR_LIST || g_scr == SCR_SET)) {
        t_drag = 1;
        t_pressRow = -1;
    }
    if (t_drag) {
        g_scroll[g_scr] = t_scroll0 - (y - t_y0);
        clamp_scroll(g_scr);
        if (now != t_lastT) { t_prevY = t_lastY; t_prevT = t_lastT; }
        t_lastY = y; t_lastT = now;
        redraw();
    }
}

static void tap_list(int x, int y)
{
    int r;
    if (g_cur >= 0 && y >= H - L_miniH) {
        if (x >= W - S(88) && x < W - S(44)) act_playstop();
        else if (x >= W - S(44)) act_step(1);
        else go(SCR_NOW);
        return;
    }
    if (y + g_scroll[SCR_LIST] < L_listTop) {
        if (in_rect(&g_hit[2], x, y)) go(SCR_SET);
        else if (in_rect(&g_hit[0], x, y)) set_tab(0);
        else if (in_rect(&g_hit[1], x, y)) set_tab(1);
        return;
    }
    r = list_row_at(y);
    if (r < 0) return;
    if (x >= W - S(48)) {                      /* 별 */
        toggle_fav(&g_list->ch[g_rows[r]]);
        toast(is_fav(&g_list->ch[g_rows[r]]) ? L"즐겨찾기에 추가" : L"즐겨찾기에서 뺌");
        if (g_set.tab == 1) build_rows();
        clamp_scroll(SCR_LIST);
        save_settings();
        return;
    }
    if (g_rows[r] == g_cur && get_status().on) { go(SCR_NOW); return; }
    play_chan(g_rows[r]);
}

static void tap_now(int x, int y)
{
    int cx = W / 2;
    if (y < S(34)) {
        if (x < S(56)) go(SCR_LIST);
        else if (x > W - S(56)) go(SCR_SET);
        return;
    }
    if (y >= N_ctrlY - S(30) && y <= N_ctrlY + S(30)) {
        if (x >= cx - S(36) && x <= cx + S(36)) act_playstop();
        else if (x >= cx - S(110) && x < cx - S(36)) act_step(-1);
        else if (x > cx + S(36) && x <= cx + S(110)) act_step(1);
        else if (x > W - S(50)) {
            toggle_fav(&g_list->ch[g_cur]);
            toast(is_fav(&g_list->ch[g_cur]) ? L"즐겨찾기에 추가" : L"즐겨찾기에서 뺌");
            build_rows();
            save_settings();
        }
        return;
    }
    if (y >= N_chipY - S(4) && y <= N_chipY + S(32)) {
        int gap = S(6), cw = (W - S(16) * 2 - gap * 3) / 4;
        int k = (x - S(16)) / (cw + gap);
        if (x >= S(16) && k >= 0 && k < 4) chip_action(k);
        return;
    }
    if (x >= N_artX && x < N_artX + N_art && y >= N_artY && y < N_artY + N_art) act_playstop();
}

static void on_up(int x, int y)
{
    if (g_sbdrag) {
        int dir = g_sbdrag == 1 ? -1 : 1;
        g_sbdrag = 0;
        t_down = 0;
        KillTimer(g_hwnd, 3);
        ReleaseCapture();
        if (GetTickCount() - g_sbt0 < 220) {
            t_vel = -dir * 2 * (sb_view_bottom() / 3);
            SetTimer(g_hwnd, 2, 30, NULL);
        }
        redraw();
        return;
    }
    if (!t_down) return;
    t_down = 0;
    ReleaseCapture();
    if (t_drag) {
        DWORD dt = t_lastT - t_prevT;
        t_drag = 0;
        if (dt > 0 && dt < 120 && GetTickCount() - t_lastT < 80) {
            t_vel = (t_lastY - t_prevY) * 16 * 30 / (int)dt;
            if (t_vel > S(60) * 16) t_vel = S(60) * 16;
            if (t_vel < -S(60) * 16) t_vel = -S(60) * 16;
            if (t_vel > 32 || t_vel < -32) SetTimer(g_hwnd, 2, 30, NULL);
        }
        redraw();
        return;
    }
    t_pressRow = -1;
    if (g_scr == SCR_LIST) tap_list(x, y);
    else if (g_scr == SCR_NOW) tap_now(x, y);
    else {
        if (y < SET_TOP - S(6)) { if (x < S(80)) go(g_cur >= 0 ? SCR_NOW : SCR_LIST); }
        else { int r = set_row_at(y); if (r >= 0 && r != 6 && r != 7) set_action(r); }
    }
    redraw();
}

static void on_inertia(void)
{
    g_scroll[g_scr] -= t_vel / 16;
    clamp_scroll(g_scr);
    t_vel = t_vel * 14 / 16;
    if ((t_vel < 24 && t_vel > -24) || g_scroll[g_scr] == 0 || g_scroll[g_scr] == max_scroll(g_scr))
        KillTimer(g_hwnd, 2);
    redraw();
}

/* ---------------------------------------------------------------- 키 */
static int on_key(WPARAM k)
{
    switch (k) {
    case VK_LEFT:  act_step(-1); return 1;
    case VK_RIGHT: act_step(1); return 1;
    case VK_UP:
    case VK_DOWN:
        if (g_scr == SCR_LIST && g_nrows > 0) {
            if (g_sel < 0 || !g_selVisible) {
                int r = -1, i;
                for (i = 0; i < g_nrows; i++) if (g_rows[i] == g_cur) r = i;
                if (g_sel < 0) g_sel = r >= 0 ? r : (g_scroll[SCR_LIST] - L_listTop + L_rowH - 1) / L_rowH;
            } else g_sel += (k == VK_DOWN) ? 1 : -1;
            if (g_sel < 0) g_sel = 0;
            if (g_sel >= g_nrows) g_sel = g_nrows - 1;
            g_selVisible = 1;
            ensure_visible(g_sel);
            redraw();
        } else if (g_scr == SCR_SET) {
            g_scroll[SCR_SET] += (k == VK_DOWN) ? SET_ROWH : -SET_ROWH;
            clamp_scroll(SCR_SET);
            redraw();
        }
        return 1;
    case VK_RETURN:
        if (g_scr == SCR_LIST && g_selVisible && g_sel >= 0 && g_sel < g_nrows && g_rows[g_sel] != g_cur) play_chan(g_rows[g_sel]);
        else act_playstop();
        return 1;
    case VK_F1:
        go(g_scr == SCR_LIST && g_cur >= 0 ? SCR_NOW : SCR_LIST);
        return 1;
    case VK_F2:
        go(g_scr == SCR_SET ? SCR_LIST : SCR_SET);
        return 1;
    case VK_ESCAPE:
    case VK_BACK:
        if (g_scr != SCR_LIST) { go(SCR_LIST); return 1; }
        return 0;
    }
    return 0;
}

/* ---------------------------------------------------------------- 새 목록 받음 */
static void apply_list(WPARAM wp, ChanList *nl)
{
    int verbose = (int)(wp >> 4) & 1, code = (int)(wp & 15);
    if (nl) {
        unsigned curH = g_cur >= 0 ? chan_hash(&g_list->ch[g_cur]) : 0;
        ChanList *old = g_list;
        wchar_t t[64];
        g_list = nl;
        g_listFromFile = 1;
        free(old);
        g_cur = curH ? find_chan(curH) : -1;
        build_rows();
        layout();
        clamp_scroll(SCR_LIST);
        wsprintfW(t, code == 1 ? L"채널 목록을 새로 받았어요 (%d개)" : L"채널 목록 다시 받음 (%d개)", g_list->n);
        toast(t);
    } else if (verbose) {
        toast(code == 2 ? L"이미 최신 채널 목록이에요" : L"채널 목록을 받지 못했어요");
    }
    redraw();
}

/* ---------------------------------------------------------------- 창 */
static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        SetTimer(hwnd, 1, 400, NULL);
        return 0;
    case WM_SIZE:
        W = LOWORD(lp); H = HIWORD(lp);
        layout();
        clamp_scroll(SCR_LIST);
        clamp_scroll(SCR_SET);
        redraw();
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        if (W > 0 && H > 0) paint_all(hdc);
        EndPaint(hwnd, &ps);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    case WM_TIMER:
        if (wp == 2) { on_inertia(); return 0; }
        if (wp == 3) { if (g_sbdrag) sb_step(g_sbdrag == 1 ? -1 : 1); else KillTimer(hwnd, 3); return 0; }
        {
            Status st = get_status();
            g_tick++;
            if (st.on) {
#ifdef _WIN32_WCE
                SystemIdleTimerReset();
#endif
            }
            if (g_sleepEnd && (long)(GetTickCount() - g_sleepEnd) >= 0) {
                g_sleepEnd = 0;
                g_sleepIdx = 0;
                if (st.on) act_stop();
                toast(L"꺼짐 예약: 라디오를 껐어요");
            }
            if (IsWindowVisible(hwnd)) redraw();
        }
        return 0;
    case WM_LBUTTONDOWN: on_down((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_MOUSEMOVE:   on_move((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_LBUTTONUP:   on_up((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
    case WM_KEYDOWN:
        if (on_key(wp)) return 0;
        break;
    case WM_APP_LIST:
        apply_list(wp, (ChanList *)lp);
        return 0;
    case WM_APP_REMOTE:
        if (wp == 1) act_playstop();
        else if (wp == 2) act_step(1);
        else if (wp == 3) act_step(-1);
        redraw();
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd, 1);
        KillTimer(hwnd, 2);
        KillTimer(hwnd, 3);
        save_settings();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static HFONT make_font(int px, int bold)
{
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    lf.lfHeight = -px;
    lf.lfWeight = bold ? FW_BOLD : FW_NORMAL;
    lf.lfCharSet = DEFAULT_CHARSET;
    lf.lfQuality = 5;
#ifdef PREVIEW_FONT
    wcscpy(lf.lfFaceName, PREVIEW_FONT);
#endif
    return CreateFontIndirectW(&lf);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmd, int show)
{
    WNDCLASSW wc;
    MSG m;
    HWND prev;
    HDC sdc;
    RECT wa;
    DWORD tid;
    wchar_t *slash;
    (void)hPrev;

    prev = FindWindowW(APP_CLASS, NULL);
    if (prev) {
        if (cmd && wcsstr(cmd, L"/play")) PostMessageW(prev, WM_APP_REMOTE, 1, 0);
        else SetForegroundWindow((HWND)((ULONG_PTR)prev | 1));
        return 0;
    }

    GetModuleFileNameW(NULL, g_exeDir, MAX_PATH);
    slash = wcsrchr(g_exeDir, L'\\');
    if (slash) slash[1] = 0; else wcscpy(g_exeDir, L"\\");

#ifndef PREVIEW
    tube_log_init();
    tube_log("M480Radio start");
    net_init();
    entropy_stir(&hInst, sizeof hInst);
#endif

    sdc = GetDC(NULL);
    g_scale = GetDeviceCaps(sdc, LOGPIXELSY) >= 150 ? 2 : 1;
    ReleaseDC(NULL, sdc);
    fTitle = make_font(S(24), 1);
    fHead = make_font(S(17), 1);
    fBold = make_font(S(14), 1);
    fNorm = make_font(S(14), 0);
    fSmall = make_font(S(12), 0);
    fTiny = make_font(S(10), 1);
    fBadgeS = make_font(S(12), 1);
    fBadgeB = make_font(S(34), 1);

    InitializeCriticalSection(&g_cs);
    g_cmdEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    g_waveEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
    power_init();
    load_settings();
    load_list();
    build_rows();
    if (g_set.lastChan) g_cur = find_chan(g_set.lastChan);
    g_en = en_new();

    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc = wnd_proc;
    wc.hInstance = hInst;
    wc.hbrBackground = NULL;
    wc.lpszClassName = APP_CLASS;
    RegisterClassW(&wc);

    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
#ifdef PREVIEW_W
    wa.left = 0; wa.top = 0; wa.right = PREVIEW_W; wa.bottom = PREVIEW_H;
    {
        RECT r = wa;
        AdjustWindowRect(&r, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU, FALSE);
        g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
                               0, 0, r.right - r.left, r.bottom - r.top, NULL, NULL, hInst, NULL);
    }
#else
    g_hwnd = CreateWindowW(APP_CLASS, APP_TITLE, WS_VISIBLE,
                           wa.left, wa.top, wa.right - wa.left, wa.bottom - wa.top,
                           NULL, NULL, hInst, NULL);
#endif
    if (!g_hwnd || !g_en) return 0;
    ShowWindow(g_hwnd, show);
    UpdateWindow(g_hwnd);
    layout();
    if (g_cur >= 0) {
        int i;
        for (i = 0; i < g_nrows; i++) if (g_rows[i] == g_cur) ensure_visible(i);
    }
    redraw();

    g_audioThread = CreateThread(NULL, 0, audio_thread, NULL, 0, &tid);
    if (cmd && wcsstr(cmd, L"/play") && g_cur >= 0) play_chan(g_cur);
    start_update(0);      /* 방송사 주소가 바뀌었을 때를 대비해 새 채널 목록 확인 */
#ifdef PREVIEW
    {   /* 미리보기: M480R_SCR=list|now|set, M480R_PLAY=채널번호, M480R_FAV=1 */
        const char *e = getenv("M480R_PLAY"), *s = getenv("M480R_SCR");
        if (getenv("M480R_FAV")) { g_set.nfav = 0; toggle_fav(&g_list->ch[4]); toggle_fav(&g_list->ch[7]); toggle_fav(&g_list->ch[10]); }
        if (e) { play_chan(atoi(e)); Sleep(300); }
        if (getenv("M480R_SLEEP")) { g_sleepIdx = 2; g_sleepEnd = GetTickCount() + 30 * 60000; }
        if (getenv("M480R_TAB")) set_tab(1);
        if (s && !strcmp(s, "now")) go(SCR_NOW);
        if (s && !strcmp(s, "set")) go(SCR_SET);
    }
#endif

    while (GetMessageW(&m, NULL, 0, 0)) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }

    post_cmd(CMD_QUIT, 0, NULL);
    WaitForSingleObject(g_audioThread, 5000);
    save_settings();
#ifndef PREVIEW
    net_shutdown();
#endif
    return 0;
}
