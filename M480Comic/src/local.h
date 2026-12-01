/* M480Comic - SD카드 만화책 (이미지 폴더 / ZIP·CBZ / RAR·CBR / 7Z·CB7) */
#ifndef M480C_LOCAL_H
#define M480C_LOCAL_H
#include <windows.h>

typedef struct Book Book;

/* folder or archive. err: UTF-8 */
Book *book_open(const WCHAR *path, char *err, int errlen);
int book_count(Book *b);
const char *book_name(Book *b, int i);          /* UTF-8, '/' separated */
const WCHAR *book_file(Book *b, int i);         /* folder book: full path, archive: NULL */
int book_is_folder(Book *b);
/* archive book: write image i to outpath (1 = ok). only one thread at a time */
int book_extract(Book *b, int i, const WCHAR *outpath, char *err, int errlen);
void book_ref(Book *b);
void book_unref(Book *b);                       /* frees at 0 */

enum { DE_DIR = 1, DE_ARC, DE_IMG };
typedef struct { WCHAR *name; int kind; DWORD size; } DirEnt;

/* list a directory: folders, comic archives, images (natural sort, folders first). returns count, -1 error */
int dir_list(const WCHAR *dir, DirEnt **out);
void dir_free(DirEnt *d, int n);

int is_image_name(const WCHAR *n);
int is_comic_arc_name(const WCHAR *n);
int natcmp(const WCHAR *a, const WCHAR *b);
void path_join(WCHAR *out, const WCHAR *dir, const WCHAR *name);
int path_parent(WCHAR *p);                      /* cut last part, 0 if already root */
int path_is_dir(const WCHAR *p);

/* previous / next volume next to path (same kind: folder or archive). malloc'd or NULL */
void book_neighbors(const WCHAR *path, WCHAR **prev, WCHAR **next);

#endif
