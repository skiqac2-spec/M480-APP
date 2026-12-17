// 게임 화면: 에뮬레이터 스레드, 화면 표시, 터치/게임패드 입력, 메뉴, 자동 저장
#import "App.h"
#import "emu_core.h"
#import <GameController/GameController.h>
#import <QuartzCore/QuartzCore.h>
#include <pthread.h>
#include <stdatomic.h>

static pthread_mutex_t g_emu_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic uint32_t g_pad_mask;
static uint32_t g_rgb_lut[65536];

@implementation GameViewController {
    RomEntry *_entry;
    NSURL *_romURL;
    UIView *_screen;
    TouchControlsView *_controls;
    UILabel *_fpsLabel;
    UIActivityIndicatorView *_spinner;
    CADisplayLink *_link;
    NSTimer *_saveTimer;
    AudioOut *_audio;
    NSThread *_thread;
    atomic_bool _stop, _paused;
    uint32_t _lastFrame;
    uint32_t _rgba[240 * 160];
    CGColorSpaceRef _cs;
    double _measuredFps, _coreMs;
    BOOL _showFps, _running, _touchHidden;
    NSMutableArray *_observers;
}

- (instancetype)initWithEntry:(RomEntry *)entry
{
    if ((self = [super initWithNibName:nil bundle:nil])) {
        _entry = entry;
        _observers = [NSMutableArray new];
        _showFps = AppArgFlag(@"-showfps") || [[NSUserDefaults standardUserDefaults] boolForKey:@"showFps"];
        static dispatch_once_t once;
        dispatch_once(&once, ^{
            for (uint32_t p = 0; p < 65536; p++) {
                uint32_t r = ((p >> 11) & 31) * 255 / 31, g = ((p >> 5) & 63) * 255 / 63, b = (p & 31) * 255 / 31;
                g_rgb_lut[p] = r | (g << 8) | (b << 16) | 0xFF000000u;   // RGBA (little endian)
            }
        });
    }
    return self;
}

- (void)dealloc
{
    if (_cs) CGColorSpaceRelease(_cs);
}

// ------------------------------------------------------------------ view
- (void)viewDidLoad
{
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor blackColor];
    _cs = CGColorSpaceCreateDeviceRGB();

    _screen = [UIView new];
    _screen.backgroundColor = [UIColor blackColor];
    _screen.layer.magnificationFilter = kCAFilterNearest;
    _screen.layer.contentsGravity = kCAGravityResize;
    [self.view addSubview:_screen];

    _controls = [[TouchControlsView alloc] initWithFrame:self.view.bounds];
    _controls.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
    __weak GameViewController *weakSelf = self;
    _controls.onMenu = ^{ [weakSelf showMenu]; };
    [self.view addSubview:_controls];

    _fpsLabel = [UILabel new];
    _fpsLabel.font = [UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightSemibold];
    _fpsLabel.textColor = [UIColor greenColor];
    _fpsLabel.backgroundColor = [UIColor colorWithWhite:0 alpha:0.5];
    _fpsLabel.hidden = !_showFps;
    [self.view addSubview:_fpsLabel];

    _spinner = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleLarge];
    _spinner.color = [UIColor whiteColor];
    [self.view addSubview:_spinner];
    [_spinner startAnimating];
}

- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    [_controls relayout];
    _screen.frame = _controls.gameRect;
    _fpsLabel.frame = CGRectMake(CGRectGetMinX(_controls.gameRect) + 4, CGRectGetMinY(_controls.gameRect) + 4, 190, 18);
    _spinner.center = CGPointMake(CGRectGetMidX(_controls.gameRect), CGRectGetMidY(_controls.gameRect));
}

- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    return AppArgFlag(@"-landscape") ? UIInterfaceOrientationMaskLandscapeRight : UIInterfaceOrientationMaskAllButUpsideDown;
}

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    if (_running || _romURL) return;
    [self loadGame];
}

// ------------------------------------------------------------------ load / close
- (NSString *)savPath
{
    return [[RomStore folder:@"Saves"] stringByAppendingPathComponent:[_entry.baseName stringByAppendingString:@".sav"]];
}

