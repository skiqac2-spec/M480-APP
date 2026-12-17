/* gpSP libretro 코어를 정적으로 묶어 쓰는 프론트엔드 층.
 * - 인터프리터 빌드 (HAVE_DYNAREC 없음): iOS 는 JIT 금지.
 * - 롬은 경로로 넘긴다 (need_fullpath). 코어는 32KB 페이지 단위로 필요한 부분만 읽는다.
 */
#include "emu_core.h"
#include "libretro.h"

#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define AUDIO_RING_FRAMES 16384           /* 2의 거듭제곱 */
#define SRAM_SIZE_MAX     0x20000

static char g_system_dir[1024];
static char g_sav_path[1024];
static char g_error[256];
static bool g_loaded, g_inited;
static uint32_t g_buttons;

static uint16_t g_frame[2][240 * 160];
static atomic_int g_front;
static atomic_uint g_frames;
static unsigned g_fw = 240, g_fh = 160;

static int16_t g_ring[AUDIO_RING_FRAMES * 2];
static atomic_size_t g_ring_w, g_ring_r;

static uint8_t g_sram_shadow[SRAM_SIZE_MAX];
static double g_fps = 59.7275, g_rate = 65536.0;

static void set_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(g_error, sizeof g_error, fmt, ap);
    va_end(ap);
}

const char *emu_last_error(void) { return g_error; }

/* ------------------------------------------------------------ VFS
 * 코어의 파일 읽기를 직접 처리한다: 버퍼 없이 요청한 만큼만 읽고,
 * 롬 파일의 어느 4MB 블록을 읽었는지 기록한다 (시험용). */
struct retro_vfs_file_handle { FILE *fp; char *path; bool is_rom; };

static char g_rom_path[1024];
static uint64_t g_rom_bytes_read;
static uint8_t g_rom_blocks[EMU_MAX_BLOCKS];

static const char *vfs_get_path(struct retro_vfs_file_handle *h) { return h->path; }

static struct retro_vfs_file_handle *vfs_open(const char *path, unsigned mode, unsigned hints)
{
    const char *m;
    struct retro_vfs_file_handle *h;
    FILE *fp;
    (void)hints;
    if ((mode & RETRO_VFS_FILE_ACCESS_READ_WRITE) == RETRO_VFS_FILE_ACCESS_READ_WRITE)
        m = (mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) ? "r+b" : "w+b";
    else if (mode & RETRO_VFS_FILE_ACCESS_WRITE)
        m = (mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) ? "r+b" : "wb";
    else
        m = "rb";
    fp = fopen(path, m);
    if (!fp) return NULL;
    setvbuf(fp, NULL, _IONBF, 0);
    h = calloc(1, sizeof *h);
    h->fp = fp;
    h->path = strdup(path);
    h->is_rom = !strcmp(path, g_rom_path);
    return h;
}

static int vfs_close(struct retro_vfs_file_handle *h)
{
    if (!h) return -1;
    fclose(h->fp);
    free(h->path);
    free(h);
    return 0;
}

static int64_t vfs_size(struct retro_vfs_file_handle *h)
{
    off_t cur = ftello(h->fp), end;
    fseeko(h->fp, 0, SEEK_END);
    end = ftello(h->fp);
    fseeko(h->fp, cur, SEEK_SET);
    return end;
}

static int64_t vfs_tell(struct retro_vfs_file_handle *h) { return ftello(h->fp); }

static int64_t vfs_seek(struct retro_vfs_file_handle *h, int64_t off, int whence)
{
    int w = whence == RETRO_VFS_SEEK_POSITION_CURRENT ? SEEK_CUR :
            whence == RETRO_VFS_SEEK_POSITION_END ? SEEK_END : SEEK_SET;
    if (fseeko(h->fp, (off_t)off, w) != 0) return -1;
    return ftello(h->fp);
}

static int64_t vfs_read(struct retro_vfs_file_handle *h, void *s, uint64_t len)
{
    off_t pos = h->is_rom ? ftello(h->fp) : 0;
    size_t n = fread(s, 1, (size_t)len, h->fp);
    if (h->is_rom && n) {
        uint64_t b0 = (uint64_t)pos >> 22, b1 = ((uint64_t)pos + n - 1) >> 22, b;
        for (b = b0; b <= b1 && b < EMU_MAX_BLOCKS; b++) g_rom_blocks[b] = 1;
        g_rom_bytes_read += n;
    }
    if (n == 0 && ferror(h->fp)) return -1;
    return (int64_t)n;
}

static int64_t vfs_write(struct retro_vfs_file_handle *h, const void *s, uint64_t len)
{
    return (int64_t)fwrite(s, 1, (size_t)len, h->fp);
}

static int vfs_flush(struct retro_vfs_file_handle *h) { return fflush(h->fp); }
static int vfs_remove(const char *path) { return remove(path); }
static int vfs_rename(const char *a, const char *b) { return rename(a, b); }
static int64_t vfs_truncate(struct retro_vfs_file_handle *h, int64_t len)
{
    fflush(h->fp);
    return ftruncate(fileno(h->fp), (off_t)len);
}

