/* M480 쪽 통신 시험 (리눅스) */
#include "../src/share.c"
int main(int argc, char **argv)
{
    int t, i, last = 0;
    setlocale(LC_ALL, "C.UTF-8");
    InitializeCriticalSection(&g_cs);
    wcscpy(g_exeDir, L"\\Program Files\\M480Share\\");
    _snwprintf(g_iniPath, MAX_PATH, L"%sM480Share.ini", g_exeDir);
    _snwprintf(g_sentPath, MAX_PATH, L"%sM480Share_sent.dat", g_exeDir);
    load_settings();
    if (argc > 1) strcpy(g_set.ip, argv[1]);
    resolve_dirs();
    sent_load();
    g_baseline = g_set.autosend ? 0 : 1;
    if (GetFileAttributesW(g_sentPath) == 0xFFFFFFFF) g_baseline = 1;
    printf("watch=%ls recv=%ls card=%ls baseline=%d\n", g_watch, g_recv, g_card, g_baseline);
    CreateThread(NULL, 0, net_thread, NULL, 0, NULL);
    for (t = 0; t < 600; t++) {
        Sleep(100);
        EnterCriticalSection(&g_cs);
        for (i = last; i < g_logN; i++) printf("[m480] log dir=%d ok=%d %ls\n", g_log[i].dir, g_log[i].ok, g_log[i].s);
        last = g_logN;
        if (t % 10 == 0) printf("[m480] conn=%d pc=%ls %s cur=%d %d%% wait=%d sent=%d recv=%d\n", g_conn, g_pcName, g_pcIp, g_curDir, g_curPct, g_waitN, g_nSent, g_nRecv);
        LeaveCriticalSection(&g_cs);
        fflush(stdout);
        if (access("/tmp/stop_m480", 0) == 0) break;
    }
    return 0;
}
