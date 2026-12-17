/* Minimal libretro frontend for gpSP (statically linked).  See frontend.h. */
#define _FILE_OFFSET_BITS 64
#include "frontend.h"
#include "libretro.h"

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, "M480Emu", __VA_ARGS__)
#else
#define LOGI(...) do { fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)
#endif

#define ROM_PREFIX "/m480fd/"

static char g_sysdir[1024] = ".";
static char g_msg[256];
static int g_loaded;
static uint32_t g_input;
static uint16_t g_frame[FE_W * FE_H];
static struct retro_system_av_info g_av;

/* ---------- options ---------- */
#define MAX_OPTS 16
static struct { char key[48]; char val[48]; } g_opts[MAX_OPTS];
static int g_nopts;

void fe_set_option(const char *key, const char *value)
{
  int i;
  for (i = 0; i < g_nopts; i++)
    if (!strcmp(g_opts[i].key, key)) break;
  if (i == g_nopts) {
    if (g_nopts == MAX_OPTS) return;
    g_nopts++;
  }
  snprintf(g_opts[i].key, sizeof g_opts[i].key, "%s", key);
  snprintf(g_opts[i].val, sizeof g_opts[i].val, "%s", value);
}

static const char *get_option(const char *key)
{
  int i;
  for (i = 0; i < g_nopts; i++)
    if (!strcmp(g_opts[i].key, key)) return g_opts[i].val;
  return NULL;
}

/* ---------- audio ring buffer (stereo int16) ---------- */
#define AUDIO_RING (65536 * 2)          /* frames; ~1s at 64kHz */
static int16_t g_audio[AUDIO_RING * 2];
static unsigned g_aread, g_awrite;    /* in frames, wrap at AUDIO_RING */

static size_t audio_batch(const int16_t *data, size_t frames)
{
  size_t i;
  for (i = 0; i < frames; i++) {
    unsigned next = (g_awrite + 1) % AUDIO_RING;
    if (next == g_aread) break; /* full: drop */
    g_audio[g_awrite * 2] = data[i * 2];
    g_audio[g_awrite * 2 + 1] = data[i * 2 + 1];
    g_awrite = next;
  }
  return frames;
}

static void audio_sample(int16_t l, int16_t r)
{
  int16_t s[2] = {l, r};
  audio_batch(s, 1);
}

int fe_audio_take(int16_t *dst, int max_frames)
{
  int n = 0;
  while (n < max_frames && g_aread != g_awrite) {
    dst[n * 2] = g_audio[g_aread * 2];
    dst[n * 2 + 1] = g_audio[g_aread * 2 + 1];
    g_aread = (g_aread + 1) % AUDIO_RING;
    n++;
  }
  return n;
}

void fe_audio_clear(void) { g_aread = g_awrite = 0; }

/* ---------- video / input ---------- */
static void video_refresh(const void *data, unsigned w, unsigned h, size_t pitch)
{
  unsigned y;
  if (!data || w > FE_W || h > FE_H) return; /* frame dupe */
  for (y = 0; y < h; y++)
    memcpy(&g_frame[y * FE_W], (const uint8_t *)data + y * pitch, w * 2);
}

static void input_poll(void) {}

static int16_t input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
  if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
  if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)(g_input & 0xFFFF);
  if (id < 16) return (g_input >> id) & 1;
  return 0;
}

void fe_set_input(uint32_t mask) { g_input = mask; }
const uint16_t *fe_frame(void) { return g_frame; }

/* ---------- VFS: plain POSIX files, plus "/m480fd/N" for a ROM descriptor ---------- */
struct retro_vfs_file_handle {
  int fd;
  int is_rom;
  int64_t pos;
  char path[512];
};

static uint64_t g_rom_bytes;
static uint8_t g_rom_blocks_read[256]; /* 4MB blocks, up to 1GB */
static int g_rom_fd = -1;