static struct retro_vfs_interface g_vfs = {
    vfs_get_path, vfs_open, vfs_close, vfs_size, vfs_tell, vfs_seek,
    vfs_read, vfs_write, vfs_flush, vfs_remove, vfs_rename, vfs_truncate,
};

uint64_t emu_rom_read_stats(uint8_t blocks[EMU_MAX_BLOCKS])
{
    if (blocks) memcpy(blocks, g_rom_blocks, EMU_MAX_BLOCKS);
    return g_rom_bytes_read;
}

void emu_rom_read_stats_reset(void)
{
    memset(g_rom_blocks, 0, sizeof g_rom_blocks);
    g_rom_bytes_read = 0;
}

/* ------------------------------------------------------------ callbacks */
static void core_log(enum retro_log_level level, const char *fmt, ...)
{
    va_list ap;
    if (level < RETRO_LOG_INFO) return;
    va_start(ap, fmt);
    fputs("[gpsp] ", stderr);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

static bool env_cb(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = g_system_dir;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_GET_VFS_INTERFACE: {
        struct retro_vfs_interface_info *vi = data;
        if (vi->required_interface_version > 2) return false;
        vi->required_interface_version = 2;
        vi->iface = &g_vfs;
        return true;
    }
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    case RETRO_ENVIRONMENT_SET_MESSAGE: {
        const struct retro_message *m = data;
        if (m && m->msg) fprintf(stderr, "[gpsp] %s\n", m->msg);
        return true;
    }
    default:
        return false;   /* 나머지 설정은 코어 기본값 */
    }
}

static void video_cb(const void *data, unsigned w, unsigned h, size_t pitch)
{
    int back;
    unsigned y;
    if (!data) { atomic_fetch_add(&g_frames, 1); return; }   /* dupe */
    if (w > 240) w = 240;
    if (h > 160) h = 160;
    back = !atomic_load(&g_front);
    for (y = 0; y < h; y++)
        memcpy(&g_frame[back][y * 240], (const uint8_t *)data + y * pitch, w * 2);
    g_fw = w; g_fh = h;
    atomic_store(&g_front, back);
    atomic_fetch_add(&g_frames, 1);
}

static size_t audio_batch_cb(const int16_t *data, size_t frames)
{
    size_t w = atomic_load_explicit(&g_ring_w, memory_order_relaxed);
    size_t r = atomic_load_explicit(&g_ring_r, memory_order_acquire);
    size_t space = AUDIO_RING_FRAMES - (w - r), i;
    size_t n = frames < space ? frames : space;     /* 꽉 차면 버린다 */
    for (i = 0; i < n; i++) {
        size_t k = ((w + i) & (AUDIO_RING_FRAMES - 1)) * 2;
        g_ring[k] = data[i * 2];
        g_ring[k + 1] = data[i * 2 + 1];
    }
    atomic_store_explicit(&g_ring_w, w + n, memory_order_release);
    return frames;
}

static void audio_cb(int16_t l, int16_t r)
{
    int16_t s[2] = {l, r};
    audio_batch_cb(s, 1);
}

static void input_poll_cb(void) {}

static int16_t input_state_cb(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port != 0 || device != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)g_buttons;
    return (g_buttons >> id) & 1;
}

/* ------------------------------------------------------------ files */
static bool write_file_atomic(const char *path, const void *data, size_t size)
{
    char tmp[1100];
    FILE *f;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    f = fopen(tmp, "wb");
    if (!f) { set_error("cannot write %s", path); return false; }
    if (fwrite(data, 1, size, f) != size) { fclose(f); unlink(tmp); set_error("write failed"); return false; }
    fflush(f);
    fsync(fileno(f));
    fclose(f);
    if (rename(tmp, path) != 0) { unlink(tmp); set_error("rename failed"); return false; }
    return true;
}

static void sram_load(void)
{
    uint8_t *mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    FILE *f;
    if (!mem || !size || size > SRAM_SIZE_MAX) return;
    f = g_sav_path[0] ? fopen(g_sav_path, "rb") : NULL;
    if (f) {
        size_t n = fread(mem, 1, size, f);     /* 64KB/128KB 모두 받는다 */
        (void)n;
        fclose(f);
    }
    memcpy(g_sram_shadow, mem, size);
}

bool emu_sram_flush(bool force)
{
    uint8_t *mem;
    size_t size;
    if (!g_loaded || !g_sav_path[0]) return false;
    mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || !size || size > SRAM_SIZE_MAX) return false;
    if (!force && !memcmp(mem, g_sram_shadow, size)) return false;
    /* 한 번도 쓰지 않은 세이브(전부 0xFF)는 파일을 만들지 않는다 */
    if (!force) {
        size_t i;
        bool blank = true;
        for (i = 0; i < size && blank; i++) blank = mem[i] == 0xFF;
        if (blank && access(g_sav_path, F_OK) != 0) { memcpy(g_sram_shadow, mem, size); return false; }
    }
    memcpy(g_sram_shadow, mem, size);
    return write_file_atomic(g_sav_path, g_sram_shadow, size);
}

