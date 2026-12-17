/* M480Emu Web - minimal libretro frontend for gpSP compiled to WebAssembly.
 * The JavaScript worker (web/core-worker.js) drives these exported functions.
 * The ROM file is mounted with Emscripten WORKERFS, so gpSP reads it lazily
 * through File.slice + FileReaderSync (only the front 16MB and the selected
 * 4MB blocks of an expanded M480 ROM are ever read). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdarg.h>
#include <stdlib.h>
#include <stdbool.h>
#include <emscripten.h>
#include "libretro.h"

#define EXPORT EMSCRIPTEN_KEEPALIVE

static uint32_t fb_rgba[240 * 160];
static int fb_w = 240, fb_h = 160, fb_new;
#define AUDIO_MAX 8192
static int16_t audio_buf[AUDIO_MAX * 2];
static int audio_count;              /* stereo frames */
static uint32_t pad_mask;
static double sample_rate = 32768.0, fps = 59.7275;

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
    va_list ap;
    (void)level;
    va_start(ap, fmt);
    vprintf(fmt, ap);
    va_end(ap);
}

static const char *var_value(const char *key)
{
    if (!strcmp(key, "gpsp_bios")) return "builtin";
    if (!strcmp(key, "gpsp_boot_mode")) return "game";
    if (!strcmp(key, "gpsp_frameskip")) return "disabled";
    if (!strcmp(key, "gpsp_sound_rate")) return "32768";
    if (!strcmp(key, "gpsp_drc")) return "disabled";
    if (!strcmp(key, "gpsp_color_correction")) return "disabled";
    if (!strcmp(key, "gpsp_frame_mixing")) return "disabled";
    if (!strcmp(key, "gpsp_sprlim")) return "disabled";
    if (!strcmp(key, "gpsp_rtc")) return "auto";
    if (!strcmp(key, "gpsp_rumble")) return "disabled";
    return NULL;
}

static bool env_cb(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = log_cb;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = "/sys";
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = (struct retro_variable *)data;
        v->value = var_value(v->key);
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    default:
        return false;
    }
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
    unsigned x, y;
    if (!data) return;                   /* duplicated frame */
    if (w > 240) w = 240;
    if (h > 160) h = 160;
    for (y = 0; y < h; y++) {
        const uint16_t *src = (const uint16_t *)((const uint8_t *)data + y * pitch);
        uint32_t *dst = fb_rgba + y * w;
        for (x = 0; x < w; x++) {
            uint32_t c = src[x];
            uint32_t r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
            r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
            dst[x] = 0xFF000000u | (b << 16) | (g << 8) | r;   /* little-endian RGBA */
        }
    }
    fb_w = w; fb_h = h; fb_new = 1;
}

static size_t audio_batch_cb(const int16_t *data, size_t frames)
{
    size_t n = frames;
    if (audio_count + (int)n > AUDIO_MAX) n = AUDIO_MAX - audio_count;
    memcpy(audio_buf + audio_count * 2, data, n * 4);
    audio_count += (int)n;
    return frames;
}

static void audio_cb(int16_t l, int16_t r)
{
    int16_t s[2] = { l, r };
    audio_batch_cb(s, 1);
}

static void input_poll_cb(void) {}

static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port || device != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)(pad_mask & 0xFFFF);
    return (pad_mask >> id) & 1;
}

EXPORT int wm_init(void)
{
    retro_set_environment(env_cb);
    retro_set_video_refresh(video_cb);
    retro_set_audio_sample(audio_cb);
    retro_set_audio_sample_batch(audio_batch_cb);
    retro_set_input_poll(input_poll_cb);
    retro_set_input_state(input_state_cb);
    retro_init();
    return 0;
}

EXPORT int wm_load(const char *path)
{
    struct retro_game_info info;
    struct retro_system_av_info av;
    memset(&info, 0, sizeof(info));
    info.path = path;
    if (!retro_load_game(&info)) return -1;
    retro_get_system_av_info(&av);
    sample_rate = av.timing.sample_rate;
    fps = av.timing.fps;
    return 0;
}

EXPORT void wm_run(uint32_t mask)
{
    pad_mask = mask;
    audio_count = 0;
    fb_new = 0;
    retro_run();
}

EXPORT void wm_reset(void) { retro_reset(); }
EXPORT uint32_t *wm_fb(void) { return fb_rgba; }
EXPORT int wm_fb_new(void) { return fb_new; }
EXPORT int16_t *wm_audio(void) { return audio_buf; }
EXPORT int wm_audio_count(void) { return audio_count; }
EXPORT double wm_sample_rate(void) { return sample_rate; }
EXPORT double wm_fps(void) { return fps; }

/* Battery save (gamepak_backup, 128KB buffer). */
extern uint32_t backup_type;
EXPORT void *wm_save_ptr(void) { return retro_get_memory_data(RETRO_MEMORY_SAVE_RAM); }
EXPORT int wm_save_size(void) { return (int)retro_get_memory_size(RETRO_MEMORY_SAVE_RAM); }
EXPORT int wm_backup_type(void) { return (int)backup_type; }

/* Save states */
static uint8_t *state_buf;
static size_t state_cap;
EXPORT int wm_state_size(void) { return (int)retro_serialize_size(); }
EXPORT uint8_t *wm_state_buf(int size)
{
    if ((size_t)size > state_cap) {
        free(state_buf);
        state_buf = (uint8_t *)malloc(size);
        state_cap = state_buf ? (size_t)size : 0;
    }
    return state_buf;
}
EXPORT int wm_state_save(void)
{
    size_t n = retro_serialize_size();
    if (!wm_state_buf((int)n)) return -1;
    return retro_serialize(state_buf, n) ? (int)n : -1;
}
EXPORT int wm_state_load(int size) { return retro_unserialize(state_buf, size) ? 0 : -1; }

/* M480 expanded ROM mapper info (for the status line and tests). */
extern uint16_t xrom_bank[4];
extern bool xrom_resident;
extern uint32_t xrom_slot_count, xrom_block_loads;
EXPORT uint32_t wm_xrom_banks(void)
{
    return (xrom_bank[0] & 0xFF) | ((xrom_bank[1] & 0xFF) << 8) |
           ((xrom_bank[2] & 0xFF) << 16) | ((uint32_t)(xrom_bank[3] & 0xFF) << 24);
}
EXPORT int wm_xrom_resident(void) { return xrom_resident; }
EXPORT int wm_xrom_loads(void) { return (int)xrom_block_loads; }
EXPORT int wm_xrom_slots(void) { return (int)xrom_slot_count; }