uint64_t fe_rom_bytes_read(void) { return g_rom_bytes; }
int fe_rom_block_was_read(int b) { return b >= 0 && b < 256 && g_rom_blocks_read[b]; }
void fe_rom_reset_read_log(void) { g_rom_bytes = 0; memset(g_rom_blocks_read, 0, sizeof g_rom_blocks_read); }

static const char *vfs_get_path(struct retro_vfs_file_handle *h) { return h->path; }

static struct retro_vfs_file_handle *vfs_open(const char *path, unsigned mode, unsigned hints)
{
  struct retro_vfs_file_handle *h;
  int fd, flags;
  (void)hints;
  if (!path) return NULL;
  if (!strncmp(path, ROM_PREFIX, strlen(ROM_PREFIX))) {
    if (g_rom_fd < 0 || (mode & RETRO_VFS_FILE_ACCESS_WRITE)) return NULL;
    fd = dup(g_rom_fd);
  } else {
    if ((mode & RETRO_VFS_FILE_ACCESS_READ_WRITE) == RETRO_VFS_FILE_ACCESS_READ_WRITE)
      flags = O_RDWR | O_CREAT | ((mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) ? 0 : O_TRUNC);
    else if (mode & RETRO_VFS_FILE_ACCESS_WRITE)
      flags = O_WRONLY | O_CREAT | ((mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) ? 0 : O_TRUNC);
    else
      flags = O_RDONLY;
    fd = open(path, flags | O_CLOEXEC, 0644);
  }
  if (fd < 0) return NULL;
  h = (struct retro_vfs_file_handle *)calloc(1, sizeof *h);
  if (!h) { close(fd); return NULL; }
  h->fd = fd;
  h->is_rom = !strncmp(path, ROM_PREFIX, strlen(ROM_PREFIX));
  snprintf(h->path, sizeof h->path, "%s", path);
  return h;
}

static int vfs_close(struct retro_vfs_file_handle *h)
{
  if (!h) return -1;
  close(h->fd);
  free(h);
  return 0;
}

static int64_t vfs_size(struct retro_vfs_file_handle *h)
{
  struct stat st;
  if (fstat(h->fd, &st) != 0) return -1;
  return (int64_t)st.st_size;
}

static int64_t vfs_tell(struct retro_vfs_file_handle *h) { return h->pos; }

static int64_t vfs_seek(struct retro_vfs_file_handle *h, int64_t off, int whence)
{
  int64_t np;
  if (whence == RETRO_VFS_SEEK_POSITION_START) np = off;
  else if (whence == RETRO_VFS_SEEK_POSITION_CURRENT) np = h->pos + off;
  else np = vfs_size(h) + off;
  if (np < 0) return -1;
  h->pos = np;
  return 0;
}

static int64_t vfs_read(struct retro_vfs_file_handle *h, void *buf, uint64_t len)
{
  uint64_t done = 0;
  while (done < len) {
    ssize_t r = pread(h->fd, (char *)buf + done, (size_t)(len - done), (off_t)(h->pos + done));
    if (r < 0) { if (errno == EINTR) continue; break; }
    if (r == 0) break;
    done += (uint64_t)r;
  }
  if (h->is_rom && done) {
    uint64_t b0 = (uint64_t)h->pos >> 22, b1 = ((uint64_t)h->pos + done - 1) >> 22, b;
    for (b = b0; b <= b1 && b < 256; b++) g_rom_blocks_read[b] = 1;
    g_rom_bytes += done;
  }
  h->pos += (int64_t)done;
  return (int64_t)done;
}

static int64_t vfs_write(struct retro_vfs_file_handle *h, const void *buf, uint64_t len)
{
  ssize_t r = pwrite(h->fd, buf, (size_t)len, (off_t)h->pos);
  if (r < 0) return -1;
  h->pos += r;
  return r;
}

