/*
 * M480Comic - 만화책 압축 파일 읽기 (M480Files arc.c 기반 + 한 장씩 꺼내기 arc_extract_one)
 *
 *  ZIP: miniz (풀기·만들기), 이름은 UTF-8 표시가 없으면 UTF-8인지 검사 후 아니면 CP949(한글 윈도우)
 *  7Z : 7-Zip C 소스 (LZMA, LZMA2, PPMd, BCJ, BCJ2, ARM 등)
 *  RAR: dmc_unrar (RAR 1.5 ~ RAR5, 암호·분할 압축은 안 됨)
 *  TAR, GZ, TAR.GZ(TGZ): 직접 (gzip은 miniz inflate)
 */
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include "arc.h"
#include "imgdec.h"

#include "miniz.h"

#include "lzma/7z.h"
#include "lzma/7zAlloc.h"
#include "lzma/7zCrc.h"

#define DMC_UNRAR_DISABLE_STDIO 1
#define DMC_UNRAR_DISABLE_WIN32 1
#define DMC_UNRAR_DISABLE_BE32TOH_BE64TOH 1
#include "dmc_unrar.c"

int g_arcConflict = 0;

enum { K_ZIP = 1, K_7Z, K_RAR, K_TAR, K_GZ, K_TGZ };

struct Archive {
    int kind;
    wchar_t path[MAX_PATH];
    HANDLE f;
    u64 fsize;
    ArcEnt *ent;
    int n, cap;
    /* zip */
    mz_zip_archive zip;
    /* 7z */
    CSzArEx db;
    struct { ISeekInStream vt; HANDLE f; } s7;
    CLookToRead2 look;
    ISzAlloc al, alt;
    int dbOpen;
    /* rar */
    dmc_unrar_archive rar;
    int rarOpen;
    /* tar: idx = 데이터 시작 위치(바이트)는 offs에 */
    u64 *offs;
    /* gz 한 파일 */
    wchar_t gzName[MAX_PATH];
    /* arc_extract_one: 7Z 풀린 블록 보관 (통짜 압축에서 매번 다시 풀지 않게) */
    UInt32 blk;
    Byte *blkBuf;
    size_t blkSize;
};

/* ------------------------------------------------------------------ 공용 */
static void seterr(wchar_t *err, int len, const wchar_t *msg)
{
    if (err && len > 0) { wcsncpy(err, msg, len - 1); err[len - 1] = 0; }
}

int path_exists(const wchar_t *p)
{
    return GetFileAttributesW(p) != 0xFFFFFFFF;
}

int mkdirs(const wchar_t *dir)
{
    wchar_t tmp[MAX_PATH];
    int i, n;
    if (!dir[0]) return 1;
    wcsncpy(tmp, dir, MAX_PATH - 1);
    tmp[MAX_PATH - 1] = 0;
    n = (int)wcslen(tmp);
    while (n > 1 && tmp[n - 1] == L'\\') tmp[--n] = 0;
    for (i = 1; i <= n; i++) {
        if (tmp[i] == L'\\' || tmp[i] == 0) {
            wchar_t c = tmp[i];
            tmp[i] = 0;
            if (!path_exists(tmp)) CreateDirectoryW(tmp, NULL);
            tmp[i] = c;
        }
    }
    {
        DWORD a = GetFileAttributesW(tmp);
        return a != 0xFFFFFFFF && (a & FILE_ATTRIBUTE_DIRECTORY);
    }
}

