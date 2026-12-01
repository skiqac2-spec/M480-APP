/* M480Comic (M480Files에서 가져옴) - 압축 파일 읽기/풀기 (ZIP, 7Z, RAR, TAR, GZ, TGZ) */
#ifndef M480_ARC_H
#define M480_ARC_H
#include <windows.h>

typedef unsigned __int64 u64;

typedef struct {
    wchar_t *name;      /* 압축 안 경로 ('\\' 구분, 앞뒤 '\\' 없음) */
    u64 size;           /* 풀었을 때 크기 */
    FILETIME mtime;     /* 0이면 모름 */
    int isdir;
    int idx;            /* 형식별 내부 번호 */
} ArcEnt;

typedef struct Archive Archive;

/* 진행 알림: done/total 바이트, 지금 파일 이름. 0을 돌려주면 그만둠 */
typedef int (*ArcProgress)(void *ctx, u64 done, u64 total, const wchar_t *cur);

/* 같은 이름이 있을 때: 0 둘 다 남기기(이름 2), 1 덮어쓰기, 2 건너뛰기 */
extern int g_arcConflict;

Archive *arc_open(const wchar_t *path, wchar_t *err, int errlen);
int arc_count(Archive *a);
const ArcEnt *arc_ent(Archive *a, int i);
const wchar_t *arc_kind(Archive *a);          /* L"ZIP" 등 */
/* sel: 풀 항목 번호들 (NULL이면 전부). strip: 이름 앞에서 잘라낼 글자 수 (하위 폴더만 풀 때) */
int arc_extract(Archive *a, const int *sel, int nsel, int strip, const wchar_t *destdir,
                ArcProgress cb, void *ctx, wchar_t *err, int errlen);
void arc_close(Archive *a);
/* 항목 하나를 outpath 파일로 꺼냄 (1 성공) */
int arc_extract_one(Archive *a, int i, const wchar_t *outpath, wchar_t *err, int errlen);

int arc_is_archive_name(const wchar_t *name);  /* 확장자로 판단 */

/* ZIP 만들기: srcs의 파일/폴더(하위 포함)를 zippath로 */
int zip_create(const wchar_t *zippath, const wchar_t *const *srcs, int n, int level,
               ArcProgress cb, void *ctx, wchar_t *err, int errlen);

/* 공용 도우미 (main.c와 같이 씀) */
int mkdirs(const wchar_t *dir);           /* 중간 폴더까지 만들기 */
int path_exists(const wchar_t *p);
void unique_name(wchar_t *path);          /* 이미 있으면 "이름 2.확장자" 식으로 바꿈 */

#endif