const uint8_t *emu_sram(size_t *size)
{
    if (size) *size = g_loaded ? retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) : 0;
    return g_loaded ? retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) : NULL;
}

/* ------------------------------------------------------------ lifecycle */
bool emu_load(const char *rom_path, const char *system_dir, const char *sav_path)
{
    struct retro_game_info gi;
    struct retro_system_av_info av;

    if (g_loaded) emu_unload();
    g_error[0] = 0;
    snprintf(g_system_dir, sizeof g_system_dir, "%s", system_dir ? system_dir : ".");
    snprintf(g_sav_path, sizeof g_sav_path, "%s", sav_path ? sav_path : "");
    snprintf(g_rom_path, sizeof g_rom_path, "%s", rom_path);
    emu_rom_read_stats_reset();

    retro_set_environment(env_cb);
    retro_set_video_refresh(video_cb);
    retro_set_audio_sample(audio_cb);
    retro_set_audio_sample_batch(audio_batch_cb);
    retro_set_input_poll(input_poll_cb);
    retro_set_input_state(input_state_cb);
    retro_init();
    g_inited = true;

    memset(&gi, 0, sizeof gi);
    gi.path = rom_path;
    if (!retro_load_game(&gi)) {
        if (!g_error[0]) set_error("ROM 파일을 열 수 없습니다");
        retro_deinit();
        g_inited = false;
        return false;
    }
    retro_get_system_av_info(&av);
    if (av.timing.fps > 1) g_fps = av.timing.fps;
    if (av.timing.sample_rate > 1) g_rate = av.timing.sample_rate;
    g_loaded = true;
    g_buttons = 0;
    emu_audio_clear();
    memset(g_frame, 0, sizeof g_frame);
    sram_load();
    return true;
}

void emu_unload(void)
{
    if (g_loaded) {
        emu_sram_flush(false);
        retro_unload_game();
        g_loaded = false;
    }
    if (g_inited) {
        retro_deinit();
        g_inited = false;
    }
}

bool emu_loaded(void) { return g_loaded; }

void emu_run_frame(void)
{
    if (g_loaded) retro_run();
}

void emu_reset(void)
{
    if (g_loaded) retro_reset();
}

void emu_set_buttons(uint32_t mask) { g_buttons = mask; }

const uint16_t *emu_frame(unsigned *w, unsigned *h)
{
    if (w) *w = g_fw;
    if (h) *h = g_fh;
    return g_frame[atomic_load(&g_front)];
}

uint32_t emu_frame_count(void) { return atomic_load(&g_frames); }
double emu_fps(void) { return g_fps; }
double emu_sample_rate(void) { return g_rate; }

size_t emu_audio_available(void)
{
    return atomic_load_explicit(&g_ring_w, memory_order_acquire) -
           atomic_load_explicit(&g_ring_r, memory_order_relaxed);
}

size_t emu_audio_read(int16_t *dst, size_t frames)
{
    size_t r = atomic_load_explicit(&g_ring_r, memory_order_relaxed);
    size_t avail = atomic_load_explicit(&g_ring_w, memory_order_acquire) - r, i;
    size_t n = frames < avail ? frames : avail;
    for (i = 0; i < n; i++) {
        size_t k = ((r + i) & (AUDIO_RING_FRAMES - 1)) * 2;
        dst[i * 2] = g_ring[k];
        dst[i * 2 + 1] = g_ring[k + 1];
    }
    atomic_store_explicit(&g_ring_r, r + n, memory_order_release);
    return n;
}

void emu_audio_clear(void)
{
    atomic_store(&g_ring_r, atomic_load(&g_ring_w));
}

/* ------------------------------------------------------------ states */
bool emu_state_save(const char *path)
{
    size_t size;
    void *buf;
    bool ok;
    if (!g_loaded) return false;
    size = retro_serialize_size();
    buf = malloc(size);
    if (!buf) return false;
    ok = retro_serialize(buf, size) && write_file_atomic(path, buf, size);
    free(buf);
    return ok;
}

bool emu_state_load(const char *path)
{
    size_t size;
    void *buf;
    FILE *f;
    bool ok = false;
    if (!g_loaded) return false;
    size = retro_serialize_size();
    f = fopen(path, "rb");
    if (!f) { set_error("저장된 상태가 없습니다"); return false; }
    buf = malloc(size);
    if (buf && fread(buf, 1, size, f) == size)
        ok = retro_unserialize(buf, size);
    if (!ok) set_error("상태 파일이 맞지 않습니다");
    free(buf);
    fclose(f);
    emu_audio_clear();
    return ok;
}