void unique_name(wchar_t *path)
{
    wchar_t base[MAX_PATH], ext[64], cand[MAX_PATH];
    wchar_t *slash, *dot;
    int k, isdir;
    DWORD a = GetFileAttributesW(path);
    if (a == 0xFFFFFFFF) return;
    isdir = (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
    wcscpy(base, path);
    ext[0] = 0;
    slash = wcsrchr(base, L'\\');
    dot = wcsrchr(base, L'.');
    if (!isdir && dot && (!slash || dot > slash + 1) && wcslen(dot) < 63) { wcscpy(ext, dot); *dot = 0; }
    for (k = 2; k < 10000; k++) {
        _snwprintf(cand, MAX_PATH - 1, L"%s %d%s", base, k, ext);
        cand[MAX_PATH - 1] = 0;
        if (!path_exists(cand)) { wcscpy(path, cand); return; }
    }
}

static int utf8_valid(const unsigned char *s, int *hasHigh)
{
    *hasHigh = 0;
    while (*s) {
        if (*s < 0x80) { s++; continue; }
        *hasHigh = 1;
        if ((*s & 0xE0) == 0xC0) {
            if (*s < 0xC2 || (s[1] & 0xC0) != 0x80) return 0;
            s += 2;
        } else if ((*s & 0xF0) == 0xE0) {
            if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80) return 0;
            s += 3;
        } else if ((*s & 0xF8) == 0xF0) {
            if ((s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80 || (s[3] & 0xC0) != 0x80) return 0;
            s += 4;
        } else return 0;
    }
    return 1;
}

/* 압축 안 이름(바이트) -> 넓은 글자. utf8: 1 확실히 UTF-8, 0 모름 */
static wchar_t *name_to_w(const char *s, int utf8)
{
    int hi, n, cp;
    wchar_t *w;
    if (!utf8) {
        if (utf8_valid((const unsigned char *)s, &hi) && hi) utf8 = 1;
    }
    cp = utf8 ? CP_UTF8 : 949;
    n = MultiByteToWideChar(cp, 0, s, -1, NULL, 0);
    if (n <= 0) { cp = CP_ACP; n = MultiByteToWideChar(cp, 0, s, -1, NULL, 0); }
    if (n <= 0) n = (int)strlen(s) + 1, cp = -1;
    w = (wchar_t *)malloc((n + 1) * sizeof(wchar_t));
    if (!w) return NULL;
    if (cp == -1) { int i; for (i = 0; i < n; i++) w[i] = (unsigned char)s[i]; }
    else MultiByteToWideChar(cp, 0, s, -1, w, n);
    w[n] = 0;
    return w;
}

/* RAR가 글자를 못 알아본 이름: U+FFFE 표시 뒤 U+E080..U+E0FF = 원래 바이트 -> 다시 해석 */
static wchar_t *fix_rar_highbytes(wchar_t *w)
{
    char b[1024];
    int i, k = 0;
    wchar_t *r;
    if (!w || w[0] != 0xFFFE) return w;
    for (i = 1; w[i] && k < (int)sizeof(b) - 4; i++) {
        if (w[i] == 0xFFFE) continue;
        if (w[i] >= 0xE080 && w[i] <= 0xE0FF) b[k++] = (char)(w[i] - 0xE000);
        else if (w[i] < 0x80) b[k++] = (char)w[i];
        else { free(w); return NULL; }
    }
    b[k] = 0;
    r = name_to_w(b, 0);
    if (!r) return w;
    free(w);
    return r;
}

/* 이름 다듬기: '/'→'\\', 앞뒤 '\\' 없애기, 빈 이름·'.'·'..' 칸 빼기, 못 쓰는 글자 '_' */
static void clean_name(wchar_t *w)
{
    wchar_t *src = w, *dst = w;
    while (*src) {
        wchar_t *seg = src;
        int len;
        while (*src && *src != L'/' && *src != L'\\') src++;
        len = (int)(src - seg);
        if (*src) src++;
        if (len == 0 || (len == 1 && seg[0] == L'.') || (len == 2 && seg[0] == L'.' && seg[1] == L'.')) continue;
        if (len == 2 && seg[1] == L':') continue;        /* C: 같은 것 */
        if (dst != w) *dst++ = L'\\';
        {
            int i;
            for (i = 0; i < len; i++) {
                wchar_t c = seg[i];
                if (c < 32 || c == L':' || c == L'*' || c == L'?' || c == L'"' || c == L'<' || c == L'>' || c == L'|') c = L'_';
                *dst++ = c;
            }
            /* 끝 공백·점은 윈도우에서 문제 */
            while (dst > w && (dst[-1] == L' ' || dst[-1] == L'.') && dst[-1] != L'\\') dst--;
        }
    }
    *dst = 0;
}

static int add_ent(Archive *a, wchar_t *name, u64 size, int isdir, int idx, const FILETIME *ft)
{
    ArcEnt *e;
    if (!name) return 0;
    clean_name(name);
    if (!name[0]) { free(name); return 1; }
    if (a->n == a->cap) {
        int nc = a->cap ? a->cap * 2 : 64;
        ArcEnt *ne = (ArcEnt *)realloc(a->ent, nc * sizeof(ArcEnt));
        if (!ne) { free(name); return 0; }
        a->ent = ne; a->cap = nc;
    }
    e = &a->ent[a->n++];
    e->name = name;
    e->size = size;
    e->isdir = isdir;
    e->idx = idx;
    if (ft) e->mtime = *ft; else e->mtime.dwLowDateTime = e->mtime.dwHighDateTime = 0;
    return 1;
}

static int file_read_at(HANDLE f, u64 ofs, void *buf, DWORD n)
{
    LONG hi = (LONG)(ofs >> 32);
    DWORD got = 0;
    if (SetFilePointer(f, (LONG)(DWORD)ofs, hi ? &hi : NULL, FILE_BEGIN) == 0xFFFFFFFF && GetLastError() != NO_ERROR) return -1;
    if (!ReadFile(f, buf, n, &got, NULL)) return -1;
    return (int)got;
}

static u64 file_size(HANDLE f)
{
    DWORD hi = 0, lo = GetFileSize(f, &hi);
    if (lo == 0xFFFFFFFF && GetLastError() != NO_ERROR) return 0;
    return ((u64)hi << 32) | lo;
}

/* 풀어 쓸 파일 열기 (같은 이름 처리). 0: 건너뜀, INVALID: 실패 */
static HANDLE out_open(const wchar_t *destdir, const wchar_t *rel, wchar_t *full)
{
    wchar_t *sl;
    HANDLE h;
    int n = (int)wcslen(destdir);
    _snwprintf(full, MAX_PATH - 1, (n && destdir[n - 1] == L'\\') ? L"%s%s" : L"%s\\%s", destdir, rel);
    full[MAX_PATH - 1] = 0;
    sl = wcsrchr(full, L'\\');
    if (sl) { *sl = 0; mkdirs(full); *sl = L'\\'; }
    if (path_exists(full)) {
        if (g_arcConflict == 2) return NULL;
        if (g_arcConflict == 0) unique_name(full);
        else SetFileAttributesW(full, FILE_ATTRIBUTE_NORMAL);
    }
    h = CreateFileW(full, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    return h;
}

static int write_all(HANDLE h, const void *p, DWORD n)
{
    DWORD w = 0;
    while (n) {
        if (!WriteFile(h, p, n, &w, NULL) || w == 0) return 0;
        p = (const char *)p + w;
        n -= w;
    }
    return 1;
}

/* 풀기 진행 상태 */
typedef struct {
    ArcProgress cb;
    void *ctx;
    u64 done, total;
    const wchar_t *cur;
    int cancel;
    HANDLE out;
    int werr;
} XState;

static int xs_tick(XState *x, u64 add)
{
    x->done += add;
    if (x->cb && !x->cb(x->ctx, x->done, x->total, x->cur)) x->cancel = 1;
    return !x->cancel;
}

static const unsigned char *g_mark;   /* 풀 항목 표시 (NULL: 전부) */
static int selected(const int *sel, int nsel, int i)
{
    (void)sel; (void)nsel;
    return !g_mark || g_mark[i];
}

/* ------------------------------------------------------------------ ZIP */
static size_t zip_read_cb(void *op, mz_uint64 ofs, void *buf, size_t n)
{
    Archive *a = (Archive *)op;
    int r = file_read_at(a->f, ofs, buf, (DWORD)n);
    return r < 0 ? 0 : (size_t)r;
}

static int zip_open(Archive *a, wchar_t *err, int errlen)
{
    mz_uint i, n;
    memset(&a->zip, 0, sizeof(a->zip));
    a->zip.m_pRead = zip_read_cb;
    a->zip.m_pIO_opaque = a;
    if (!mz_zip_reader_init(&a->zip, a->fsize, 0)) { seterr(err, errlen, L"ZIP 파일이 망가졌거나 읽을 수 없어요"); return 0; }
    n = mz_zip_reader_get_num_files(&a->zip);
    for (i = 0; i < n; i++) {
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&a->zip, i, &st)) continue;
        if (!add_ent(a, name_to_w(st.m_filename, (st.m_bit_flag & (1 << 11)) != 0), st.m_uncomp_size,
                     mz_zip_reader_is_file_a_directory(&a->zip, i), (int)i, NULL)) {
            seterr(err, errlen, L"메모리가 모자라요");
            return 0;
        }
    }
    return 1;
}

static size_t zip_write_cb(void *op, mz_uint64 ofs, const void *buf, size_t n)
{
    XState *x = (XState *)op;
    (void)ofs;
    if (x->cancel) return 0;
    if (!write_all(x->out, buf, (DWORD)n)) { x->werr = 1; return 0; }
    if (!xs_tick(x, n)) return 0;
    return n;
}

/* ------------------------------------------------------------------ 7Z */
static SRes s7_read(ISeekInStreamPtr pp, void *buf, size_t *size)
{
    HANDLE f = ((const struct { ISeekInStream vt; HANDLE f; } *)pp)->f;
    DWORD got = 0;
    if (*size == 0) return SZ_OK;
    if (!ReadFile(f, buf, (DWORD)*size, &got, NULL)) { *size = 0; return SZ_ERROR_READ; }
    *size = got;
    return SZ_OK;
}

static SRes s7_seek(ISeekInStreamPtr pp, Int64 *pos, ESzSeek origin)
{
    HANDLE f = ((const struct { ISeekInStream vt; HANDLE f; } *)pp)->f;
    LONG hi = (LONG)(*pos >> 32);
    DWORD lo, m = origin == SZ_SEEK_SET ? FILE_BEGIN : origin == SZ_SEEK_CUR ? FILE_CURRENT : FILE_END;
    lo = SetFilePointer(f, (LONG)(DWORD)*pos, &hi, m);
    if (lo == 0xFFFFFFFF && GetLastError() != NO_ERROR) return SZ_ERROR_READ;
    *pos = ((Int64)hi << 32) | lo;
    return SZ_OK;
}

static void *a7_alloc(ISzAllocPtr p, size_t sz) { (void)p; return sz ? big_malloc(sz) : NULL; }
static void a7_free(ISzAllocPtr p, void *ad) { (void)p; big_free(ad); }

