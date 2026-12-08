/* M480 노벨 엔진 (M480Novel) - 비주얼노벨 + 레트로 커맨드 RPG 엔진
   공용 선언 (게임 로직 <-> 플랫폼) */
#ifndef NV_H
#define NV_H
#include <wchar.h>
#include <string.h>

typedef unsigned short u16;
typedef unsigned char u8;
typedef unsigned int u32;

#define GWMAX 320
#define GHMAX 432
extern int GW, GH;           /* 논리 화면 크기 (SCH-M480: 320x320) */
extern u16 *FB;              /* RGB565 화면 버퍼 GW*GH */

/* ---------- 키 ---------- */
enum { K_UP = 1, K_DOWN, K_LEFT, K_RIGHT, K_OK, K_BACK, K_MENU, K_SOFTL, K_SOFTR,
       K_AUTO, K_SKIP, K_LOG, K_HIDE, K_SAVE, K_LOADK, K_TRI, K_SQR };   /* K_TRI/K_SQR: 세모·네모 단추 */

/* ---------- 게임 <- 플랫폼 ---------- */
void nv_init(int w, int h, u16 *fb, unsigned seed);
void nv_key(int k);
void nv_keyup(int k);
void nv_tap(int x, int y);
int  nv_rawkey(int vk, int down);  /* 물리 키 (가상 키 코드). 처리했으면 1 */
void nv_touch(int x, int y, int ph);   /* 0 닿음 1 움직임 2 뗌 */
int  nv_tick(void);          /* 50ms 마다, 다시 그려야 하면 1 */
void nv_render(void);
int  nv_wants_quit(void);
void nv_suspend(void);       /* 앱 종료 직전 (자동 저장) */

/* ---------- 플랫폼 서비스 ---------- */
enum { T_LEFT = 0, T_CENTER = 1, T_RIGHT = 2, T_SHADOW = 4, T_BIG = 8, T_MID = 16 };
void plat_text(int x, int y, const wchar_t *s, int n, u16 col, int flags);   /* n<0: 끝까지 */
int  plat_text_w(const wchar_t *s, int n, int flags);
int  plat_font_h(int flags);

void plat_exedir(wchar_t *out);                  /* 끝에 '\' 포함 */
int  plat_storage_roots(wchar_t roots[][64], int max);   /* "\Storage Card\" 등 */
void *plat_fopen(const wchar_t *path);
void *plat_fcreate(const wchar_t *path);
int  plat_fread(void *f, void *buf, int n);
int  plat_fwrite(void *f, const void *buf, int n);
int  plat_fseek(void *f, long off);
long plat_fsize(void *f);
void plat_fclose(void *f);
int  plat_fstat(const wchar_t *path, u32 *size, u32 *mtime);  /* 없으면 0 */
void plat_mkdir(const wchar_t *path);
void plat_delete(const wchar_t *path);
/* dir 안의 항목 이름을 콜백으로 (dirs=1: 폴더만, 0: 파일만) */
int  plat_listdir(const wchar_t *dir, int dirs, void (*cb)(const wchar_t *name, void *u), void *u);
u32  plat_ms(void);
int  plat_keydown(int vk);                 /* 물리 키가 지금 눌려 있나 (모르면 0) */
void plat_log(const char *s);

/* ---------- 소리 (audio.c) ---------- */
#define SND_RATE 22050
void audio_init(void);
void audio_mix(short *out, int n);
void plat_audio_lock(void);
void plat_audio_unlock(void);
void snd_bgm(const wchar_t *path);       /* NULL = 끔, 같은 곡이면 계속 */
void snd_se(const wchar_t *path);
void snd_setvol(int bgm, int se);        /* 0..10 */
void snd_voice(const wchar_t *path);     /* 대사 음성 (NULL = 멈춤) */
void snd_voice_stop(void);
int snd_voice_playing(void);
void snd_setvoice(int v);                /* 0..10 */
void play_voice_name(const wchar_t *n);
void snd_stop_all(void);

/* ---------- 공용 유틸 (util.c) ---------- */
#define NAMEMAX 32
int  u8_to_w(const u8 *s, int n, wchar_t *out, int outmax);
wchar_t *load_text(const wchar_t *path, int *len);      /* UTF-8/UTF-16/CP949 텍스트 -> wchar (malloc) */
int  w_eq(const wchar_t *a, const wchar_t *b);
int  w_ieq(const wchar_t *a, const wchar_t *b);
void w_cpy(wchar_t *d, const wchar_t *s, int max);
void w_cat(wchar_t *d, const wchar_t *s, int max);
wchar_t *w_trim(wchar_t *s);
int  w_atoi(const wchar_t *s);
int  w_starts(const wchar_t *s, const wchar_t *p);
int  w_split(wchar_t *s, wchar_t sep, wchar_t **out, int max);  /* 제자리 분할, 각 조각 trim */
void w_fmt(wchar_t *out, int max, const wchar_t *fmt, ...);
int  rnd(int n);
void josa_fix(wchar_t *s);
void err_add(const wchar_t *fmt, ...);   /* 화면 오류 알림 + error.txt */
extern wchar_t err_msg[256];
extern int err_show;

