/* PC(wine)용 압축 시험: arctest list|x|zip ... */
#include <windows.h>
#include <stdio.h>
#include "../src/arc.h"
static int cb(void *c, u64 d, u64 t, const wchar_t *n) { (void)c; (void)d; (void)t; (void)n; return 1; }
int wmain(int argc, wchar_t **argv)
{
    wchar_t err[256] = L"";
    if (argc >= 3 && !wcscmp(argv[1], L"zip")) {
        int ok = zip_create(argv[2], (const wchar_t *const *)argv + 3, argc - 3, 3, cb, 0, err, 256);
        printf("zip %d\n", ok); return !ok;
    }
    if (argc < 3) return 2;
    Archive *a = arc_open(argv[2], err, 256);
    if (!a) { char b[512]; WideCharToMultiByte(CP_UTF8,0,err,-1,b,512,0,0); printf("ERR %s\n", b); return 1; }
    printf("kind %ls n=%d\n", arc_kind(a), arc_count(a));
    for (int i = 0; i < arc_count(a); i++) { const ArcEnt *e = arc_ent(a, i); char b[512]; WideCharToMultiByte(CP_UTF8,0,e->name,-1,b,512,0,0); printf("%c %10llu %s\n", e->isdir?'D':'F', e->size, b); }
    if (!wcscmp(argv[1], L"x")) { int ok = arc_extract(a, NULL, 0, 0, argv[3], cb, 0, err, 256); char b[512]; WideCharToMultiByte(CP_UTF8,0,err,-1,b,512,0,0); printf("extract %d %s\n", ok, b); }
    arc_close(a);
    return 0;
}