static int z7_open(Archive *a, wchar_t *err, int errlen)
{
    UInt32 i;
    SRes r;
    UInt16 *tmp = NULL;
    size_t tmpLen = 0;
    static int crcInit;
    if (!crcInit) { CrcGenerateTable(); crcInit = 1; }
    a->al.Alloc = a7_alloc; a->al.Free = a7_free;
    a->alt.Alloc = a7_alloc; a->alt.Free = a7_free;
    a->s7.vt.Read = s7_read;
    a->s7.vt.Seek = s7_seek;
    a->s7.f = a->f;
    LookToRead2_CreateVTable(&a->look, 0);
    a->look.buf = (Byte *)malloc(1 << 16);
    if (!a->look.buf) { seterr(err, errlen, L"메모리가 모자라요"); return 0; }
    a->look.bufSize = 1 << 16;
    a->look.realStream = &a->s7.vt;
    LookToRead2_INIT(&a->look);
    SzArEx_Init(&a->db);
    SetFilePointer(a->f, 0, NULL, FILE_BEGIN);
    r = SzArEx_Open(&a->db, &a->look.vt, &a->al, &a->alt);
    if (r != SZ_OK) {
        seterr(err, errlen, r == SZ_ERROR_UNSUPPORTED ? L"이 7Z 압축 방식(또는 암호)은 지원하지 않아요" :
                            r == SZ_ERROR_MEM ? L"메모리가 모자라요" : L"7Z 파일이 망가졌거나 읽을 수 없어요");
        return 0;
    }
    a->dbOpen = 1;
    for (i = 0; i < a->db.NumFiles; i++) {
        size_t len = SzArEx_GetFileNameUtf16(&a->db, i, NULL);
        wchar_t *w;
        FILETIME ft, *pft = NULL;
        if (len > tmpLen) { free(tmp); tmpLen = len + 64; tmp = (UInt16 *)malloc(tmpLen * 2); if (!tmp) break; }
        SzArEx_GetFileNameUtf16(&a->db, i, tmp);
        w = (wchar_t *)malloc((len + 1) * sizeof(wchar_t));
        if (!w) break;
        memcpy(w, tmp, len * 2);
        w[len] = 0;
        if (SzBitWithVals_Check(&a->db.MTime, i)) {
            ft.dwLowDateTime = a->db.MTime.Vals[i].Low;
            ft.dwHighDateTime = a->db.MTime.Vals[i].High;
            pft = &ft;
        }
        if (!add_ent(a, w, SzArEx_GetFileSize(&a->db, i), SzArEx_IsDir(&a->db, i) ? 1 : 0, (int)i, pft)) break;
    }
    free(tmp);
    if (i < a->db.NumFiles) { seterr(err, errlen, L"메모리가 모자라요"); return 0; }
    return 1;
}

/* ------------------------------------------------------------------ RAR */
typedef struct { HANDLE f; } RarIo;
static void *rio_open(const char *p) { (void)p; return NULL; }
static void rio_close(void *op) { (void)op; /* 핸들은 Archive가 닫음 */ }
static dmc_unrar_size_t rio_read(void *op, void *buf, dmc_unrar_size_t n)
{
    DWORD got = 0;
    if (!ReadFile(((RarIo *)op)->f, buf, (DWORD)n, &got, NULL)) return 0;
    return got;
}
static bool rio_seek(void *op, dmc_unrar_offset_t ofs, int origin)
{
    LONG hi = (LONG)(ofs >> 32);
    DWORD m = origin == DMC_UNRAR_SEEK_SET ? FILE_BEGIN : origin == DMC_UNRAR_SEEK_CUR ? FILE_CURRENT : FILE_END;
    DWORD lo = SetFilePointer(((RarIo *)op)->f, (LONG)(DWORD)ofs, &hi, m);
    return !(lo == 0xFFFFFFFF && GetLastError() != NO_ERROR);
}
static dmc_unrar_offset_t rio_tell(void *op)
{
    LONG hi = 0;
    DWORD lo = SetFilePointer(((RarIo *)op)->f, 0, &hi, FILE_CURRENT);
    return ((dmc_unrar_offset_t)hi << 32) | lo;
}
static dmc_unrar_io_handler g_rioh = { rio_open, rio_close, rio_read, rio_seek, rio_tell };
static RarIo g_rioDummy;

static int rar_open(Archive *a, wchar_t *err, int errlen)
{
    dmc_unrar_return r;
    dmc_unrar_size_t i, n;
    RarIo *io = (RarIo *)malloc(sizeof(RarIo));
    (void)g_rioDummy;
    if (!io) return 0;
    io->f = a->f;
    if (dmc_unrar_archive_init(&a->rar) != DMC_UNRAR_OK) { free(io); return 0; }
    SetFilePointer(a->f, 0, NULL, FILE_BEGIN);
    if (!dmc_unrar_io_init(&a->rar.io, &g_rioh, io)) { free(io); seterr(err, errlen, L"RAR 파일을 읽을 수 없어요"); return 0; }
    /* io 구조는 Archive가 끝날 때 free */
    a->offs = (u64 *)(void *)io;
    r = dmc_unrar_archive_open(&a->rar);
    if (r != DMC_UNRAR_OK) {
        seterr(err, errlen, r == DMC_UNRAR_ARCHIVE_UNSUPPORTED_ENCRYPTED ? L"암호가 걸린 RAR는 풀 수 없어요" :
                            L"RAR 파일이 망가졌거나 지원하지 않는 형식이에요 (분할 압축은 안 돼요)");
        return 0;
    }
    a->rarOpen = 1;
    n = dmc_unrar_get_file_count(&a->rar);
    for (i = 0; i < n; i++) {
        char nm[1024];
        const dmc_unrar_file *st = dmc_unrar_get_file_stat(&a->rar, i);
        if (!st) continue;
        nm[0] = 0;
        dmc_unrar_get_filename(&a->rar, i, nm, sizeof(nm));
        if (!add_ent(a, fix_rar_highbytes(name_to_w(nm, 1)), st->uncompressed_size, dmc_unrar_file_is_directory(&a->rar, i) ? 1 : 0, (int)i, NULL)) {
            seterr(err, errlen, L"메모리가 모자라요");
            return 0;
        }
    }
    return 1;
}

typedef struct { XState *x; } RarCb;
static bool rar_cb(void *op, void **buf, dmc_unrar_size_t *bsz, dmc_unrar_size_t n, dmc_unrar_return *e)
{
    XState *x = (XState *)op;
    (void)bsz;
    if (n && !write_all(x->out, *buf, (DWORD)n)) { x->werr = 1; *e = DMC_UNRAR_WRITE_FAIL; return false; }
    if (!xs_tick(x, n)) { *e = DMC_UNRAR_USER_CANCEL; return false; }
    return true;
}

/* ------------------------------------------------------------------ GZ / TAR 흐름 */
typedef struct {
    HANDLE f;
    int gz;
    mz_stream z;
    unsigned char *in;
    int inInit, eof;
    u64 pos;               /* 풀린 쪽 위치 */
} Strm;

#define STRM_IN 32768

