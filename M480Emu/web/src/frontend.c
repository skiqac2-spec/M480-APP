/* M480 웹 GBA 에뮬레이터 - libretro gpSP 를 감싸는 작은 프론트엔드 (WebAssembly).
 *
 * 롬 파일은 메모리에 통째로 올리지 않는다. gpSP 는 libretro VFS 로 롬을 열고,
 * 여기서는 그 VFS 를 JavaScript(Web Worker) 의 File.slice + FileReaderSync 로
 * 이어 준다. gpSP 는 앞 32MB(앞 16MB + 4MB 창 4개)만 1MB 블록 버퍼에 두고,
 * 뱅크가 바뀐 창의 페이지는 필요할 때 32KB 씩 다시 읽는다. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <emscripten.h>
#include "libretro.h"

/* ---- JavaScript 쪽 함수 (worker.js 의 Module.romRead 등) ---- */
EM_JS(double, js_rom_size, (void), { return Module.romSize(); });
EM_JS(int, js_rom_read, (double off, uint8_t *dst, int len), { return Module.romRead(off, dst, len); });
EM_JS(void, js_log, (const char *msg), { Module.log(UTF8ToString(msg)); });

int web_skip_frame = 0;           /* libretro.c (웹 패치) 가 읽는다 */
extern uint16_t xrom_bank[4];     /* gba_memory.c (M480 매퍼) */
extern uint32_t gamepak_file_blocks;
extern uint8_t gamepak_backup[];
extern uint32_t backup_type;
extern uint32_t flash_bank_cnt;

#define ROM_PATH "/rom.gba"

/* ---- VFS: /rom.gba 하나만 읽기 전용으로 연다. 나머지(바이오스 등)는 없음 ---- */
struct retro_vfs_file_handle { int64_t pos; };

static const char *vfs_get_path(struct retro_vfs_file_handle *h) { return ROM_PATH; }
static struct retro_vfs_file_handle *vfs_open(const char *path, unsigned mode, unsigned hints)
{
   if (!path || strcmp(path, ROM_PATH) || (mode & RETRO_VFS_FILE_ACCESS_WRITE))
      return NULL;
   struct retro_vfs_file_handle *h = calloc(1, sizeof(*h));
   return h;
}
static int vfs_close(struct retro_vfs_file_handle *h) { free(h); return 0; }
static int64_t vfs_size(struct retro_vfs_file_handle *h) { return (int64_t)js_rom_size(); }
static int64_t vfs_tell(struct retro_vfs_file_handle *h) { return h->pos; }
static int64_t vfs_seek(struct retro_vfs_file_handle *h, int64_t off, int whence)
{
   int64_t base = whence == RETRO_VFS_SEEK_POSITION_CURRENT ? h->pos :
                  whence == RETRO_VFS_SEEK_POSITION_END ? (int64_t)js_rom_size() : 0;
   h->pos = base + off;
   return h->pos;
}
static int64_t vfs_read(struct retro_vfs_file_handle *h, void *buf, uint64_t len)
{
   int n = js_rom_read((double)h->pos, (uint8_t *)buf, (int)len);
   if (n < 0) return -1;
   h->pos += n;
   return n;
}
static int64_t vfs_write(struct retro_vfs_file_handle *h, const void *b, uint64_t l) { return -1; }
static int vfs_flush(struct retro_vfs_file_handle *h) { return 0; }
static int vfs_remove(const char *p) { return -1; }
static int vfs_rename(const char *a, const char *b) { return -1; }
static int64_t vfs_truncate(struct retro_vfs_file_handle *h, int64_t l) { return -1; }

static struct retro_vfs_interface vfs = {
   vfs_get_path, vfs_open, vfs_close, vfs_size, vfs_tell, vfs_seek, vfs_read,
   vfs_write, vfs_flush, vfs_remove, vfs_rename, vfs_truncate
};

/* ---- 화면 / 소리 / 입력 ---- */
static uint32_t fb[240 * 160];        /* RGBA (캔버스 ImageData 그대로) */
static int frame_ready;
#define AUDIO_MAX (65536 / 60 * 2 * 8)
static int16_t audio_buf[AUDIO_MAX];
static int audio_count;               /* int16 개수 (스테레오라 프레임의 2배) */
static uint32_t pad_mask;

static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
   char msg[512];
   va_list ap;
   va_start(ap, fmt);
   vsnprintf(msg, sizeof(msg), fmt, ap);
   va_end(ap);
   js_log(msg);
}

