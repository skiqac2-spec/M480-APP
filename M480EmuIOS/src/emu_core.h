/* gpSP(libretro) 를 감싸는 아주 얇은 층. iOS 앱과 PC 시험 도구가 함께 쓴다. */
#ifndef EMU_CORE_H
#define EMU_CORE_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* libretro RETRO_DEVICE_ID_JOYPAD_* 번호의 비트 */
enum {
    EMU_B = 1 << 0, EMU_SELECT = 1 << 2, EMU_START = 1 << 3,
    EMU_UP = 1 << 4, EMU_DOWN = 1 << 5, EMU_LEFT = 1 << 6, EMU_RIGHT = 1 << 7,
    EMU_A = 1 << 8, EMU_L = 1 << 10, EMU_R = 1 << 11
};

/* system_dir: gba_bios.bin 을 찾는 폴더(없으면 내장 BIOS). sav_path: .sav 파일 */
bool emu_load(const char *rom_path, const char *system_dir, const char *sav_path);
void emu_unload(void);
bool emu_loaded(void);
void emu_run_frame(void);
void emu_reset(void);

void emu_set_buttons(uint32_t mask);

/* 마지막 화면 (RGB565, 240x160, pitch 는 픽셀 단위 240) */
const uint16_t *emu_frame(unsigned *w, unsigned *h);
uint32_t emu_frame_count(void);

double emu_fps(void);          /* 59.7275 */
double emu_sample_rate(void);  /* 코어 출력 샘플레이트 */

/* 소리: int16 스테레오 프레임 링버퍼 (단일 생산자/단일 소비자) */
size_t emu_audio_available(void);
size_t emu_audio_read(int16_t *dst, size_t frames);
void emu_audio_clear(void);

/* SRAM: 바뀌었을 때만 파일로 쓴다. force 면 항상 쓴다. 쓰면 true */
bool emu_sram_flush(bool force);
const uint8_t *emu_sram(size_t *size);

bool emu_state_save(const char *path);
bool emu_state_load(const char *path);

const char *emu_last_error(void);

/* 롬 파일에서 실제로 읽은 바이트 수와, 읽은 4MB 블록 표시 (시험용) */
#define EMU_MAX_BLOCKS 128
uint64_t emu_rom_read_stats(uint8_t blocks[EMU_MAX_BLOCKS]);
void emu_rom_read_stats_reset(void);

#ifdef __cplusplus
}
#endif
#endif