static int strm_open(Strm *s, HANDLE f, int gz, char *gzname, int gznamelen)
{
    memset(s, 0, sizeof(*s));
    s->f = f;
    s->gz = gz;
    SetFilePointer(f, 0, NULL, FILE_BEGIN);
    if (gzname && gznamelen) gzname[0] = 0;
    if (!gz) return 1;
    {
        unsigned char h[10];
        DWORD got;
        int flg;
        if (!ReadFile(f, h, 10, &got, NULL) || got != 10 || h[0] != 0x1F || h[1] != 0x8B || h[2] != 8) return 0;
        flg = h[3];
        if (flg & 4) {               /* FEXTRA */
            unsigned char x[2];
            if (!ReadFile(f, x, 2, &got, NULL) || got != 2) return 0;
            SetFilePointer(f, x[0] | (x[1] << 8), NULL, FILE_CURRENT);
        }
        if (flg & 8) {               /* FNAME */
            int k = 0;
            unsigned char c;
            while (ReadFile(f, &c, 1, &got, NULL) && got == 1 && c) if (gzname && k < gznamelen - 1) gzname[k++] = (char)c;
            if (gzname && gznamelen) gzname[k] = 0;
        }
        if (flg & 16) {              /* FCOMMENT */
            unsigned char c;
            while (ReadFile(f, &c, 1, &got, NULL) && got == 1 && c) ;
        }
        if (flg & 2) SetFilePointer(f, 2, NULL, FILE_CURRENT);
    }
    s->in = (unsigned char *)malloc(STRM_IN);
    if (!s->in) return 0;
    if (mz_inflateInit2(&s->z, -MZ_DEFAULT_WINDOW_BITS) != MZ_OK) { free(s->in); s->in = NULL; return 0; }
    s->inInit = 1;
    return 1;
}

static int strm_read(Strm *s, void *buf, int n)
{
    if (!s->gz) {
        DWORD got = 0;
        if (!ReadFile(s->f, buf, (DWORD)n, &got, NULL)) return -1;
        s->pos += got;
        return (int)got;
    }
    if (s->eof) return 0;
    s->z.next_out = (unsigned char *)buf;
    s->z.avail_out = n;
    while (s->z.avail_out) {
        int r;
        if (!s->z.avail_in) {
            DWORD got = 0;
            if (!ReadFile(s->f, s->in, STRM_IN, &got, NULL)) return -1;
            s->z.next_in = s->in;
            s->z.avail_in = got;
            if (!got) break;
        }
        r = mz_inflate(&s->z, MZ_NO_FLUSH);
        if (r == MZ_STREAM_END) { s->eof = 1; break; }
        if (r != MZ_OK && r != MZ_BUF_ERROR) return -1;
    }
    n = n - (int)s->z.avail_out;
    s->pos += n;
    return n;
}

static int strm_skip(Strm *s, u64 n)
{
    static unsigned char junk[8192];
    if (!s->gz) {
        LONG hi = 0;
        DWORD lo = SetFilePointer(s->f, 0, &hi, FILE_CURRENT);
        u64 p = (((u64)(DWORD)hi << 32) | lo) + n;
        hi = (LONG)(p >> 32);
        SetFilePointer(s->f, (LONG)(DWORD)p, hi ? &hi : NULL, FILE_BEGIN);
        s->pos += n;
        return 1;
    }
    while (n) {
        int k = n > sizeof(junk) ? (int)sizeof(junk) : (int)n, r = strm_read(s, junk, k);
        if (r <= 0) return 0;
        n -= r;
    }
    return 1;
}

static void strm_close(Strm *s)
{
    if (s->inInit) mz_inflateEnd(&s->z);
    free(s->in);
    s->in = NULL;
    s->inInit = 0;
}

static u64 tar_num(const char *p, int n)
{
    u64 v = 0;
    int i;
    if ((unsigned char)p[0] & 0x80) {        /* base-256 */
        for (i = 1; i < n; i++) v = (v << 8) | (unsigned char)p[i];
        return v;
    }
    for (i = 0; i < n && (p[i] == ' ' || p[i] == 0); i++) ;
    for (; i < n && p[i] >= '0' && p[i] <= '7'; i++) v = v * 8 + (p[i] - '0');
    return v;
}

static int tar_header_ok(const unsigned char *h)
{
    unsigned sum = 0, want;
    int i;
    for (i = 0; i < 512; i++) sum += (i >= 148 && i < 156) ? ' ' : h[i];
    want = (unsigned)tar_num((const char *)h + 148, 8);
    return sum == want && sum != 256;
}

static void unix_to_ft(u64 t, FILETIME *ft)
{
    u64 v = t * 10000000ULL + 116444736000000000ULL;
    ft->dwLowDateTime = (DWORD)v;
    ft->dwHighDateTime = (DWORD)(v >> 32);
}

/* tar 훑기. mode 0: 목록 만들기, 1: 풀기 */
typedef struct {
    Archive *a;
    int mode;
    const int *sel;
    int nsel, strip;
    const wchar_t *dest;
    XState *x;
    wchar_t *err;
    int errlen;
} TarJob;

static int tar_walk(TarJob *j)
{
    Archive *a = j->a;
    Strm s;
    unsigned char h[512];
    char *longName = NULL;
    int count = 0, ok = 1;
    if (!strm_open(&s, a->f, a->kind == K_TGZ, NULL, 0)) { seterr(j->err, j->errlen, L"압축 파일을 읽을 수 없어요"); return 0; }
    for (;;) {
        int r = strm_read(&s, h, 512), type;
        u64 size, pad;
        char nm[1024];
        if (r < 512) break;
        if (!h[0]) {
            int k, zero = 1;
            for (k = 0; k < 512; k++) if (h[k]) { zero = 0; break; }
            if (zero) break;
        }
        if (!tar_header_ok(h)) { if (count == 0) { ok = 0; seterr(j->err, j->errlen, L"TAR 파일이 망가졌어요"); } break; }
        type = h[156];
        size = tar_num((const char *)h + 124, 12);
        pad = (512 - (size & 511)) & 511;
        if (type == 'L' || type == 'x' || type == 'g') {     /* 긴 이름 / pax */
            char *d;
            if (size > 65536) { strm_skip(&s, size + pad); continue; }
            d = (char *)malloc((size_t)size + 1);
            if (!d) break;
            if (strm_read(&s, d, (int)size) != (int)size) { free(d); break; }
            d[size] = 0;
            strm_skip(&s, pad);
            if (type == 'L') { free(longName); longName = d; }
            else if (type == 'x') {
                char *p = d;
                while (p < d + size) {            /* "길이 키=값\n" */
                    char *sp = strchr(p, ' '), *eq;
                    long len = atol(p);
                    if (!sp || len <= 0) break;
                    eq = strchr(sp + 1, '=');
                    if (eq && eq < p + len && !strncmp(sp + 1, "path", eq - sp - 1) && eq - sp - 1 == 4) {
                        int vl = (int)(p + len - eq - 2);
                        free(longName);
                        longName = (char *)malloc(vl + 1);
                        if (longName) { memcpy(longName, eq + 1, vl); longName[vl] = 0; }
                    }
                    p += len;
                }
                free(d);
            } else free(d);
            continue;
        }
        if (longName) { strncpy(nm, longName, sizeof(nm) - 1); nm[sizeof(nm) - 1] = 0; free(longName); longName = NULL; }
        else {
            int pl = 0;
            nm[0] = 0;
            if (!memcmp(h + 257, "ustar", 5) && h[345]) {
                memcpy(nm, h + 345, 155); nm[155] = 0;
                pl = (int)strlen(nm);
                nm[pl++] = '/';
            }
            memcpy(nm + pl, h, 100);
            nm[pl + 100] = 0;
        }
        if (j->mode == 0) {
            FILETIME ft;
            unix_to_ft(tar_num((const char *)h + 136, 12), &ft);
            if (type == '5' || type == '0' || type == 0 || type == '7') {
                int isdir = type == '5';
                size_t nl = strlen(nm);
                if (nl && nm[nl - 1] == '/') isdir = 1;
                if (!add_ent(a, name_to_w(nm, 0), isdir ? 0 : size, isdir, count, &ft)) { ok = 0; break; }
                if (!isdir) {
                    u64 *no = (u64 *)realloc(a->offs, (a->n + 1) * sizeof(u64));
                    if (!no) { ok = 0; break; }
                    a->offs = no;
                    a->offs[a->n - 1] = s.pos;
                }
            }
            count++;
            if (!strm_skip(&s, size + pad)) break;
        } else {
            int want = 0, ei;
            /* 이 머리(count번)가 고른 항목인지 */
            {
                int lo = 0, hi = a->n - 1;          /* idx는 늘어나는 순서 */
                ei = a->n;
                while (lo <= hi) {
                    int mid = (lo + hi) / 2;
                    if (a->ent[mid].idx == count) { ei = mid; break; }
                    if (a->ent[mid].idx < count) lo = mid + 1; else hi = mid - 1;
                }
            }
            if (ei < a->n && !a->ent[ei].isdir && selected(j->sel, j->nsel, ei) && (int)wcslen(a->ent[ei].name) > j->strip) want = 1;
            count++;
            if (want) {
                wchar_t full[MAX_PATH];
                HANDLE o;
                u64 left = size;
                static unsigned char buf[16384];
                j->x->cur = a->ent[ei].name + j->strip;
                o = out_open(j->dest, a->ent[ei].name + j->strip, full);
                if (o == INVALID_HANDLE_VALUE) { seterr(j->err, j->errlen, L"파일을 만들 수 없어요 (저장 공간·이름 확인)"); ok = 0; break; }
                while (left) {
                    int k = left > sizeof(buf) ? (int)sizeof(buf) : (int)left, rr = strm_read(&s, buf, k);
                    if (rr <= 0) { ok = 0; break; }
                    if (o && !write_all(o, buf, rr)) { ok = 0; j->x->werr = 1; break; }
                    left -= rr;
                    if (!xs_tick(j->x, rr)) { ok = 0; break; }
                }
                if (o) {
                    if (a->ent[ei].mtime.dwHighDateTime) SetFileTime(o, NULL, NULL, &a->ent[ei].mtime);
                    CloseHandle(o);
                    if (!ok) DeleteFileW(full);
                }
                if (!ok) {
                    if (j->x->werr) seterr(j->err, j->errlen, L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)");
                    else if (!j->x->cancel) seterr(j->err, j->errlen, L"압축 파일이 중간에 끊겼어요");
                    break;
                }
                strm_skip(&s, pad);
            } else if (!strm_skip(&s, size + pad)) break;
        }
    }
    free(longName);
    strm_close(&s);
    return ok;
}