static bool env_cb(unsigned cmd, void *data)
{
   switch (cmd)
   {
   case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
      struct retro_vfs_interface_info *vi = data;
      if (vi->required_interface_version > 2) return false;
      vi->required_interface_version = 2;
      vi->iface = &vfs;
      return true;
   }
   case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
      ((struct retro_log_callback *)data)->log = log_cb;
      return true;
   case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
   case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
      *(const char **)data = "/sys";
      return true;
   case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
      return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
   case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
   case RETRO_ENVIRONMENT_GET_CAN_DUPE:
      if (data) *(bool *)data = true;
      return true;
   case RETRO_ENVIRONMENT_GET_VARIABLE: {
      struct retro_variable *v = data;
      /* 내장 바이오스를 쓴다 (사용자 바이오스 파일 없음) */
      if (!strcmp(v->key, "gpsp_bios")) { v->value = "builtin"; return true; }
      if (!strcmp(v->key, "gpsp_boot_mode")) { v->value = "game"; return true; }
      v->value = NULL;
      return false;
   }
   default:
      return false;
   }
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
   if (!data) return;                 /* 건너뛴 프레임 */
   const uint8_t *src = data;
   for (unsigned y = 0; y < h && y < 160; y++)
   {
      const uint16_t *s = (const uint16_t *)(src + y * pitch);
      uint32_t *d = fb + y * 240;
      for (unsigned x = 0; x < w && x < 240; x++)
      {
         uint32_t p = s[x];
         uint32_t r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
         r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
         d[x] = 0xFF000000u | (b << 16) | (g << 8) | r;
      }
   }
   frame_ready = 1;
}

static size_t audio_batch_cb(const int16_t *data, size_t frames)
{
   size_t n = frames * 2;
   if (audio_count + (int)n > AUDIO_MAX) n = AUDIO_MAX - audio_count;
   memcpy(audio_buf + audio_count, data, n * sizeof(int16_t));
   audio_count += (int)n;
   return frames;
}
static void audio_cb(int16_t l, int16_t r) { int16_t s[2] = { l, r }; audio_batch_cb(s, 1); }
static void input_poll_cb(void) {}
static int16_t input_state_cb(unsigned port, unsigned dev, unsigned idx, unsigned id)
{
   if (port || dev != RETRO_DEVICE_JOYPAD) return 0;
   if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)pad_mask;
   return (pad_mask >> id) & 1;
}

/* ---- JavaScript 에서 부르는 함수 ---- */
EMSCRIPTEN_KEEPALIVE int web_init(void)
{
   retro_set_environment(env_cb);
   retro_set_video_refresh(video_cb);
   retro_set_audio_sample(audio_cb);
   retro_set_audio_sample_batch(audio_batch_cb);
   retro_set_input_poll(input_poll_cb);
   retro_set_input_state(input_state_cb);
   retro_init();
   return 1;
}

EMSCRIPTEN_KEEPALIVE int web_load(void)
{
   struct retro_game_info gi = { ROM_PATH, NULL, 0, NULL };
   return retro_load_game(&gi) ? 1 : 0;
}

/* frames 만큼 돌린다. 마지막 프레임만 그린다 (앞 프레임은 그리기 생략). */
EMSCRIPTEN_KEEPALIVE int web_run(int frames, uint32_t mask)
{
   pad_mask = mask;
   frame_ready = 0;
   for (int i = 0; i < frames; i++)
   {
      web_skip_frame = (i + 1 < frames);
      retro_run();
   }
   web_skip_frame = 0;
   return frame_ready;
}

EMSCRIPTEN_KEEPALIVE uint32_t *web_fb(void) { return fb; }
EMSCRIPTEN_KEEPALIVE int16_t *web_audio(void) { return audio_buf; }
EMSCRIPTEN_KEEPALIVE int web_audio_count(void) { int n = audio_count; audio_count = 0; return n; }
EMSCRIPTEN_KEEPALIVE void web_reset(void) { retro_reset(); }

EMSCRIPTEN_KEEPALIVE uint8_t *web_backup(void) { return gamepak_backup; }
/* 내보낼 세이브 크기: SRAM 64KB(이 게임), 플래시 64/128KB, EEPROM 8KB */
EMSCRIPTEN_KEEPALIVE int web_backup_size(void)
{
   switch (backup_type)
   {
   case 1: return flash_bank_cnt == 2 ? 0x20000 : 0x10000; /* BACKUP_FLASH (2 = 128KB) */
   case 2: return 0x2000;                                     /* BACKUP_EEPROM */
   default: return 0x10000;                                   /* SRAM / 아직 모름 */
   }
}

EMSCRIPTEN_KEEPALIVE int web_state_size(void) { return (int)retro_serialize_size(); }
EMSCRIPTEN_KEEPALIVE int web_state_save(void *dst, int size) { return retro_serialize(dst, size); }
EMSCRIPTEN_KEEPALIVE int web_state_load(const void *src, int size) { return retro_unserialize(src, size); }

EMSCRIPTEN_KEEPALIVE uint16_t *web_banks(void) { return xrom_bank; }
EMSCRIPTEN_KEEPALIVE uint32_t web_file_pages(void) { return gamepak_file_blocks; }