- (NSString *)statePath:(int)slot
{
    return [[RomStore folder:@"States"]
        stringByAppendingPathComponent:[NSString stringWithFormat:@"%@.st%d", _entry.baseName, slot]];
}

- (void)loadGame
{
    NSError *err = nil;
    double tOpen = CACurrentMediaTime();
    _romURL = [[RomStore shared] openEntry:_entry error:&err];
    fprintf(stderr, "[M480] open bookmark %.3fs\n", CACurrentMediaTime() - tOpen);
    if (!_romURL) {
        [self failAndClose:err.localizedDescription];
        return;
    }
    NSString *rom = _romURL.path, *bios = [RomStore folder:@"BIOS"], *sav = [self savPath];
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        double tl = CACurrentMediaTime();
        pthread_mutex_lock(&g_emu_lock);
        BOOL ok = emu_load(rom.fileSystemRepresentation, bios.fileSystemRepresentation, sav.fileSystemRepresentation);
        NSString *msg = ok ? nil : [NSString stringWithUTF8String:emu_last_error()];
        pthread_mutex_unlock(&g_emu_lock);
        fprintf(stderr, "[M480] emu_load %s in %.3fs, rom read %.1f MB\n", ok ? "ok" : "FAILED",
                CACurrentMediaTime() - tl, emu_rom_read_stats(NULL) / 1048576.0);
        dispatch_async(dispatch_get_main_queue(), ^{
            [self->_spinner stopAnimating];
            if (!ok) {
                [self->_romURL stopAccessingSecurityScopedResource];
                [self failAndClose:[NSString stringWithFormat:@"게임을 시작하지 못했습니다.\n%@", msg ?: @""]];
                return;
            }
            [self startRunning];
        });
    });
}

- (void)failAndClose:(NSString *)msg
{
    [_spinner stopAnimating];
    UIAlertController *a = [UIAlertController alertControllerWithTitle:@"열 수 없습니다" message:msg
                                                        preferredStyle:UIAlertControllerStyleAlert];
    [a addAction:[UIAlertAction actionWithTitle:@"확인" style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *x) { [self dismissViewControllerAnimated:YES completion:nil]; }]];
    [self presentViewController:a animated:YES completion:nil];
}

- (void)startRunning
{
    _running = YES;
    atomic_store(&_stop, false);
    atomic_store(&_paused, false);
    _audio = [AudioOut new];
    [_audio start];
    _thread = [[NSThread alloc] initWithTarget:self selector:@selector(emuThread) object:nil];
    _thread.qualityOfService = NSQualityOfServiceUserInteractive;
    _thread.name = @"emu";
    [_thread start];

    _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(present)];
    if (@available(iOS 15.0, *)) _link.preferredFrameRateRange = CAFrameRateRangeMake(60, 60, 60);
    [_link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];

    // SRAM 자동 저장 (바뀌었을 때만 씀)
    _saveTimer = [NSTimer scheduledTimerWithTimeInterval:2.0 repeats:YES block:^(NSTimer *t) {
        pthread_mutex_lock(&g_emu_lock);
        emu_sram_flush(false);
        pthread_mutex_unlock(&g_emu_lock);
    }];

    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    __weak GameViewController *weakSelf = self;
    [_observers addObject:[nc addObserverForName:UIApplicationWillResignActiveNotification object:nil
                                           queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *n) {
        GameViewController *me = weakSelf;
        if (!me) return;
        atomic_store(&me->_paused, true);
        pthread_mutex_lock(&g_emu_lock);
        emu_sram_flush(false);
        pthread_mutex_unlock(&g_emu_lock);
    }]];
    [_observers addObject:[nc addObserverForName:UIApplicationDidBecomeActiveNotification object:nil
                                           queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *n) {
        GameViewController *me = weakSelf;
        if (me && !me.presentedViewController) atomic_store(&me->_paused, false);
    }]];
    [_observers addObject:[nc addObserverForName:GCControllerDidConnectNotification object:nil
                                           queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *n) {
        [weakSelf setupControllers];
    }]];
    [_observers addObject:[nc addObserverForName:GCControllerDidDisconnectNotification object:nil
                                           queue:[NSOperationQueue mainQueue] usingBlock:^(NSNotification *n) {
        [weakSelf setupControllers];
    }]];
    [self setupControllers];
}

