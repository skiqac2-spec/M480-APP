#import "EmuCore.h"
#import <AVFoundation/AVFoundation.h>
#import <mach/mach_time.h>
#import <os/lock.h>
#import <pthread.h>
#import <stdatomic.h>
#import <sys/stat.h>
#import "libretro.h"

/* from gpSP + M480 mapper patch */
extern unsigned short xrom_bank[4];

#define GBA_W 240
#define GBA_H 160
#define RING_FRAMES 16384           /* stereo frames, power of two */

static uint32_t g_frame[GBA_W * GBA_H];
static uint32_t g_lut[65536];
static os_unfair_lock g_frameLock = OS_UNFAIR_LOCK_INIT;
static _Atomic uint32_t g_seq;

static int16_t g_ring[RING_FRAMES * 2];
static _Atomic uint32_t g_ringHead, g_ringTail;   /* head: written by emu thread, tail: by audio thread */

static char g_sysDir[1024], g_saveDir[1024];
static __weak EmuCore *g_core;

static inline uint32_t ring_fill(void)
{
    return atomic_load_explicit(&g_ringHead, memory_order_acquire) - atomic_load_explicit(&g_ringTail, memory_order_acquire);
}

#pragma mark - libretro callbacks

static void core_log(enum retro_log_level level, const char *fmt, ...)
{
    if (level < RETRO_LOG_WARN) return;
    va_list ap; va_start(ap, fmt);
    char buf[512]; vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    NSLog(@"[gpSP] %s", buf);
}

static bool core_env(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        ((struct retro_log_callback *)data)->log = core_log;
        return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *(const char **)data = g_sysDir; return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = g_saveDir; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS:
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        /* same settings as M480Emu's gba profile (host/sys/sys_gba.c) */
        struct retro_variable *v = data;
        static const char *kv[][2] = {
            { "gpsp_bios", "auto" }, { "gpsp_boot_mode", "game" }, { "gpsp_sound_rate", "32768" },
            { "gpsp_color_correction", "disabled" }, { "gpsp_frame_mixing", "disabled" },
            { "gpsp_sprlim", "disabled" }, { "gpsp_frameskip", "disabled" }, { "gpsp_rtc", "auto" },
            { "gpsp_rumble", "disabled" }, { "gpsp_serial", "auto" },
        };
        for (size_t i = 0; i < sizeof kv / sizeof kv[0]; i++)
            if (!strcmp(v->key, kv[i][0])) { v->value = kv[i][1]; return true; }
        v->value = NULL;
        return false;
    }
    default:
        return false;
    }
}

static void core_video(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (!data) return;
    if (w > GBA_W) w = GBA_W;
    if (h > GBA_H) h = GBA_H;
    os_unfair_lock_lock(&g_frameLock);
    for (unsigned y = 0; y < h; y++) {
        const uint16_t *src = (const uint16_t *)((const uint8_t *)data + y * pitch);
        uint32_t *dst = &g_frame[y * GBA_W];
        for (unsigned x = 0; x < w; x++) dst[x] = g_lut[src[x]];
    }
    os_unfair_lock_unlock(&g_frameLock);
    atomic_fetch_add(&g_seq, 1);
}

static size_t core_audio_batch(const int16_t *d, size_t frames)
{
    uint32_t head = atomic_load_explicit(&g_ringHead, memory_order_relaxed);
    uint32_t tail = atomic_load_explicit(&g_ringTail, memory_order_acquire);
    uint32_t space = RING_FRAMES - (head - tail);
    size_t n = frames < space ? frames : space;           /* drop what does not fit */
    for (size_t i = 0; i < n; i++) {
        uint32_t idx = (head + (uint32_t)i) & (RING_FRAMES - 1);
        g_ring[idx * 2] = d[i * 2];
        g_ring[idx * 2 + 1] = d[i * 2 + 1];
    }
    atomic_store_explicit(&g_ringHead, head + (uint32_t)n, memory_order_release);
    return frames;
}

static void core_audio(int16_t l, int16_t r)
{
    int16_t s[2] = { l, r };
    core_audio_batch(s, 1);
}

static void core_input_poll(void) {}

static int16_t core_input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    EmuCore *c = g_core;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || !c) return 0;
    uint32_t bits = c.touchButtons | c.padButtons | c.debugButtons;
    /* opposite directions cancel out, like a real d-pad */
    if ((bits & (BTN_LEFT | BTN_RIGHT)) == (BTN_LEFT | BTN_RIGHT)) bits &= ~(BTN_LEFT | BTN_RIGHT);
    if ((bits & (BTN_UP | BTN_DOWN)) == (BTN_UP | BTN_DOWN)) bits &= ~(BTN_UP | BTN_DOWN);
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return (int16_t)(bits & 0xFFF);
    return (bits >> id) & 1;
}

