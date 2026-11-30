/* PC(와인) 화면 미리보기: Z:\tmp\pscr.txt 의 번호 화면을 그려 Z:\tmp\shot.ppm 으로 저장하고 끝남 */
static void preview_dump(void)
{
    HDC hdc = GetDC(g_hwnd);
    FILE *f;
    int x, y;
    paint_all(hdc);
    ReleaseDC(g_hwnd, hdc);
    f = _wfopen(L"Z:\\tmp\\shot.ppm", L"wb");
    if (!f) return;
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        unsigned v = g_bbBits[y * g_bbStride + x];
        unsigned char c[3];
        c[0] = (unsigned char)(((v >> 11) & 31) * 255 / 31);
        c[1] = (unsigned char)(((v >> 5) & 63) * 255 / 63);
        c[2] = (unsigned char)((v & 31) * 255 / 31);
        fwrite(c, 1, 3, f);
    }
    fclose(f);
}

static int find_vis(const wchar_t *name)
{
    int k;
    for (k = 0; k < g_visN; k++) if (!wcscmp(g_it[g_vis[k]].name, name)) return k;
    return 0;
}

static const char *U8(const wchar_t *w) { static char b[4][600]; static int i; i = (i + 1) & 3; WideCharToMultiByte(CP_UTF8, 0, w, -1, b[i], 600, 0, 0); return b[i]; }
static void preview_setup(void)
{
    int scr = 0;
    FILE *f = _wfopen(L"Z:\\tmp\\pscr.txt", L"r");
    if (f) { fscanf(f, "%d", &scr); fclose(f); }
    W = PREVIEW_W; H = PREVIEW_H;
    if (scr >= 100) { g_set.dark = 1; apply_theme(); scr -= 100; }
    switch (scr) {
    case 0: break;
    case 1: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); break;
    case 2: g_set.grid = 1; push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); break;
    case 3: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); menu_open_item(g_vis[find_vis(L"원피스 1권.zip")]); break;
    case 4: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); g_selMode = 1; toggle_sel(g_vis[1]); toggle_sel(g_vis[3]); break;
    case 5: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL);
        { wchar_t **s = (wchar_t **)calloc(2, sizeof(wchar_t *)); s[0] = wdup(L"\\Storage Card\\만화\\a.zip"); s[1] = wdup(L"\\Storage Card\\만화\\b.zip"); pick_begin(PK_MOVE, s, 2); go_back(); }
        break;
    case 6: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); open_archive(L"\\Storage Card\\만화\\원피스 1권.zip"); break;
    case 7: push_view(V_FOLDER, L"\\Storage Card", NULL);
        { static Job j; memset(&j, 0, sizeof(j)); j.total = 48000000; j.done = 17500000; wcscpy(j.cur, L"원피스 1권.zip"); g_job = &j; wcscpy(g_progTitle, L"옮기는 중"); g_ov = OV_PROGRESS; }
        break;
    case 8: push_view(V_SETTINGS, NULL, NULL); break;
    case 9: push_view(V_FOLDER, L"\\Storage Card", NULL); menu_open_main(); break;
    case 10: set_tab(0); break;
    case 11: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); g_ov = OV_INPUT; wcscpy(g_inputTitle, L"이름 변경"); wcscpy(g_inputMsg, L"새 이름을 입력하세요"); break;
    case 12: push_view(V_FOLDER, L"\\Storage Card", NULL); push_view(V_FOLDER, L"\\Storage Card\\만화", NULL); g_scroll = 60; g_toast[0] = 0; break;
    case 13: push_view(V_FOLDER, L"\\Storage Card", NULL); show_info(L"\\Storage Card\\만화\\원피스 1권.zip"); break;
    case 14: push_view(V_TRASH, NULL, NULL); break;
    }
    if (scr == 50) {
        /* 작업 시험: 결과를 Z:\tmp\ops.txt 에 */
        FILE *o = _wfopen(L"Z:\\tmp\\ops.txt", L"w");
        Job *j;
#define RUN(OP, DEST, ...) do { const wchar_t *ss[] = { __VA_ARGS__ }; int q; j = job_new(OP); j->n = sizeof(ss) / sizeof(ss[0]); \
        j->src = (wchar_t **)calloc(j->n, sizeof(wchar_t *)); for (q = 0; q < j->n; q++) j->src[q] = wdup(ss[q]); wcscpy(j->dest, DEST); \
        job_thread(j); fprintf(o, "op %d ok=%d files=%d err=%s res=%s\n", OP, j->ok, j->files, U8(j->err), U8(j->result)); } while (0)
        RUN(OP_COPY, L"\\My Documents", L"\\Storage Card\\만화\\원피스");
        RUN(OP_COPY, L"\\My Documents", L"\\Storage Card\\만화\\원피스");
        RUN(OP_MOVE, L"\\Storage Card\\음악", L"\\My Documents\\원피스 2");
        RUN(OP_MOVE, L"\\Storage Card\\음악\\원피스 2", L"\\Storage Card\\음악");
        RUN(OP_ZIP, L"\\Storage Card\\음악\\묶음.zip", L"\\Storage Card\\음악\\원피스 2", L"\\Storage Card\\만화\\읽어보기.txt");
        j = job_new(OP_UNZIP); wcscpy(j->arcFile, L"\\Storage Card\\음악\\묶음.zip"); wcscpy(j->dest, L"\\Storage Card\\음악\\풀림"); job_thread(j);
        fprintf(o, "unzip ok=%d err=%s\n", j->ok, U8(j->err));
        j = job_new(OP_UNZIP); wcscpy(j->arcFile, L"\\Storage Card\\만화\\나루토 10권.rar"); wcscpy(j->dest, L"\\Storage Card\\음악\\rar"); job_thread(j);
        fprintf(o, "unrar ok=%d err=%s\n", j->ok, U8(j->err));
        RUN(OP_TRASH, L"", L"\\Storage Card\\음악\\묶음.zip", L"\\My Documents\\원피스");
        g_depth = 0; g_nav[0].view = V_TRASH; reload(0);
        fprintf(o, "trash items=%d\n", g_visN);
        { int k; for (k = 0; k < g_itN; k++) fprintf(o, "  %s <- %s\n", U8(g_it[k].label), U8(g_it[k].sub2)); }
        { int k; j = job_new(OP_RESTORE); j->src = (wchar_t **)calloc(g_itN, sizeof(wchar_t *)); for (k = 0; k < g_itN; k++) j->src[j->n++] = wdup(g_it[k].path); job_thread(j);
          fprintf(o, "restore ok=%d files=%d err=%s\n", j->ok, j->files, U8(j->err)); }
        reload(0); fprintf(o, "trash after=%d\n", g_visN);
        fclose(o);
        ExitProcess(0);
    }
    if (scr == 12) { wcscpy(g_toast, L"'원피스 1권'에 풀었어요"); }
    preview_dump();
    ExitProcess(0);
}