/* ---------- 경로 ---------- */
extern wchar_t game_dir[260];            /* ...\games\샘플\ */
void path_of(wchar_t *out, const wchar_t *sub, const wchar_t *name, const wchar_t *ext);
int  find_media(wchar_t *out, const wchar_t *sub, const wchar_t *name, int sound);

/* ---------- 그래픽 (gfx.c) ---------- */
typedef struct {
    int w, h;
    u16 *px;
    u8 *a;            /* NULL 이면 불투명 */
} Img;
enum { FIT_COVER = 1, FIT_CHARA, FIT_BOX, FIT_FACE, FIT_NONE };
Img *img_get(const wchar_t *sub, const wchar_t *name, int fit, int bw, int bh);  /* 캐시됨, 없으면 NULL */
void img_cache_clear(void);
void img_draw(Img *im, int x, int y, int dim, int alpha);   /* dim 0..3 (어둡게), alpha 0..256 */
void img_draw_flash(Img *im, int x, int y, u16 col);
void img_draw_sub(Img *im, int sx, int sy, int sw, int sh, int x, int y, int alpha, int flip, u16 flash, int dim);

/* ---------- 전투 스프라이트 (sprite.c) ---------- */
typedef struct { wchar_t name[16], file[24]; int n, cols, cw, ch, ax, ay, fps, mode; } SprAnim;
typedef struct { wchar_t dir[48]; int nan, height; SprAnim an[16]; } SprSet;
int  spr_load(SprSet *s, const wchar_t *name);          /* sprite\이름\sprite.txt, 없으면 0 */
int  spr_find(SprSet *s, const wchar_t *anim);          /* 없으면 -1 */
int  spr_ticks(SprSet *s, int ai);                      /* 애니 길이 (틱=50ms) */
int  spr_frame_at(SprSet *s, int ai, int t, int *done); /* t 틱째의 프레임 */
void spr_draw(SprSet *s, int ai, int frame, int fx, int fy, int alpha, int flip, u16 flash, int dim);
void spr_draw_s(SprSet *s, int ai, int frame, int fx, int fy, int scale, int alpha, int flip, u16 flash, int dim);
void img_draw_sub_s(Img *im, int sx, int sy, int sw, int sh, int x, int y, int scale, int alpha, int flip, u16 flash, int dim);
void fill(int x, int y, int w, int h, u16 c);
void blend(int x, int y, int w, int h, u16 c, int a);       /* a 0..256 */
void box(int x, int y, int w, int h, u16 c);                /* 테두리 */
void win(int x, int y, int w, int h);                       /* 대화창/메뉴 창 */
void win_sel(int x, int y, int w, int h);                   /* 선택 줄 강조 */
void bar(int x, int y, int w, int h, int v, int mx, u16 c);
void cursor(int x, int y, u16 c);                           /* ▶ */
extern u16 ui_win, ui_frame, ui_text, ui_name, ui_hi;
extern int ui_win_alpha;
void ui_skin_reset(void);
int ui_skin(void);
Img *ui_img(const wchar_t *name);
void img_draw_9(Img *im, int x, int y, int w, int h, int c, int alpha);
void ui_tab(int x, int y, const wchar_t *t);
void img_draw_zoom(Img *im, int cx, int cy, int num, int den);
#define RGB565(r, g, b) (u16)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3))
#define C_WHITE 0xFFFF
#define C_BLACK 0x0000
#define C_GRAY  RGB565(150, 150, 160)
#define C_DGRAY RGB565(70, 70, 80)
#define C_RED   RGB565(240, 70, 70)
#define C_GREEN RGB565(90, 220, 110)
#define C_BLUE  RGB565(90, 150, 255)
#define C_YEL   RGB565(255, 220, 80)
#define C_ORANGE RGB565(255, 160, 60)

/* 글 줄바꿈 */
int  wrap_text(const wchar_t *s, int maxw, int flags, int *starts, int *lens, int maxlines);
void text(int x, int y, const wchar_t *s, u16 c, int fl);
void textn(int x, int y, const wchar_t *s, int n, u16 c, int fl);
int  textw(const wchar_t *s, int fl);