- (void)closeGame
{
    for (id o in _observers) [[NSNotificationCenter defaultCenter] removeObserver:o];
    [_observers removeAllObjects];
    [_link invalidate];
    _link = nil;
    [_saveTimer invalidate];
    _saveTimer = nil;
    atomic_store(&_stop, true);
    while (_thread && !_thread.finished) [NSThread sleepForTimeInterval:0.005];
    _thread = nil;
    [_audio stop];
    _audio = nil;
    pthread_mutex_lock(&g_emu_lock);
    emu_unload();    // SRAM 을 마지막으로 저장한다
    pthread_mutex_unlock(&g_emu_lock);
    for (GCController *c in [GCController controllers])
        c.extendedGamepad.valueChangedHandler = nil;
    atomic_store(&g_pad_mask, 0);
    [_romURL stopAccessingSecurityScopedResource];
    _running = NO;
    [self dismissViewControllerAnimated:YES completion:nil];
}

// ------------------------------------------------------------------ emulation thread
- (void)emuThread
{
    const double period = 1.0 / emu_fps();
    double next = CACurrentMediaTime(), statT0 = next, coreSum = 0;
    int frames = 0;
    BOOL bench = AppArgFlag(@"-benchmark");
    double benchT0 = next;
    int benchFrames = 0;

    while (!atomic_load(&_stop)) {
        if (atomic_load(&_paused)) {
            [NSThread sleepForTimeInterval:0.01];
            next = CACurrentMediaTime();
            continue;
        }
        emu_set_buttons(_controls.mask | atomic_load(&g_pad_mask));
        double t0 = CACurrentMediaTime();
        pthread_mutex_lock(&g_emu_lock);
        emu_run_frame();
        pthread_mutex_unlock(&g_emu_lock);
        double t1 = CACurrentMediaTime();
        coreSum += t1 - t0;
        frames++;

        if (bench && benchFrames < 1200) {   // 시험용: 처음 1200 프레임은 쉬지 않고 돌려 최고 속도를 잰다
            if (++benchFrames == 1200) {
                double dt = t1 - benchT0;
                fprintf(stderr, "[M480] benchmark: 1200 frames in %.2fs = %.0f fps (%.2f ms/frame)\n",
                        dt, 1200 / dt, dt / 1200 * 1000);
                next = t1;
            }
            continue;
        }

        if (t1 - statT0 >= 1.0) {
            _measuredFps = frames / (t1 - statT0);
            _coreMs = coreSum / frames * 1000;
            fprintf(stderr, "[M480] fps=%.1f core=%.2fms audio=%zu\n", _measuredFps, _coreMs, emu_audio_available());
            frames = 0;
            coreSum = 0;
            statT0 = t1;
        }

        next += period;
        double now = CACurrentMediaTime();
        if (next > now)
            [NSThread sleepForTimeInterval:next - now];
        else if (now - next > 0.1)
            next = now;    // 많이 밀렸으면 따라잡지 않고 새로 맞춘다
    }
}

// ------------------------------------------------------------------ display
- (void)present
{
    uint32_t fc = emu_frame_count();
    if (fc != _lastFrame) {
        _lastFrame = fc;
        unsigned w, h;
        const uint16_t *src = emu_frame(&w, &h);
        for (unsigned i = 0; i < 240 * 160; i++) _rgba[i] = g_rgb_lut[src[i]];
        // 화소를 복사해 이미지로 만든다 (_rgba 는 다음 프레임에 덮어쓰기 때문)
        CFDataRef data = CFDataCreate(NULL, (const UInt8 *)_rgba, sizeof _rgba);
        CGDataProviderRef dp = CGDataProviderCreateWithCFData(data);
        CGImageRef img = CGImageCreate(240, 160, 8, 32, 240 * 4, _cs,
                                       kCGBitmapByteOrder32Big | kCGImageAlphaNoneSkipLast, dp, NULL, NO,
                                       kCGRenderingIntentDefault);
        CGDataProviderRelease(dp);
        CFRelease(data);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        _screen.layer.contents = (__bridge_transfer id)img;
        [CATransaction commit];
    }
    if (_showFps)
        _fpsLabel.text = [NSString stringWithFormat:@" %.1f fps · 코어 %.1f ms/프레임", _measuredFps, _coreMs];
}

