/* M480Player - video player window contents (FFmpeg decode, waveOut sound, GDI picture) */
#ifndef M480_PLAYER_H
#define M480_PLAYER_H

#include <windows.h>

typedef struct Player Player;

enum { PS_LOADING, PS_PLAYING, PS_PAUSED, PS_BUFFERING, PS_ENDED, PS_ERROR };
enum { ORI_PORTRAIT, ORI_LAND_LEFT, ORI_LAND_RIGHT };
/* screen direction setting */
enum { OM_AUTO, OM_PORTRAIT, OM_LANDSCAPE };
/* result of player_tap */
enum { TAP_NONE, TAP_BACK, TAP_PIP, TAP_NEXT };

typedef struct {
	const WCHAR *vpath;     /* the file (video, or video + sound, or sound only) */
	const WCHAR *apath;     /* separate sound file (M480Tube saves .v + .a) or NULL */
	const char *title;      /* UTF-8 */
	long dur_hint;          /* ms, 0 = read from the file */
	long start_ms;          /* resume position */
	int ori_mode;           /* OM_* */
	int land_ori;           /* ORI_LAND_LEFT / RIGHT: the landscape direction to use */
	int fill;               /* start in 'fill the screen' mode */
	int show_stats;
	int has_next;           /* show the [다음] button */
} PlayReq;

Player *player_open(HWND hwnd, const PlayReq *r);
long    player_position(Player *p);         /* ms */
long    player_duration(Player *p);         /* ms, 0 unknown */
int     player_state(Player *p);
void    player_set_pip(Player *p, int on, int hidden);
void    player_toggle_pause(Player *p);
void    player_src_size(Player *p, int *w, int *h);   /* shape of the picture as shown */
void    player_close(Player *p);
void    player_paint(Player *p, HDC dc);       /* WM_PAINT */
void    player_resize(Player *p);              /* WM_SIZE */
int     player_tap(Player *p, int x, int y);   /* WM_LBUTTONDOWN, client coords */
void    player_drag(Player *p, int x, int y, int up);
void    player_key(Player *p, int vk);
void    player_tick(Player *p);                /* ~4x per second from a UI timer */
int     player_orientation(Player *p);
int     player_land_ori(Player *p);            /* last landscape direction used */
int     player_fill(Player *p);

void plog_init(void);
void plog(const char *fmt, ...);

#endif
