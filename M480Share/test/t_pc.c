/* PC 쪽 통신 시험 (리눅스): ./t_pc <보낼파일...> */
#include "../pc/share_pc.c"
int main(int argc, char **argv)
{
    int i, t;
    setlocale(LC_ALL, "C.UTF-8");
    InitializeCriticalSection(&g_cs);
    wcscpy(g_ini, L"\\pc\\M480Share_PC.ini");
    wcscpy(g_pcname, L"테스트PC");
    load_ini();
    printf("start_net=%d dir=%ls\n", start_net(), g_dir);
    for (i = 1; i < argc; i++) { wchar_t w[MAX_PATH]; mbstowcs(w, argv[i], MAX_PATH); queue_add(w); }
    for (t = 0; t < 60; t++) {
        Sleep(1000);
        EnterCriticalSection(&g_cs);
        for (i = 0; i < g_qn; i++) printf("[pc] q%d %ls state=%d pct=%d\n", g_q[i].id, g_q[i].name, g_q[i].state, g_q[i].pct);
        printf("[pc] dev=%ls ip=%ls seen=%d\n", g_devName, g_devIp, g_lastSeen ? 1 : 0);
        LeaveCriticalSection(&g_cs);
        fflush(stdout);
        if (access("/tmp/stop_pc", 0) == 0) break;
    }
    return 0;
}