// ------------------------------------------------------------------ game controllers (MFi / 블루투스)
- (void)setupControllers
{
    NSArray<GCController *> *list = [GCController controllers];
    BOOL any = NO;
    for (GCController *c in list) {
        GCExtendedGamepad *gp = c.extendedGamepad;
        if (!gp) continue;
        any = YES;
        __weak GameViewController *weakSelf = self;
        gp.valueChangedHandler = ^(GCExtendedGamepad *g, GCControllerElement *el) {
            uint32_t m = 0;
            if (g.dpad.up.pressed || g.leftThumbstick.yAxis.value > 0.5) m |= EMU_UP;
            if (g.dpad.down.pressed || g.leftThumbstick.yAxis.value < -0.5) m |= EMU_DOWN;
            if (g.dpad.left.pressed || g.leftThumbstick.xAxis.value < -0.5) m |= EMU_LEFT;
            if (g.dpad.right.pressed || g.leftThumbstick.xAxis.value > 0.5) m |= EMU_RIGHT;
            // GBA 처럼 오른쪽(동쪽) 버튼 = A, 아래(남쪽) 버튼 = B
            if (g.buttonB.pressed || g.buttonY.pressed) m |= EMU_A;
            if (g.buttonA.pressed || g.buttonX.pressed) m |= EMU_B;
            if (g.leftShoulder.pressed || g.leftTrigger.pressed) m |= EMU_L;
            if (g.rightShoulder.pressed || g.rightTrigger.pressed) m |= EMU_R;
            if (g.buttonMenu.pressed) m |= EMU_START;
            if (g.buttonOptions && g.buttonOptions.pressed) m |= EMU_SELECT;
            atomic_store(&g_pad_mask, m);
            if (@available(iOS 14.0, *)) {
                if (g.buttonHome && g.buttonHome.pressed)
                    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf showMenu]; });
            }
        };
    }
#if TARGET_OS_SIMULATOR
    BOOL dim = NO;      // 시뮬레이터는 가상 패드를 늘 연결된 것으로 알려 준다
#else
    BOOL dim = any;
#endif
    // 게임패드가 연결되면 터치 버튼을 흐리게 한다 (메뉴에서 숨기기/보이기 가능)
    _touchHidden = dim;
    _controls.alpha = dim ? 0.25 : 1.0;
    if (!any) atomic_store(&g_pad_mask, 0);
}

// ------------------------------------------------------------------ menu
- (NSString *)slotTitle:(int)slot
{
    NSDictionary *a = [[NSFileManager defaultManager] attributesOfItemAtPath:[self statePath:slot] error:nil];
    if (!a) return [NSString stringWithFormat:@"슬롯 %d (비어 있음)", slot];
    NSDateFormatter *f = [NSDateFormatter new];
    f.dateFormat = @"M/d HH:mm";
    return [NSString stringWithFormat:@"슬롯 %d (%@)", slot, [f stringFromDate:a.fileModificationDate]];
}

- (void)sheet:(UIAlertController *)s
{
    s.popoverPresentationController.sourceView = self.view;
    s.popoverPresentationController.sourceRect =
        CGRectMake(CGRectGetMidX(self.view.bounds), CGRectGetMidY(self.view.bounds), 1, 1);
    [self presentViewController:s animated:YES completion:nil];
}

- (void)resume { atomic_store(&_paused, false); }