#pragma mark -

@implementation EmuCore {
    pthread_mutex_t _lock;
    NSThread *_thread;
    double _targetFps, _sampleRate;
    NSString *_savePath, *_stateBase;
    NSMutableData *_lastSRAM;
    dispatch_queue_t _io;
    BOOL _expanded;
    AVAudioEngine *_engine;
    AVAudioSourceNode *_source;
    BOOL _audioPriming;
}

+ (instancetype)shared
{
    static EmuCore *s;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ s = [EmuCore new]; });
    return s;
}

+ (NSString *)documentsDir
{
    return NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
}

- (instancetype)init
{
    if ((self = [super init])) {
        g_core = self;
        pthread_mutex_init(&_lock, NULL);
        _io = dispatch_queue_create("m480.save", DISPATCH_QUEUE_SERIAL);
        for (uint32_t i = 0; i < 65536; i++) {
            uint32_t r = (i >> 11) & 31, g = (i >> 5) & 63, b = i & 31;
            r = (r << 3) | (r >> 2); g = (g << 2) | (g >> 4); b = (b << 3) | (b >> 2);
            g_lut[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
        }
        NSString *docs = [EmuCore documentsDir];
        NSFileManager *fm = NSFileManager.defaultManager;
        for (NSString *d in @[ @"Saves", @"States", @"System" ])
            [fm createDirectoryAtPath:[docs stringByAppendingPathComponent:d] withIntermediateDirectories:YES attributes:nil error:nil];
        strlcpy(g_sysDir, [docs stringByAppendingPathComponent:@"System"].fileSystemRepresentation, sizeof g_sysDir);
        strlcpy(g_saveDir, [docs stringByAppendingPathComponent:@"Saves"].fileSystemRepresentation, sizeof g_saveDir);

        retro_set_environment(core_env);
        retro_set_video_refresh(core_video);
        retro_set_audio_sample(core_audio);
        retro_set_audio_sample_batch(core_audio_batch);
        retro_set_input_poll(core_input_poll);
        retro_set_input_state(core_input_state);
        retro_init();

        _targetFps = 59.7275; _sampleRate = 32768;
        _thread = [[NSThread alloc] initWithTarget:self selector:@selector(threadMain) object:nil];
        _thread.qualityOfService = NSQualityOfServiceUserInteractive;
        _thread.name = @"gba";
        [_thread start];

        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(audioInterrupted:)
                                                   name:AVAudioSessionInterruptionNotification object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(audioReset:)
                                                   name:AVAudioSessionMediaServicesWereResetNotification object:nil];
    }
    return self;
}

#pragma mark - loading

- (BOOL)loadROMAtPath:(NSString *)path displayName:(NSString *)name error:(NSString **)err
{
    struct stat st;
    if (stat(path.fileSystemRepresentation, &st) != 0) {
        if (err) *err = @"롬 파일을 열 수 없습니다. 파일이 '나의 iPhone'에 있는지(아이클라우드에만 있지 않은지) 확인해 주세요.";
        return NO;
    }
    if (st.st_size > 512LL * 1024 * 1024) {
        if (err) *err = @"512MB보다 큰 파일은 열 수 없습니다.";
        return NO;
    }
    /* touch the first byte so a file that is only in iCloud fails here, not mid-game */
    FILE *f = fopen(path.fileSystemRepresentation, "rb");
    if (!f || fgetc(f) == EOF) {
        if (f) fclose(f);
        if (err) *err = @"롬 파일을 읽을 수 없습니다. 파일 앱에서 파일을 '나의 iPhone'으로 옮긴 뒤 다시 골라 주세요.";
        return NO;
    }
    fclose(f);

    [self unload];

    pthread_mutex_lock(&_lock);
    struct retro_game_info gi = { path.fileSystemRepresentation, NULL, 0, NULL };
    BOOL ok = retro_load_game(&gi);
    if (ok) {
        struct retro_system_av_info av;
        retro_get_system_av_info(&av);
        if (av.timing.fps > 1) _targetFps = av.timing.fps;
        if (av.timing.sample_rate > 1000) _sampleRate = av.timing.sample_rate;
        _romName = [name stringByDeletingPathExtension];
        _expanded = st.st_size > 32LL * 1024 * 1024;
        NSString *docs = [EmuCore documentsDir];
        _savePath = [[docs stringByAppendingPathComponent:@"Saves"] stringByAppendingPathComponent:[_romName stringByAppendingPathExtension:@"srm"]];
        _stateBase = [[docs stringByAppendingPathComponent:@"States"] stringByAppendingPathComponent:_romName];
        [self loadSRAMLocked];
        _loaded = YES;
    }
    pthread_mutex_unlock(&_lock);
    if (!ok) {
        if (err) *err = @"이 파일은 GBA 롬으로 불러올 수 없습니다.";
        return NO;
    }
    atomic_store(&g_ringTail, atomic_load(&g_ringHead));
    self.paused = NO;
    [self startAudio];
    return YES;
}

