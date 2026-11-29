/* KTF WIPI-C ("Clet") native game support.
 * The game's client.bin (ARM/Thumb code) runs directly on the phone CPU;
 * this module supplies the KTF platform it expects: the AOT Java bridge
 * (org.kwis.msp.lcdui.*) and the WIPI-C C interfaces (kernel, graphics,
 * database, file system, media...). */
#ifndef KTF_H
#define KTF_H
#include "types.h"
#include "gfx.h"

typedef struct KtfFile { char name[96]; u8 *data; u32 len; } KtfFile;

typedef struct KtfGame {
    char name[128];            /* UTF-8 */
    char aid[32], pid[32], mclass[64];
    int scr_w, scr_h;
    u8 *client; u32 client_len; u32 bss;
    void *jar;                 /* Zip* with resources */
    void *outer;               /* Zip* of the game package (zip form) or NULL */
    char phone[32];            /* phone number reported to the game */
    char datadir[512];         /* folder with downloaded files (i_pack.dat ...) or "" */
    char savedir[512];         /* writable folder for this game's files / DB */
} KtfGame;

/* load from a .zip / folder / jar path; 1 ok */
int ktf_open(KtfGame *g, const char *path, char *err, int errmax);
int ktf_start(KtfGame *g, Surf *screen, char *err, int errmax);
/* run due timers / events; returns 0 when the game ended */
int ktf_step(void);
int ktf_idle_ms(void);         /* ms until the next timer */
void ktf_key(int down, int phone_key);   /* PK_* from host.h */
void ktf_pointer(int type, int x, int y);
void ktf_pause(int paused);
void ktf_quit(void);

void ktf_set_sound(int on);
void ktf_close(KtfGame *g);
void ktf_request_repaint(void);
const char *ktf_fail_message(void);
extern void (*ktf_log_hook)(const char *s);
#endif
