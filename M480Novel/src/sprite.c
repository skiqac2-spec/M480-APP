/* 전투 스프라이트: games\게임\sprite\이름\sprite.txt + 애니메이션별 시트 그림 */
#include "nv.h"
#include <stdlib.h>

int spr_load(SprSet *s, const wchar_t *name)
{
    wchar_t path[260], *txt, *p;
    memset(s, 0, sizeof(*s));
    if (!name || !*name) return 0;
    w_cpy(s->dir, L"sprite\\", 48);
    w_cat(s->dir, name, 48);
    path_of(path, s->dir, L"sprite.txt", NULL);
    txt = load_text(path, NULL);
    if (!txt) return 0;
    p = txt;
    while (*p) {
        wchar_t *e = p, *l, *eq, *f[10];
        int n;
        while (*e && *e != '\n') e++;
        if (*e) *e++ = 0;
        l = w_trim(p);
        p = e;
        if (!*l || *l == '#') continue;
        eq = wcschr(l, '=');
        if (!eq) continue;
        *eq = 0;
        l = w_trim(l);
        if (w_eq(l, L"키")) { s->height = w_atoi(w_trim(eq + 1)); continue; }
        if (s->nan >= 16) continue;
        n = w_split(eq + 1, ',', f, 10);
        if (n < 9) { err_add(L"%s\\sprite.txt: '%s' 항목이 모자람", s->dir, l); continue; }
        {
            SprAnim *a = &s->an[s->nan];
            w_cpy(a->name, l, 16);
            w_cpy(a->file, w_trim(f[0]), 24);
            a->n = w_atoi(w_trim(f[1])); a->cols = w_atoi(w_trim(f[2]));
            a->cw = w_atoi(w_trim(f[3])); a->ch = w_atoi(w_trim(f[4]));
            a->ax = w_atoi(w_trim(f[5])); a->ay = w_atoi(w_trim(f[6]));
            a->fps = w_atoi(w_trim(f[7])); a->mode = w_atoi(w_trim(f[8]));
            if (a->n < 1) a->n = 1;
            if (a->cols < 1) a->cols = 1;
            if (a->fps < 1) a->fps = 12;
            s->nan++;
        }
    }
    free(txt);
    return s->nan > 0;
}
int spr_find(SprSet *s, const wchar_t *anim)
{
    int i;
    if (!s || !s->nan) return -1;
    for (i = 0; i < s->nan; i++) if (w_eq(s->an[i].name, anim)) return i;
    return -1;
}
int spr_ticks(SprSet *s, int ai)
{
    if (!s || ai < 0 || ai >= s->nan) return 0;
    return (s->an[ai].n * 20 + s->an[ai].fps - 1) / s->an[ai].fps;
}
int spr_frame_at(SprSet *s, int ai, int t, int *done)
{
    SprAnim *a;
    int f;
    if (done) *done = 0;
    if (!s || ai < 0 || ai >= s->nan) return 0;
    a = &s->an[ai];
    f = t * a->fps / 20;
    if (f >= a->n) {
        if (a->mode == 1) f %= a->n;
        else { f = a->n - 1; if (done) *done = 1; }
    }
    return f;
}
void spr_draw(SprSet *s, int ai, int frame, int fx, int fy, int alpha, int flip, u16 flash, int dim)
{
    SprAnim *a;
    Img *im;
    int sx, sy, x;
    if (!s || ai < 0 || ai >= s->nan) return;
    a = &s->an[ai];
    im = img_get(s->dir, a->file, FIT_NONE, 0, 0);
    if (!im) return;
    if (frame < 0) frame = 0;
    if (frame >= a->n) frame = a->n - 1;
    sx = (frame % a->cols) * a->cw;
    sy = (frame / a->cols) * a->ch;
    x = flip ? fx - (a->cw - a->ax) : fx - a->ax;
    img_draw_sub(im, sx, sy, a->cw, a->ch, x, fy - a->ay, alpha, flip, flash, dim);
}

/* 크기를 바꿔 그리기 (scale 256 = 원래) */
void spr_draw_s(SprSet *s, int ai, int frame, int fx, int fy, int scale, int alpha, int flip, u16 flash, int dim)
{
    SprAnim *a;
    Img *im;
    int sx, sy, x;
    if (!s || ai < 0 || ai >= s->nan) return;
    a = &s->an[ai];
    im = img_get(s->dir, a->file, FIT_NONE, 0, 0);
    if (!im) return;
    if (frame < 0) frame = 0;
    if (frame >= a->n) frame = a->n - 1;
    sx = (frame % a->cols) * a->cw;
    sy = (frame / a->cols) * a->ch;
    x = flip ? fx - (a->cw - a->ax) * scale / 256 : fx - a->ax * scale / 256;
    img_draw_sub_s(im, sx, sy, a->cw, a->ch, x, fy - a->ay * scale / 256, scale, alpha, flip, flash, dim);
}