/* ---------- 데이터 (data.c) ---------- */
#define MAXSKILL 64
#define MAXITEM 64
#define MAXENEMY 400
#define MAXMEMBER 16
#define MAXNODE 24
#define MAXFLAG 128
#define MAXINV 48

enum { SK_ATTACK = 1, SK_HEAL, SK_BUFF, SK_DEBUF, SK_TRANSFORM, SK_REVIVE, SK_SPHEAL };
enum { TG_ENEMY = 1, TG_ENEMIES, TG_ALLY, TG_ALLIES, TG_SELF, TG_DEAD };
typedef struct {
    wchar_t id[NAMEMAX], name[NAMEMAX], desc[64];
    int type, magic, target, power, sp, price;
    int area, range;               /* 격자 전투: 범위(0 한칸 1 십자 2 원 3 직선, -1 기본) / 사거리(0 기본) */
    wchar_t se[NAMEMAX];
    u16 color;
} Skill;                       /* 기술과 도구 공용 */

typedef struct {
    wchar_t id[NAMEMAX], name[NAMEMAX], img[NAMEMAX];
    int hp, sp, atk, def, mag, spd, exp, gold;
    int skills[6], nskill, ai_rate;
    int drop, droprate;
} Enemy;

typedef struct {
    wchar_t id[NAMEMAX], name[NAMEMAX], img[NAMEMAX];
    wchar_t tf_name[NAMEMAX], tf_img[NAMEMAX];
    int tf_rate;
    int bvo, bvo_tf;                   /* 전투 음성 번호 (voice\\B000<번호>.., 변신 B100<번호>..) */
    int lv0, hp0, sp0, atk0, def0, mag0, spd0;
    int ghp, gsp, gatk, gdef, gmag, gspd;
    int learn_sk[12], learn_lv[12], nlearn;
    int join_ev;
} MemberDef;

typedef struct {
    wchar_t id[NAMEMAX], name[NAMEMAX], script[NAMEMAX], bg[NAMEMAX], bgm[NAMEMAX], cond[NAMEMAX], clear[NAMEMAX];
    wchar_t groups[160];
    int x, y, type, steps, rate;
} Node;
enum { ND_TOWN = 1, ND_EVENT, ND_DUNGEON };

typedef struct {
    wchar_t title[64], start[NAMEMAX], title_bg[NAMEMAX], title_bgm[NAMEMAX];
    wchar_t bgm_battle[NAMEMAX], bgm_boss[NAMEMAX], bgm_win[NAMEMAX], bgm_lose[NAMEMAX];
    wchar_t battle_bg[NAMEMAX], map_bg[NAMEMAX], map_bgm[NAMEMAX];
    wchar_t se_ok[NAMEMAX], se_cur[NAMEMAX], se_cancel[NAMEMAX], se_hit[NAMEMAX], se_dmg[NAMEMAX], se_heal[NAMEMAX], se_magic[NAMEMAX];
    wchar_t party[96], money[16];
    int chara_h, gold0, title_text, battle_side, rpg, orig, battle_grid;
    int no_dim;                          /* 말 안 하는 인물 어둡게 안 함 */
    int no_live;                         /* 눈 깜빡임 끔 */
    int mouth;                           /* 말할 때 입 움직임 (기본 끔) */
} GameDef;

extern GameDef G;
extern Skill skills[MAXSKILL], items[MAXITEM];
extern int nskills, nitems;
extern Enemy enemies[MAXENEMY];
extern int nenemies;
extern MemberDef mdefs[MAXMEMBER];
extern int nmdefs;
extern Node nodes[MAXNODE];
extern int nnodes;
int  data_load(void);
int  find_skill(const wchar_t *id);
int  find_item(const wchar_t *id);
int  find_enemy(const wchar_t *id);
int  find_mdef(const wchar_t *id);

/* ---------- 진행 상태 ---------- */
typedef struct {
    int def;                    /* mdefs 번호 */
    int lv, exp, hp, sp, mhp, msp, atk, def_, mag, spd;
    int in_party;
    int xsk[8], nxsk;          /* 이야기에서 배운 기술 */
} Member;
typedef struct { wchar_t name[NAMEMAX]; int val; } Flag;
typedef struct { int item, n; } Inv;