- (void)toast:(NSString *)msg
{
    UILabel *l = [UILabel new];
    l.text = [NSString stringWithFormat:@"  %@  ", msg];
    l.textColor = [UIColor whiteColor];
    l.backgroundColor = [UIColor colorWithWhite:0 alpha:0.7];
    l.font = [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    l.layer.cornerRadius = 8;
    l.clipsToBounds = YES;
    [l sizeToFit];
    l.center = CGPointMake(CGRectGetMidX(_controls.gameRect), CGRectGetMaxY(_controls.gameRect) - 24);
    [self.view addSubview:l];
    [UIView animateWithDuration:0.4 delay:1.4 options:0 animations:^{ l.alpha = 0; }
                     completion:^(BOOL f) { [l removeFromSuperview]; }];
}

- (void)showMenu
{
    if (!_running || self.presentedViewController) return;
    atomic_store(&_paused, true);
    UIAlertController *m = [UIAlertController alertControllerWithTitle:_entry.name.stringByDeletingPathExtension
                                                                message:nil
                                                         preferredStyle:UIAlertControllerStyleActionSheet];
    __weak GameViewController *ws = self;
    [m addAction:[UIAlertAction actionWithTitle:@"상태 저장" style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *a) { [ws slotMenu:YES]; }]];
    [m addAction:[UIAlertAction actionWithTitle:@"상태 불러오기" style:UIAlertActionStyleDefault
                                        handler:^(UIAlertAction *a) { [ws slotMenu:NO]; }]];
    [m addAction:[UIAlertAction actionWithTitle:@"리셋" style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        pthread_mutex_lock(&g_emu_lock);
        emu_sram_flush(false);
        emu_reset();
        pthread_mutex_unlock(&g_emu_lock);
        [ws resume];
    }]];
    [m addAction:[UIAlertAction actionWithTitle:(_controls.alpha < 0.9 ? @"터치 버튼 보이기" : @"터치 버튼 숨기기")
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        GameViewController *me = ws;
        me->_controls.alpha = me->_controls.alpha < 0.9 ? 1.0 : 0.02;
        [me resume];
    }]];
    [m addAction:[UIAlertAction actionWithTitle:(_showFps ? @"속도 표시 끄기" : @"속도 표시 켜기")
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *a) {
        GameViewController *me = ws;
        me->_showFps = !me->_showFps;
        me->_fpsLabel.hidden = !me->_showFps;
        [[NSUserDefaults standardUserDefaults] setBool:me->_showFps forKey:@"showFps"];
        [me resume];
    }]];
    [m addAction:[UIAlertAction actionWithTitle:@"게임 끝내기" style:UIAlertActionStyleDestructive
                                        handler:^(UIAlertAction *a) { [ws closeGame]; }]];
    [m addAction:[UIAlertAction actionWithTitle:@"계속하기" style:UIAlertActionStyleCancel
                                        handler:^(UIAlertAction *a) { [ws resume]; }]];
    [self sheet:m];
}

- (void)slotMenu:(BOOL)save
{
    UIAlertController *m = [UIAlertController alertControllerWithTitle:save ? @"상태 저장" : @"상태 불러오기"
                                                                message:nil
                                                         preferredStyle:UIAlertControllerStyleActionSheet];
    __weak GameViewController *ws = self;
    for (int slot = 1; slot <= 3; slot++) {
        [m addAction:[UIAlertAction actionWithTitle:[self slotTitle:slot] style:UIAlertActionStyleDefault
                                            handler:^(UIAlertAction *a) {
            GameViewController *me = ws;
            if (!me) return;
            NSString *p = [me statePath:slot];
            pthread_mutex_lock(&g_emu_lock);
            BOOL ok = save ? emu_state_save(p.fileSystemRepresentation) : emu_state_load(p.fileSystemRepresentation);
            pthread_mutex_unlock(&g_emu_lock);
            [me toast:ok ? [NSString stringWithFormat:@"슬롯 %d %@", slot, save ? @"저장함" : @"불러옴"]
                         : [NSString stringWithFormat:@"슬롯 %d: %s", slot, emu_last_error()]];
            [me resume];
        }]];
    }
    [m addAction:[UIAlertAction actionWithTitle:@"취소" style:UIAlertActionStyleCancel
                                        handler:^(UIAlertAction *a) { [ws resume]; }]];
    [self sheet:m];
}
@end