static int vfs_flush(struct retro_vfs_file_handle *h) { (void)h; return 0; }
static int vfs_remove(const char *p) { return unlink(p); }
static int vfs_rename(const char *a, const char *b) { return rename(a, b); }
static int64_t vfs_truncate(struct retro_vfs_file_handle *h, int64_t len) { return ftruncate(h->fd, (off_t)len); }

static struct retro_vfs_interface g_vfs = {
  vfs_get_path, vfs_open, vfs_close, vfs_size, vfs_tell, vfs_seek, vfs_read,
  vfs_write, vfs_flush, vfs_remove, vfs_rename, vfs_truncate,
  NULL, NULL, NULL, NULL, NULL, NULL, NULL
};

/* ---------- environment ---------- */
static void log_cb(enum retro_log_level level, const char *fmt, ...)
{
  char buf[512];
  va_list ap;
  (void)level;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof buf, fmt, ap);
  va_end(ap);
  LOGI("%s", buf);
}

static bool environment(unsigned cmd, void *data)
{
  switch (cmd) {
  case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
    ((struct retro_log_callback *)data)->log = log_cb;
    return true;
  case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
    return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
  case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
  case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
    *(const char **)data = g_sysdir;
    return true;
  case RETRO_ENVIRONMENT_GET_VARIABLE: {
    struct retro_variable *v = (struct retro_variable *)data;
    v->value = get_option(v->key);
    return v->value != NULL;
  }
  case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
    *(bool *)data = false;
    return true;
  case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
    struct retro_vfs_interface_info *vi = (struct retro_vfs_interface_info *)data;
    if (vi->required_interface_version > 2) return false;
    vi->required_interface_version = 2;
    vi->iface = &g_vfs;
    return true;
  }
  case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
    return true;
  case RETRO_ENVIRONMENT_SET_MESSAGE:
    snprintf(g_msg, sizeof g_msg, "%s", ((const struct retro_message *)data)->msg);
    LOGI("core: %s", g_msg);
    return true;
  case RETRO_ENVIRONMENT_SET_MESSAGE_EXT:
    snprintf(g_msg, sizeof g_msg, "%s", ((const struct retro_message_ext *)data)->msg);
    LOGI("core: %s", g_msg);
    return true;
  case RETRO_ENVIRONMENT_GET_MESSAGE_INTERFACE_VERSION:
    *(unsigned *)data = 1;
    return true;
  case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
    g_av = *(const struct retro_system_av_info *)data;
    return true;
  case RETRO_ENVIRONMENT_GET_CAN_DUPE:
    *(bool *)data = true;
    return true;
  default:
    return false;
  }
}

const char *fe_last_message(void) { return g_msg; }

/* ---------- lifecycle ---------- */
static int g_inited;

void fe_init(const char *sysdir)
{
  if (sysdir) snprintf(g_sysdir, sizeof g_sysdir, "%s", sysdir);
  if (g_inited) return;
  retro_set_environment(environment);
  retro_set_video_refresh(video_refresh);
  retro_set_audio_sample(audio_sample);
  retro_set_audio_sample_batch(audio_batch);
  retro_set_input_poll(input_poll);
  retro_set_input_state(input_state);
  retro_init();
  g_inited = 1;
}