/* gz 안이 tar인지: 처음 512바이트 확인 */
static int gz_is_tar(HANDLE f, char *gzname, int gznamelen)
{
    Strm s;
    unsigned char h[512];
    int r, ok = 0;
    if (!strm_open(&s, f, 1, gzname, gznamelen)) return -1;
    r = strm_read(&s, h, 512);
    if (r == 512 && tar_header_ok(h)) ok = 1;
    strm_close(&s);
    return ok;
}

/* ------------------------------------------------------------------ 열기/닫기 */
static int ext_is(const wchar_t *name, const wchar_t *ext)
{
    size_t n = wcslen(name), e = wcslen(ext);
    return n > e && !_wcsicmp(name + n - e, ext);
}

int arc_is_archive_name(const wchar_t *name)
{
    static const wchar_t *E[] = { L".zip", L".7z", L".rar", L".tar", L".gz", L".tgz", L".cbz", L".cbr", L".cb7", L".jar", NULL };
    int i;
    for (i = 0; E[i]; i++) if (ext_is(name, E[i])) return 1;
    return 0;
}

const wchar_t *arc_kind(Archive *a)
{
    switch (a->kind) {
    case K_ZIP: return L"ZIP";
    case K_7Z: return L"7Z";
    case K_RAR: return L"RAR";
    case K_TAR: return L"TAR";
    case K_GZ: return L"GZ";
    case K_TGZ: return L"TAR.GZ";
    }
    return L"";
}

Archive *arc_open(const wchar_t *path, wchar_t *err, int errlen)
{
    Archive *a;
    unsigned char m[512];
    int got, ok = 0;
    a = (Archive *)calloc(1, sizeof(Archive));
    if (!a) { seterr(err, errlen, L"메모리가 모자라요"); return NULL; }
    a->blk = 0xFFFFFFFF;
    wcsncpy(a->path, path, MAX_PATH - 1);
    a->f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (a->f == INVALID_HANDLE_VALUE) { free(a); seterr(err, errlen, L"파일을 열 수 없어요"); return NULL; }
    a->fsize = file_size(a->f);
    memset(m, 0, sizeof(m));
    got = file_read_at(a->f, 0, m, 512);
    if (got < 4) { seterr(err, errlen, L"압축 파일이 아니거나 비어 있어요"); arc_close(a); return NULL; }
    if (m[0] == 'P' && m[1] == 'K' && (m[2] == 3 || m[2] == 5 || m[2] == 7)) a->kind = K_ZIP;
    else if (!memcmp(m, "7z\xBC\xAF\x27\x1C", 6)) a->kind = K_7Z;
    else if (!memcmp(m, "Rar!\x1A\x07", 6)) a->kind = K_RAR;
    else if (m[0] == 0x1F && m[1] == 0x8B) {
        char gn[MAX_PATH];
        int t = gz_is_tar(a->f, gn, sizeof(gn));
        if (t < 0) { seterr(err, errlen, L"GZ 파일을 읽을 수 없어요"); arc_close(a); return NULL; }
        a->kind = t ? K_TGZ : K_GZ;
        if (!t) {
            wchar_t *w = gn[0] ? name_to_w(gn, 0) : NULL;
            if (w) { wcsncpy(a->gzName, w, MAX_PATH - 1); free(w); }
            else {
                const wchar_t *b = wcsrchr(path, L'\\');
                wcsncpy(a->gzName, b ? b + 1 : path, MAX_PATH - 1);
                if (ext_is(a->gzName, L".gz")) a->gzName[wcslen(a->gzName) - 3] = 0;
            }
        }
    } else if (got == 512 && tar_header_ok(m)) a->kind = K_TAR;
    else if (ext_is(path, L".exe") || ext_is(path, L".rar")) {
        /* RAR 자동 풀림(SFX)일 수 있음 */
        a->kind = K_RAR;
    } else if (ext_is(path, L".zip")) a->kind = K_ZIP;
    if (!a->kind) { seterr(err, errlen, L"지원하지 않는 압축 형식이에요 (ZIP·7Z·RAR·TAR·GZ만 돼요)"); arc_close(a); return NULL; }

    switch (a->kind) {
    case K_ZIP: ok = zip_open(a, err, errlen); break;
    case K_7Z: ok = z7_open(a, err, errlen); break;
    case K_RAR: ok = rar_open(a, err, errlen); break;
    case K_TAR: case K_TGZ: {
        TarJob j;
        memset(&j, 0, sizeof(j));
        j.a = a; j.mode = 0; j.err = err; j.errlen = errlen;
        ok = tar_walk(&j);
        break;
    }
    case K_GZ: {
        /* 풀린 크기 = 끝 4바이트 (4GB 미만) */
        unsigned char t[4];
        u64 sz = 0;
        wchar_t *w = (wchar_t *)malloc((wcslen(a->gzName) + 1) * sizeof(wchar_t));
        if (a->fsize >= 18 && file_read_at(a->f, a->fsize - 4, t, 4) == 4) sz = t[0] | (t[1] << 8) | (t[2] << 16) | ((u64)t[3] << 24);
        if (w) wcscpy(w, a->gzName);
        ok = add_ent(a, w, sz, 0, 0, NULL);
        break;
    }
    }
    if (!ok) { arc_close(a); return NULL; }
    return a;
}