- (void)unload
{
    if (!_loaded) return;
    [self flushSaveRAM];
    pthread_mutex_lock(&_lock);
    retro_unload_game();
    _loaded = NO;
    _romName = nil;
    pthread_mutex_unlock(&_lock);
    dispatch_sync(_io, ^{});
}

- (void)reset
{
    pthread_mutex_lock(&_lock);
    if (_loaded) retro_reset();
    pthread_mutex_unlock(&_lock);
}

- (BOOL)isExpandedROM { return _loaded && _expanded; }

- (NSString *)bankInfo
{
    if (!_expanded) return @"";
    return [NSString stringWithFormat:@"뱅크 %u·%u·%u·%u", xrom_bank[0], xrom_bank[1], xrom_bank[2], xrom_bank[3]];
}

#pragma mark - SRAM

- (void)loadSRAMLocked
{
    uint8_t *mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    _lastSRAM = nil;
    if (!mem || !size) return;
    NSData *d = [NSData dataWithContentsOfFile:_savePath];
    if (d.length) memcpy(mem, d.bytes, MIN(d.length, size));   /* 64KB or 128KB .srm both work */
    _lastSRAM = [NSMutableData dataWithBytes:mem length:size];
}

/* called with the lock held; writes the file in the background when the game changed SRAM */
- (void)checkSRAMLocked:(BOOL)wait
{
    uint8_t *mem = retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    size_t size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    if (!mem || !_lastSRAM || _lastSRAM.length != size) return;
    if (memcmp(mem, _lastSRAM.bytes, size) == 0) return;
    memcpy(_lastSRAM.mutableBytes, mem, size);
    NSData *copy = [NSData dataWithBytes:mem length:size];
    NSString *path = _savePath;
    dispatch_block_t write = ^{ [copy writeToFile:path atomically:YES]; };
    if (wait) dispatch_sync(_io, write); else dispatch_async(_io, write);
}

- (void)flushSaveRAM
{
    pthread_mutex_lock(&_lock);
    if (_loaded) [self checkSRAMLocked:YES];
    pthread_mutex_unlock(&_lock);
}

#pragma mark - states

- (NSString *)statePath:(int)slot { return [_stateBase stringByAppendingFormat:@".st%d", slot]; }

- (BOOL)saveStateToSlot:(int)slot
{
    if (!_loaded) return NO;
    pthread_mutex_lock(&_lock);
    size_t size = retro_serialize_size();
    NSMutableData *d = [NSMutableData dataWithLength:size];
    BOOL ok = size && retro_serialize(d.mutableBytes, size);
    NSString *path = [self statePath:slot];
    pthread_mutex_unlock(&_lock);
    return ok && [d writeToFile:path atomically:YES];
}

- (BOOL)loadStateFromSlot:(int)slot
{
    if (!_loaded) return NO;
    NSData *d = [NSData dataWithContentsOfFile:[self statePath:slot]];
    if (!d.length) return NO;
    pthread_mutex_lock(&_lock);
    BOOL ok = retro_unserialize(d.bytes, d.length);
    pthread_mutex_unlock(&_lock);
    atomic_store(&g_ringTail, atomic_load(&g_ringHead));
    return ok;
}

- (NSDate *)stateDateForSlot:(int)slot
{
    if (!_loaded) return nil;
    NSDictionary *a = [NSFileManager.defaultManager attributesOfItemAtPath:[self statePath:slot] error:nil];
    return a.fileModificationDate;
}

#pragma mark - frame

- (uint32_t)copyFrameTo:(uint32_t *)dst
{
    os_unfair_lock_lock(&g_frameLock);
    memcpy(dst, g_frame, sizeof g_frame);
    os_unfair_lock_unlock(&g_frameLock);
    return atomic_load(&g_seq);
}

- (uint32_t)frameSeq { return atomic_load(&g_seq); }

#pragma mark - emulation thread

