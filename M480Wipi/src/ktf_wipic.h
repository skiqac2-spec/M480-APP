/* shared state between the KTF Java layer, WIPI-C and the app driver */
#ifndef KTF_WIPIC_H
#define KTF_WIPIC_H
#include "ktf_int.h"

typedef struct KtfLcd {
    int w, h;
    JObj *jlet, *display, *eventq, *listener, *graphics;
    JObj *cards[16];
    int ncards;
    int repaint, painting, quit;
    int clip[4];
} KtfLcd;
extern KtfLcd L;

/* WIPI-C framebuffer (MC_GrpFrameBuffer) */
typedef struct WFb { u32 w, h, bpl, bpp, buf; } WFb;
typedef struct WImage { WFb img, mask; u32 loop, delay, animated, buf, offset, current, len; } WImage;

const char *ktf_app_property(const char *key);
void ktf_paint_now(void);
void ktf_fatal(const char *msg);
u32 wmem_alloc(u32 size);           /* indirect handle */
void wmem_free(u32 h);
static inline void *wmem_ptr(u32 h) { return h ? (void *)(uintptr_t)(*(u32 *)(uintptr_t)h + 8) : NULL; }
u32 wfb_screen(void);
void ktf_screen_present(void);
int ktf_timers_due(u32 now);
int ktf_next_timer_ms(u32 now);
void wipic_reset(void);
u8 *ktf_resource(const char *name, u32 *len);
int ksc_to_u16(const u8 *in, int n, u16 *out);
extern Surf *ktf_surf;
extern int ktf_sound_on;
#endif