int arc_count(Archive *a) { return a ? a->n : 0; }
const ArcEnt *arc_ent(Archive *a, int i) { return (a && i >= 0 && i < a->n) ? &a->ent[i] : NULL; }

void arc_close(Archive *a)
{
    int i;
    if (!a) return;
    if (a->kind == K_ZIP) mz_zip_reader_end(&a->zip);
    if (a->blkBuf) a->al.Free(&a->al, a->blkBuf);
    if (a->dbOpen) SzArEx_Free(&a->db, &a->al);
    if (a->look.buf) free(a->look.buf);
    if (a->rarOpen) dmc_unrar_archive_close(&a->rar);
    if (a->kind == K_RAR) free(a->offs);                 /* RarIo */
    else free(a->offs);
    for (i = 0; i < a->n; i++) free(a->ent[i].name);
    free(a->ent);
    if (a->f != INVALID_HANDLE_VALUE && a->f) CloseHandle(a->f);
    free(a);
}

/* ------------------------------------------------------------------ 풀기 */
static int arc_extract2(Archive *a, const int *sel, int nsel, int strip, const wchar_t *destdir,
                ArcProgress cb, void *ctx, wchar_t *err, int errlen);
int arc_extract(Archive *a, const int *sel, int nsel, int strip, const wchar_t *destdir,
                ArcProgress cb, void *ctx, wchar_t *err, int errlen)
{
    int i, ok;
    unsigned char *mark = NULL;
    if (sel) {
        mark = (unsigned char *)calloc(a->n + 1, 1);
        if (!mark) { seterr(err, errlen, L"메모리가 모자라요"); return 0; }
        for (i = 0; i < nsel; i++) if (sel[i] >= 0 && sel[i] < a->n) mark[sel[i]] = 1;
    }
    g_mark = mark;
    ok = arc_extract2(a, sel, nsel, strip, destdir, cb, ctx, err, errlen);
    g_mark = NULL;
    free(mark);
    return ok;
}

