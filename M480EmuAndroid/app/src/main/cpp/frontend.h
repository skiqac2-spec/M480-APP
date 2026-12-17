/* Minimal libretro frontend for the gpSP core (with the M480 mapper).
 * Shared by the Android app (jni_bridge.c) and the PC test harness. */
#ifndef M480_FRONTEND_H
#define M480_FRONTEND_H

#include <stdint.h>
#include <stddef.h>

#define FE_W 240
#define FE_H 160

/* RetroPad bits (same numbering as RETRO_DEVICE_ID_JOYPAD_*) */
enum {
  FE_B = 0, FE_SELECT = 2, FE_START = 3, FE_UP = 4, FE_DOWN = 5,
  FE_LEFT = 6, FE_RIGHT = 7, FE_A = 8, FE_L = 10, FE_R = 11
};

/* sysdir: where gba_bios.bin may be (optional, built-in BIOS otherwise) */
void fe_init(const char *sysdir);

/* Opens the ROM.  fd >= 0: an already open descriptor (Android SAF), it is
 * dup()ed so the caller may close its own copy.  Otherwise path is opened.
 * Returns 0 on success, -2 if the descriptor is not a regular (seekable) file. */
int fe_load(int fd, const char *path);
void fe_unload(void);
int fe_loaded(void);

void fe_set_input(uint32_t mask);
void fe_set_option(const char *key, const char *value); /* before fe_load */
void fe_run_frame(void);
void fe_reset(void);

/* 240x160 RGB565, always contiguous */
const uint16_t *fe_frame(void);
/* takes up to max stereo frames from the audio queue, returns count */
int fe_audio_take(int16_t *dst, int max_frames);
void fe_audio_clear(void);
double fe_fps(void);
double fe_sample_rate(void);

/* battery save (SRAM).  Size is the core's 128KB buffer. */
void *fe_sram(size_t *size);
int fe_sram_load(const char *path);
int fe_sram_save(const char *path); /* writes only if changed since last load/save */
int fe_state_save(const char *path);
int fe_state_load(const char *path);

/* statistics for tests: which 4MB blocks of the ROM file were read */
uint64_t fe_rom_bytes_read(void);
int fe_rom_block_was_read(int block);
void fe_rom_reset_read_log(void);
const char *fe_last_message(void);

#endif