int fe_load(int fd, const char *path)
{
  struct retro_game_info gi;
  char p[64];
  if (g_loaded) fe_unload();
  if (g_rom_fd >= 0) { close(g_rom_fd); g_rom_fd = -1; }
  fe_rom_reset_read_log();
  if (fd < 0) {
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) { snprintf(g_msg, sizeof g_msg, "cannot open %s", path); return -1; }
    g_rom_fd = fd;
  } else {
    g_rom_fd = dup(fd);
  }
  {
    struct stat st;
    if (g_rom_fd < 0 || fstat(g_rom_fd, &st) != 0 || !S_ISREG(st.st_mode)) {
      /* e.g. a cloud file streamed through a pipe: the mapper needs random access */
      snprintf(g_msg, sizeof g_msg, "not a seekable file");
      if (g_rom_fd >= 0) close(g_rom_fd);
      g_rom_fd = -1;
      return -2;
    }
  }
  snprintf(p, sizeof p, ROM_PREFIX "%d/game.gba", g_rom_fd);
  memset(&gi, 0, sizeof gi);
  gi.path = p;
  g_msg[0] = 0;
  if (!retro_load_game(&gi)) {
    if (!g_msg[0]) snprintf(g_msg, sizeof g_msg, "load failed");
    close(g_rom_fd);
    g_rom_fd = -1;
    return -1;
  }
  retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
  retro_get_system_av_info(&g_av);
  memset(g_frame, 0, sizeof g_frame);
  fe_audio_clear();
  g_loaded = 1;
  return 0;
}

void fe_unload(void)
{
  if (!g_loaded) return;
  retro_unload_game();
  g_loaded = 0;
  if (g_rom_fd >= 0) { close(g_rom_fd); g_rom_fd = -1; }
}

int fe_loaded(void) { return g_loaded; }

void fe_run_frame(void) { if (g_loaded) retro_run(); }
void fe_reset(void) { if (g_loaded) { retro_reset(); fe_audio_clear(); } }

double fe_fps(void) { return g_av.timing.fps > 1 ? g_av.timing.fps : 59.7275; }
double fe_sample_rate(void) { return g_av.timing.sample_rate > 1 ? g_av.timing.sample_rate : 65536.0; }

/* ---------- saves ---------- */
static uint8_t *g_sram_last; /* copy of the SRAM as last written to / read from disk */

void *fe_sram(size_t *size)
{
  *size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
  return retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
}

static int write_file(const char *path, const void *d, size_t n)
{
  char tmp[1100];
  FILE *f;
  snprintf(tmp, sizeof tmp, "%s.tmp", path);
  f = fopen(tmp, "wb");
  if (!f) return -1;
  if (fwrite(d, 1, n, f) != n) { fclose(f); unlink(tmp); return -1; }
  fflush(f);
  fsync(fileno(f));
  fclose(f);
  return rename(tmp, path);
}

static void remember_sram(void)
{
  size_t n;
  void *s = fe_sram(&n);
  if (!s || !n) return;
  free(g_sram_last);
  g_sram_last = (uint8_t *)malloc(n);
  if (g_sram_last) memcpy(g_sram_last, s, n);
}

int fe_sram_load(const char *path)
{
  size_t n;
  uint8_t *s = (uint8_t *)fe_sram(&n);
  FILE *f;
  int r = -1;
  if (s && n && (f = fopen(path, "rb"))) {
    size_t got = fread(s, 1, n, f);
    fclose(f);
    r = got > 0 ? 0 : -1;
  }
  remember_sram();
  return r;
}

int fe_sram_save(const char *path)
{
  size_t n;
  void *s = fe_sram(&n);
  if (!s || !n) return -1;
  if (g_sram_last && !memcmp(g_sram_last, s, n)) return 1; /* unchanged */
  if (write_file(path, s, n) != 0) return -1;
  remember_sram();
  return 0;
}

int fe_state_save(const char *path)
{
  size_t n = retro_serialize_size();
  void *b;
  int r = -1;
  if (!n || !(b = malloc(n))) return -1;
  if (retro_serialize(b, n)) r = write_file(path, b, n);
  free(b);
  return r;
}

int fe_state_load(const char *path)
{
  size_t n = retro_serialize_size();
  void *b;
  FILE *f;
  int r = -1;
  if (!n || !(b = malloc(n))) return -1;
  if ((f = fopen(path, "rb"))) {
    size_t got = fread(b, 1, n, f);
    fclose(f);
    if (got == n && retro_unserialize(b, n)) r = 0;
  }
  free(b);
  if (r == 0) fe_audio_clear();
  return r;
}