static int arc_extract2(Archive *a, const int *sel, int nsel, int strip, const wchar_t *destdir,
                ArcProgress cb, void *ctx, wchar_t *err, int errlen)
{
    XState x;
    int i, ok = 1;
    UInt32 blockIndex = 0xFFFFFFFF;
    Byte *outBuf = NULL;
    size_t outBufSize = 0;
    memset(&x, 0, sizeof(x));
    x.cb = cb; x.ctx = ctx;
    for (i = 0; i < a->n; i++) if (selected(sel, nsel, i) && !a->ent[i].isdir) x.total += a->ent[i].size;
    if (!mkdirs(destdir)) { seterr(err, errlen, L"풀 폴더를 만들 수 없어요"); return 0; }

    /* 빈 폴더도 만들기 */
    for (i = 0; i < a->n; i++) {
        if (a->ent[i].isdir && selected(sel, nsel, i) && (int)wcslen(a->ent[i].name) > strip) {
            wchar_t d[MAX_PATH];
            _snwprintf(d, MAX_PATH - 1, L"%s\\%s", destdir, a->ent[i].name + strip);
            d[MAX_PATH - 1] = 0;
            mkdirs(d);
        }
    }

    if (a->kind == K_TAR || a->kind == K_TGZ) {
        TarJob j;
        memset(&j, 0, sizeof(j));
        j.a = a; j.mode = 1; j.sel = sel; j.nsel = nsel; j.strip = strip; j.dest = destdir; j.x = &x;
        j.err = err; j.errlen = errlen;
        ok = tar_walk(&j);
        if (x.cancel) seterr(err, errlen, L"그만뒀어요");
        return ok && !x.cancel;
    }

    for (i = 0; i < a->n && ok; i++) {
        ArcEnt *e = &a->ent[i];
        wchar_t full[MAX_PATH];
        HANDLE o;
        if (e->isdir || !selected(sel, nsel, i) || (int)wcslen(e->name) <= strip) continue;
        x.cur = e->name + strip;
        if (cb && !cb(ctx, x.done, x.total, x.cur)) { x.cancel = 1; break; }
        o = out_open(destdir, e->name + strip, full);
        if (o == INVALID_HANDLE_VALUE) { seterr(err, errlen, L"파일을 만들 수 없어요 (저장 공간·이름 확인)"); ok = 0; break; }
        if (!o) { x.done += e->size; continue; }          /* 건너뜀 */
        x.out = o;
        x.werr = 0;
        switch (a->kind) {
        case K_ZIP: {
            mz_zip_archive_file_stat st;
            if (mz_zip_reader_file_stat(&a->zip, e->idx, &st) && st.m_is_encrypted) {
                seterr(err, errlen, L"암호가 걸린 ZIP은 풀 수 없어요"); ok = 0; break;
            }
            if (!mz_zip_reader_extract_to_callback(&a->zip, e->idx, zip_write_cb, &x, 0)) {
                ok = 0;
                if (x.cancel) break;
                if (x.werr) seterr(err, errlen, L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)");
                else {
                    mz_zip_error ze = mz_zip_get_last_error(&a->zip);
                    seterr(err, errlen, ze == MZ_ZIP_UNSUPPORTED_METHOD ? L"이 ZIP 압축 방식은 지원하지 않아요" :
                                        ze == MZ_ZIP_CRC_CHECK_FAILED ? L"ZIP 내용이 망가졌어요 (CRC 오류)" :
                                        L"ZIP을 풀다가 오류가 났어요");
                }
            }
            break;
        }
        case K_7Z: {
            size_t offset = 0, outSize = 0;
            SRes r = SzArEx_Extract(&a->db, &a->look.vt, e->idx, &blockIndex, &outBuf, &outBufSize, &offset, &outSize, &a->al, &a->alt);
            if (r != SZ_OK) {
                seterr(err, errlen, r == SZ_ERROR_MEM ? L"메모리가 모자라요 (큰 통짜 압축은 PC에서 풀어 주세요)" :
                                    r == SZ_ERROR_UNSUPPORTED ? L"이 7Z 압축 방식(또는 암호)은 지원하지 않아요" :
                                    r == SZ_ERROR_CRC ? L"7Z 내용이 망가졌어요 (CRC 오류)" : L"7Z를 풀다가 오류가 났어요");
                ok = 0;
                break;
            }
            {
                size_t k = 0;
                while (k < outSize && ok) {
                    DWORD c = (DWORD)(outSize - k > 65536 ? 65536 : outSize - k);
                    if (!write_all(o, outBuf + offset + k, c)) { x.werr = 1; ok = 0; seterr(err, errlen, L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)"); break; }
                    k += c;
                    if (!xs_tick(&x, c)) { ok = 0; break; }
                }
            }
            break;
        }
        case K_RAR: {
            dmc_unrar_return r;
            void *buf = malloc(65536);
            if (!buf) { ok = 0; seterr(err, errlen, L"메모리가 모자라요"); break; }
            r = dmc_unrar_extract_file_with_callback(&a->rar, e->idx, buf, 65536, NULL, true, &x, rar_cb);
            free(buf);
            if (r != DMC_UNRAR_OK) {
                ok = 0;
                if (x.cancel) break;
                seterr(err, errlen, x.werr ? L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)" :
                                    r == DMC_UNRAR_ARCHIVE_UNSUPPORTED_ENCRYPTED ? L"암호가 걸린 RAR는 풀 수 없어요" :
                                    r == DMC_UNRAR_FILE_CRC32_FAIL ? L"RAR 내용이 망가졌어요 (CRC 오류)" :
                                    r == DMC_UNRAR_ALLOC_FAIL ? L"메모리가 모자라요" :
                                    L"이 RAR 파일은 풀 수 없어요 (지원하지 않는 방식)");
            }
            break;
        }
        case K_GZ: {
            Strm s;
            static unsigned char buf[16384];
            if (!strm_open(&s, a->f, 1, NULL, 0)) { ok = 0; seterr(err, errlen, L"GZ 파일을 읽을 수 없어요"); break; }
            for (;;) {
                int r = strm_read(&s, buf, sizeof(buf));
                if (r < 0) { ok = 0; seterr(err, errlen, L"GZ 내용이 망가졌어요"); break; }
                if (r == 0) break;
                if (!write_all(o, buf, r)) { ok = 0; x.werr = 1; seterr(err, errlen, L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)"); break; }
                if (!xs_tick(&x, r)) { ok = 0; break; }
            }
            strm_close(&s);
            break;
        }
        }
        if (e->mtime.dwHighDateTime) SetFileTime(o, NULL, NULL, &e->mtime);
        CloseHandle(o);
        if (!ok) DeleteFileW(full);
    }
    if (outBuf) a->al.Free(&a->al, outBuf);
    if (x.cancel) { seterr(err, errlen, L"그만뒀어요"); return 0; }
    return ok;
}

/* ------------------------------------------------------------------ 한 항목 꺼내기 */
/* 항목 i 하나를 outpath 파일로 (이미 있으면 덮어씀). 7Z는 풀린 블록을 보관해 다음 장이 빠름 */
int arc_extract_one(Archive *a, int i, const wchar_t *outpath, wchar_t *err, int errlen)
{
    XState x;
    ArcEnt *e;
    HANDLE o;
    int ok = 1;
    if (!a || i < 0 || i >= a->n) { seterr(err, errlen, L"항목 번호 오류"); return 0; }
    e = &a->ent[i];
    if (a->kind == K_TAR || a->kind == K_TGZ || a->kind == K_GZ) {
        /* 드문 형식: 임시 폴더에 풀고 옮김 */
        wchar_t dir[MAX_PATH], full[MAX_PATH], *sl;
        int sel = i, r;
        wcsncpy(dir, outpath, MAX_PATH - 8); dir[MAX_PATH - 8] = 0;
        sl = wcsrchr(dir, L'\\');
        if (!sl) { seterr(err, errlen, L"경로 오류"); return 0; }
        wcscpy(sl, L"\\_x");
        g_arcConflict = 1;
        r = arc_extract(a, &sel, 1, 0, dir, NULL, NULL, err, errlen);
        _snwprintf(full, MAX_PATH - 1, L"%s\\%s", dir, e->name); full[MAX_PATH - 1] = 0;
        if (r) {
            DeleteFileW(outpath);
            if (!MoveFileW(full, outpath)) { r = CopyFileW(full, outpath, FALSE); DeleteFileW(full); }
        }
        return r;
    }
    memset(&x, 0, sizeof(x));
    o = CreateFileW(outpath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (o == INVALID_HANDLE_VALUE) { seterr(err, errlen, L"임시 파일을 만들 수 없어요 (저장 공간 확인)"); return 0; }
    x.out = o;
    x.total = e->size;
    switch (a->kind) {
    case K_ZIP: {
        mz_zip_archive_file_stat st;
        if (mz_zip_reader_file_stat(&a->zip, e->idx, &st) && st.m_is_encrypted) { seterr(err, errlen, L"암호가 걸린 ZIP이에요"); ok = 0; break; }
        if (!mz_zip_reader_extract_to_callback(&a->zip, e->idx, zip_write_cb, &x, 0)) {
            mz_zip_error ze = mz_zip_get_last_error(&a->zip);
            ok = 0;
            seterr(err, errlen, x.werr ? L"쓰기 실패 (저장 공간 부족)" :
                                ze == MZ_ZIP_UNSUPPORTED_METHOD ? L"지원하지 않는 ZIP 압축 방식" :
                                ze == MZ_ZIP_CRC_CHECK_FAILED ? L"ZIP 내용이 망가졌어요 (CRC)" : L"ZIP 풀기 오류");
        }
        break;
    }
    case K_7Z: {
        size_t offset = 0, outSize = 0, k = 0;
        SRes r = SzArEx_Extract(&a->db, &a->look.vt, e->idx, &a->blk, &a->blkBuf, &a->blkSize, &offset, &outSize, &a->al, &a->alt);
        if (r != SZ_OK) {
            seterr(err, errlen, r == SZ_ERROR_MEM ? L"메모리 부족 (큰 통짜 7Z는 ZIP으로 바꿔 주세요)" :
                                r == SZ_ERROR_UNSUPPORTED ? L"지원하지 않는 7Z 방식(또는 암호)" :
                                r == SZ_ERROR_CRC ? L"7Z 내용이 망가졌어요 (CRC)" : L"7Z 풀기 오류");
            if (r == SZ_ERROR_MEM && a->blkBuf) { a->al.Free(&a->al, a->blkBuf); a->blkBuf = NULL; a->blkSize = 0; a->blk = 0xFFFFFFFF; }
            ok = 0;
            break;
        }
        while (k < outSize) {
            DWORD c = (DWORD)(outSize - k > 65536 ? 65536 : outSize - k);
            if (!write_all(o, a->blkBuf + offset + k, c)) { ok = 0; seterr(err, errlen, L"쓰기 실패 (저장 공간 부족)"); break; }
            k += c;
        }
        break;
    }
    case K_RAR: {
        dmc_unrar_return r;
        void *buf = malloc(65536);
        if (!buf) { ok = 0; seterr(err, errlen, L"메모리가 모자라요"); break; }
        r = dmc_unrar_extract_file_with_callback(&a->rar, e->idx, buf, 65536, NULL, true, &x, rar_cb);
        free(buf);
        if (r != DMC_UNRAR_OK) {
            ok = 0;
            seterr(err, errlen, x.werr ? L"쓰기 실패 (저장 공간 부족)" :
                                r == DMC_UNRAR_ARCHIVE_UNSUPPORTED_ENCRYPTED ? L"암호가 걸린 RAR이에요" :
                                r == DMC_UNRAR_FILE_CRC32_FAIL ? L"RAR 내용이 망가졌어요 (CRC)" :
                                r == DMC_UNRAR_ALLOC_FAIL ? L"메모리가 모자라요" : L"이 RAR은 풀 수 없어요");
        }
        break;
    }
    }
    CloseHandle(o);
    if (!ok) DeleteFileW(outpath);
    return ok;
}

/* ------------------------------------------------------------------ ZIP 만들기 */
typedef struct {
    HANDLE out;
    HANDLE in;
    XState *x;
    int werr;
} ZW;

/* miniz가 부름: 지금 넣는 파일의 날짜 (없으면 지금 시각) */
static FILETIME g_zipFt;
void m480_dos_time(mz_uint16 *t, mz_uint16 *d)
{
    SYSTEMTIME st;
    FILETIME lf;
    if (g_zipFt.dwHighDateTime && FileTimeToLocalFileTime(&g_zipFt, &lf) && FileTimeToSystemTime(&lf, &st)) ;
    else GetLocalTime(&st);
    if (st.wYear < 1980) st.wYear = 1980;
    *t = (mz_uint16)((st.wHour << 11) | (st.wMinute << 5) | (st.wSecond >> 1));
    *d = (mz_uint16)(((st.wYear - 1980) << 9) | (st.wMonth << 5) | st.wDay);
}

static size_t zw_write(void *op, mz_uint64 ofs, const void *buf, size_t n)
{
    ZW *z = (ZW *)op;
    LONG hi = (LONG)(ofs >> 32);
    if (SetFilePointer(z->out, (LONG)(DWORD)ofs, hi ? &hi : NULL, FILE_BEGIN) == 0xFFFFFFFF && GetLastError() != NO_ERROR) { z->werr = 1; return 0; }
    if (!write_all(z->out, buf, (DWORD)n)) { z->werr = 1; return 0; }
    return n;
}

static size_t zw_read(void *op, mz_uint64 ofs, void *buf, size_t n)
{
    ZW *z = (ZW *)op;
    int r;
    if (z->x->cancel) return 0;
    r = file_read_at(z->in, ofs, buf, (DWORD)n);
    if (r <= 0) return 0;
    if (!xs_tick(z->x, r)) return 0;
    return (size_t)r;
}

static char *w_to_utf8(const wchar_t *w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = (char *)malloc(n > 0 ? n : 1);
    if (!s) return NULL;
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    else s[0] = 0;
    return s;
}

static int stored_ext(const wchar_t *n)
{
    static const wchar_t *E[] = { L".jpg", L".jpeg", L".png", L".gif", L".mp3", L".mp4", L".m4a", L".aac", L".ogg",
                                  L".zip", L".7z", L".rar", L".gz", L".cab", L".webp", L".avi", L".3gp", L".wmv", L".wma", L".cbz", NULL };
    int i;
    for (i = 0; E[i]; i++) if (ext_is(n, E[i])) return 1;
    return 0;
}

/* 크기 미리 세기 */
static void count_tree(const wchar_t *p, u64 *total)
{
    DWORD a = GetFileAttributesW(p);
    if (a == 0xFFFFFFFF) return;
    if (a & FILE_ATTRIBUTE_DIRECTORY) {
        wchar_t pat[MAX_PATH], sub[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        _snwprintf(pat, MAX_PATH - 1, L"%s\\*", p);
        pat[MAX_PATH - 1] = 0;
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf(sub, MAX_PATH - 1, L"%s\\%s", p, fd.cFileName);
            sub[MAX_PATH - 1] = 0;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) count_tree(sub, total);
            else *total += ((u64)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    } else {
        HANDLE h = CreateFileW(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h != INVALID_HANDLE_VALUE) { *total += file_size(h); CloseHandle(h); }
    }
}

static int zip_add_tree(mz_zip_archive *z, ZW *zw, const wchar_t *full, const wchar_t *rel, const wchar_t *skip, int level, wchar_t *err, int errlen)
{
    DWORD at = GetFileAttributesW(full);
    wchar_t relz[MAX_PATH];
    char *u;
    int i, ok = 1;
    if (at == 0xFFFFFFFF) return 1;
    if (skip && !_wcsicmp(full, skip)) return 1;      /* 만드는 zip 자신 */
    wcsncpy(relz, rel, MAX_PATH - 2);
    relz[MAX_PATH - 2] = 0;
    for (i = 0; relz[i]; i++) if (relz[i] == L'\\') relz[i] = L'/';
    if (at & FILE_ATTRIBUTE_DIRECTORY) {
        wchar_t pat[MAX_PATH], sub[MAX_PATH], subrel[MAX_PATH];
        WIN32_FIND_DATAW fd;
        HANDLE h;
        wcscat(relz, L"/");
        g_zipFt.dwHighDateTime = g_zipFt.dwLowDateTime = 0;
        u = w_to_utf8(relz);
        if (!u) return 0;
        ok = mz_zip_writer_add_mem(z, u, NULL, 0, 0);
        free(u);
        if (!ok) { seterr(err, errlen, zw->werr ? L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)" : L"ZIP을 만들다가 오류가 났어요"); return 0; }
        _snwprintf(pat, MAX_PATH - 1, L"%s\\*", full);
        pat[MAX_PATH - 1] = 0;
        h = FindFirstFileW(pat, &fd);
        if (h == INVALID_HANDLE_VALUE) return 1;
        do {
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L"..")) continue;
            _snwprintf(sub, MAX_PATH - 1, L"%s\\%s", full, fd.cFileName);
            sub[MAX_PATH - 1] = 0;
            _snwprintf(subrel, MAX_PATH - 1, L"%s\\%s", rel, fd.cFileName);
            subrel[MAX_PATH - 1] = 0;
            if (!zip_add_tree(z, zw, sub, subrel, skip, level, err, errlen)) { ok = 0; break; }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        return ok;
    }
    zw->in = CreateFileW(full, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (zw->in == INVALID_HANDLE_VALUE) return 1;       /* 못 여는 파일은 건너뜀 */
    {
        FILETIME c, ac;
        if (!GetFileTime(zw->in, &c, &ac, &g_zipFt)) g_zipFt.dwHighDateTime = g_zipFt.dwLowDateTime = 0;
    }
    u = w_to_utf8(relz);
    if (!u) { CloseHandle(zw->in); return 0; }
    zw->x->cur = rel;
    ok = mz_zip_writer_add_read_buf_callback(z, u, zw_read, zw, file_size(zw->in), NULL, NULL, 0,
                                             stored_ext(full) ? 0 : level, NULL, 0, NULL, 0);
    free(u);
    CloseHandle(zw->in);
    if (!ok) {
        if (!zw->x->cancel) seterr(err, errlen, zw->werr ? L"쓰다가 실패했어요 (저장 공간이 모자란 것 같아요)" : L"ZIP을 만들다가 오류가 났어요");
        return 0;
    }
    return 1;
}

int zip_create(const wchar_t *zippath, const wchar_t *const *srcs, int n, int level,
               ArcProgress cb, void *ctx, wchar_t *err, int errlen)
{
    mz_zip_archive z;
    ZW zw;
    XState x;
    int i, ok = 1;
    memset(&z, 0, sizeof(z));
    memset(&zw, 0, sizeof(zw));
    memset(&x, 0, sizeof(x));
    x.cb = cb; x.ctx = ctx;
    for (i = 0; i < n; i++) count_tree(srcs[i], &x.total);
    zw.x = &x;
    zw.out = CreateFileW(zippath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (zw.out == INVALID_HANDLE_VALUE) { seterr(err, errlen, L"ZIP 파일을 만들 수 없어요"); return 0; }
    z.m_pWrite = zw_write;
    z.m_pIO_opaque = &zw;
    if (!mz_zip_writer_init(&z, 0)) { CloseHandle(zw.out); DeleteFileW(zippath); seterr(err, errlen, L"ZIP을 만들 수 없어요"); return 0; }
    for (i = 0; i < n && ok; i++) {
        const wchar_t *b = wcsrchr(srcs[i], L'\\');
        ok = zip_add_tree(&z, &zw, srcs[i], b ? b + 1 : srcs[i], zippath, level, err, errlen);
    }
    if (ok) ok = mz_zip_writer_finalize_archive(&z);
    mz_zip_writer_end(&z);
    CloseHandle(zw.out);
    if (!ok) {
        DeleteFileW(zippath);
        if (x.cancel) seterr(err, errlen, L"그만뒀어요");
        else if (err && !err[0]) seterr(err, errlen, L"ZIP을 만들다가 오류가 났어요");
    }
    return ok;
}