- (void)threadMain
{
    mach_timebase_info_data_t tb;
    mach_timebase_info(&tb);
    const double ticksPerSec = 1e9 * tb.denom / tb.numer;
    uint64_t next = mach_absolute_time(), fpsStart = next;
    unsigned frames = 0, fpsFrames = 0;

    for (;;) {
        @autoreleasepool {
            if (!_loaded || self.paused) {
                usleep(10000);
                next = mach_absolute_time();
                fpsStart = next; fpsFrames = 0; _fps = 0;
                continue;
            }
            pthread_mutex_lock(&_lock);
            if (_loaded) {
                retro_run();
                if (++frames % 60 == 0) [self checkSRAMLocked:NO];   /* SRAM auto-save, ~1 s */
            }
            pthread_mutex_unlock(&_lock);

            uint64_t now = mach_absolute_time();
            fpsFrames++;
            if (now - fpsStart >= ticksPerSec) {
                _fps = fpsFrames * ticksPerSec / (double)(now - fpsStart);
                fpsStart = now; fpsFrames = 0;
            }

            /* pace to the GBA frame rate; nudge by up to 0.5% to keep ~60 ms of audio queued */
            double period = 1.0 / _targetFps;
            if (_engine.isRunning) {
                double target = _sampleRate * 0.06;
                double adj = ((double)ring_fill() - target) / target;
                if (adj > 1) adj = 1;
                if (adj < -1) adj = -1;
                period *= 1.0 + adj * 0.005;
            }
            next += (uint64_t)(period * ticksPerSec);
            if (now > next + (uint64_t)(4 * period * ticksPerSec)) next = now;     /* fell behind: don't race */
            else if (next > now) mach_wait_until(next);
        }
    }
}

#pragma mark - audio

- (void)startAudio
{
    if (!_loaded) return;
    AVAudioSession *s = AVAudioSession.sharedInstance;
    [s setCategory:AVAudioSessionCategoryPlayback withOptions:AVAudioSessionCategoryOptionMixWithOthers error:nil];
    [s setPreferredIOBufferDuration:0.01 error:nil];
    [s setActive:YES error:nil];

    if (_engine && _engine.isRunning && fabs(_source.outputFormat.sampleRate - _sampleRate) < 1) return;
    [self stopAudio];
    _engine = [AVAudioEngine new];
    AVAudioFormat *fmt = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:_sampleRate channels:2];
    _audioPriming = YES;
    __unsafe_unretained EmuCore *weakSelf = self;
    const uint32_t primeTarget = (uint32_t)(_sampleRate * 0.04);
    _source = [[AVAudioSourceNode alloc] initWithFormat:fmt renderBlock:^OSStatus(BOOL *silence, const AudioTimeStamp *ts,
                                                                                    AVAudioFrameCount n, AudioBufferList *abl) {
        float *L = abl->mBuffers[0].mData;
        float *R = abl->mNumberBuffers > 1 ? abl->mBuffers[1].mData : NULL;
        uint32_t tail = atomic_load_explicit(&g_ringTail, memory_order_relaxed);
        uint32_t avail = atomic_load_explicit(&g_ringHead, memory_order_acquire) - tail;
        EmuCore *me = weakSelf;
        if (me->_audioPriming) {
            if (avail < primeTarget) avail = 0;
            else me->_audioPriming = NO;
        }
        uint32_t i = 0;
        for (; i < n && i < avail; i++) {
            uint32_t idx = (tail + i) & (RING_FRAMES - 1);
            L[i] = g_ring[idx * 2] * (1.0f / 32768.0f);
            if (R) R[i] = g_ring[idx * 2 + 1] * (1.0f / 32768.0f);
        }
        if (i < n) me->_audioPriming = YES;      /* underrun: refill a little before playing again */
        for (; i < n; i++) { L[i] = 0; if (R) R[i] = 0; }
        atomic_store_explicit(&g_ringTail, tail + (n < avail ? n : avail), memory_order_release);
        return noErr;
    }];
    [_engine attachNode:_source];
    [_engine connect:_source to:_engine.mainMixerNode format:fmt];
    NSError *e = nil;
    if (![_engine startAndReturnError:&e]) NSLog(@"audio start failed: %@", e);
}

- (void)stopAudio
{
    if (_engine) {
        [_engine stop];
        _engine = nil;
        _source = nil;
    }
}

- (void)audioInterrupted:(NSNotification *)n
{
    NSUInteger type = [n.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
    if (type == AVAudioSessionInterruptionTypeEnded)
        dispatch_async(dispatch_get_main_queue(), ^{ [self stopAudio]; [self startAudio]; });
}

- (void)audioReset:(NSNotification *)n
{
    dispatch_async(dispatch_get_main_queue(), ^{ self->_engine = nil; [self startAudio]; });
}

@end