typedef struct {
    Member mem[MAXMEMBER];
    int party[4], nparty;
    Inv inv[MAXINV];
    int ninv;
    int gold;
    Flag flags[MAXFLAG];
    int nflags;
} State;
extern State S;
int  flag_get(const wchar_t *n);
void flag_set(const wchar_t *n, int v);
int  inv_count(int item);
void inv_add(int item, int n);
void member_init(int m, int def, int lv);
void member_join(int def);
void member_leave(int def);
int  exp_need(int lv);
void party_heal(void);
const wchar_t *member_name(Member *m, int tf);
const wchar_t *member_img(Member *m, int tf);

/* ---------- 모드 ---------- */
enum { M_SELECT = 1, M_TITLE, M_VN, M_MENU, M_BATTLE, M_MAP, M_DUNGEON, M_SHOP, M_INN, M_SAVELOAD, M_CONFIG, M_LOG, M_STATUS, M_ITEMS, M_END, M_WORLD, M_FIELD, M_STORY };
extern int mode, tickn;
void set_mode(int m);
extern int cfg_speed, cfg_auto, cfg_bgm, cfg_se, cfg_voice;
/* 입력 (input.c) */
enum { KA_UP, KA_DOWN, KA_LEFT, KA_RIGHT, KA_OK, KA_BACK, KA_MENU, KA_AUTO, KA_SKIP, KA_TRI, KA_SQR, NKA };
extern int keymap[NKA][2], key_capture, key_held_src, cfg_pad, cfg_pad_size, cfg_pad_alpha, cfg_fps;
void nv_release_all(void);
void fps_frame(void);
extern const wchar_t *ka_name[NKA];
void keymap_default(void);
void input_load(void);
void input_save(void);
void key_name(int vk, wchar_t *o, int max);
void pad_render(void);
int  pad_visible(void);
int  input_tick(void);
void cfg_save(void);
void se_ok(void);
void se_cur(void);
void se_cancel(void);
void play_se_name(const wchar_t *n);
void play_bgm_name(const wchar_t *n);
extern wchar_t cur_bgm[NAMEMAX];

/* vn.c */
void vn_reset(void);
int  vn_start(const wchar_t *file, const wchar_t *label);
void vn_resume(void);         /* 전투/상점 등에서 돌아옴 */
void vn_key(int k);
void vn_tap(int x, int y);
int  vn_tick(void);
void vn_render(void);
void vn_scene_render(void);   /* 배경+인물만 */
void vn_battle_result(int won);
int  vn_running(void);
void vn_set_bg(const wchar_t *n);
extern int vn_auto, vn_skip, vn_hide;
extern int vn_from_map;
/* 저장용 */
typedef struct {
    wchar_t file[NAMEMAX];
    int line;
    wchar_t bg[NAMEMAX], bgm[NAMEMAX];
    wchar_t ch[4][NAMEMAX], ex[4][NAMEMAX];
    int from_map;
} VnSave;
void vn_save_state(VnSave *v);
void vn_load_state(VnSave *v);
void log_add(const wchar_t *name, const wchar_t *s);
void log_render(void);
void log_key(int k);
void log_tap(int x, int y);

/* rpg.c (원작 진행 규칙 모드) */
int  rpg_available(void);
void rpg_new_game(void);
void rpg_key(int k);
void rpg_keyup(int k);
void rpg_tap(int x, int y);
int  rpg_tick(void);
void rpg_render(void);
int  rpg_active(void);
void rpg_event_done(void);
void rpg_battle_done(int won);
int  rpg_save_size(void);
void *rpg_state(void);
void rpg_after_load(int where);

/* battle.c */
void battle_start(const wchar_t *list, int boss, const wchar_t *bg, int noescape, const wchar_t *bgm);
void battle_key(int k);
void battle_tap(int x, int y);
int  battle_tick(void);
void battle_render(void);

/* ui.c */
void ui_title_enter(void);
void ui_key(int k);
void ui_tap(int x, int y);
int  ui_tick(void);
void ui_render(void);
void ui_open_menu(int ret);
void ui_open_shop(const wchar_t *list);
void ui_open_inn(int price);
void ui_open_map(void);
void ui_open_saveload(int save, int ret);
void ui_game_over(void);
void ui_ending(void);
int rpg_story(void);
int rpg_story_count(void);
const wchar_t *rpg_story_title(int i);
int rpg_story_event(int i);
void rpg_story_start(int i);
void rpg_story_stop(void);
void dungeon_enter(int node);
void dungeon_return(int won);
int  in_dungeon(void);
extern int cur_node, dun_step;
int  save_slot(int slot);
int  load_slot(int slot);
int  slot_info(int slot, wchar_t *out, int max);
void auto_save(void);
void soft_labels(const wchar_t *l, const wchar_t *r);

#endif
