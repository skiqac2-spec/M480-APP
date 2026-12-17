#import "EmuViewController.h"
#import "EmuCore.h"
#import "TouchPadView.h"
#import <GameController/GameController.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

static NSString *const kRecent = @"m480.recent";       /* [{name, bookmark}] */
static NSString *const kOpacity = @"m480.opacity";
static NSString *const kHaptics = @"m480.haptics";
static NSString *const kShowFps = @"m480.showFps";
static NSString *const kSmooth = @"m480.smooth";
static NSString *const kHidePad = @"m480.hidePad";

@interface EmuViewController () <UIDocumentPickerDelegate>
@end

@implementation EmuViewController {
    UIView *_screen;
    TouchPadView *_pad;
    UIButton *_menuButton;
    UILabel *_info, *_toast;
    UIView *_home;
    UIStackView *_recentStack;
    CADisplayLink *_link;
    uint32_t *_pixels;
    uint32_t _shownSeq;
    BOOL _menuOpen, _active;
    NSURL *_accessURL;          /* security-scoped ROM URL we are reading from */
    BOOL _forceLandscape;
    NSUInteger _controllers;
}

#pragma mark - view

- (void)viewDidLoad
{
    [super viewDidLoad];
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud registerDefaults:@{ kOpacity : @0.6, kHaptics : @YES, kShowFps : @NO, kSmooth : @NO, kHidePad : @NO }];
    _pixels = calloc(240 * 160, 4);
    _active = YES;
    self.view.backgroundColor = [UIColor colorWithRed:0.07 green:0.07 blue:0.09 alpha:1];

    _screen = [UIView new];
    _screen.backgroundColor = UIColor.blackColor;
    _screen.layer.contentsGravity = kCAGravityResize;
    [self.view addSubview:_screen];

    _pad = [[TouchPadView alloc] initWithFrame:self.view.bounds];
    _pad.opacity = [ud doubleForKey:kOpacity];
    _pad.haptics = [ud boolForKey:kHaptics];
    _pad.onChange = ^(uint32_t b) { EmuCore.shared.touchButtons = b; };
    [self.view addSubview:_pad];

    _info = [UILabel new];
    _info.font = [UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightSemibold];
    _info.textColor = [UIColor colorWithRed:0.5 green:1 blue:0.5 alpha:0.9];
    _info.shadowColor = UIColor.blackColor;
    _info.shadowOffset = CGSizeMake(1, 1);
    [self.view addSubview:_info];

    _menuButton = [UIButton buttonWithType:UIButtonTypeSystem];
    [_menuButton setTitle:@"☰" forState:UIControlStateNormal];
    _menuButton.titleLabel.font = [UIFont systemFontOfSize:22 weight:UIFontWeightBold];
    [_menuButton setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    _menuButton.backgroundColor = [UIColor colorWithWhite:0.2 alpha:0.6];
    _menuButton.layer.cornerRadius = 20;
    _menuButton.accessibilityLabel = @"메뉴";
    [_menuButton addTarget:self action:@selector(showMenu) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:_menuButton];

    _toast = [UILabel new];
    _toast.textAlignment = NSTextAlignmentCenter;
    _toast.font = [UIFont systemFontOfSize:15 weight:UIFontWeightSemibold];
    _toast.textColor = UIColor.whiteColor;
    _toast.backgroundColor = [UIColor colorWithWhite:0 alpha:0.75];
    _toast.layer.cornerRadius = 10;
    _toast.clipsToBounds = YES;
    _toast.alpha = 0;
    _toast.numberOfLines = 0;
    [self.view addSubview:_toast];

    [self buildHome];
    [self applySettings];

    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(controllersChanged) name:GCControllerDidConnectNotification object:nil];
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(controllersChanged) name:GCControllerDidDisconnectNotification object:nil];

    _link = [CADisplayLink displayLinkWithTarget:self selector:@selector(tick)];
    [_link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];

    /* test hooks used by the CI simulator run: -M480AutoLoad <path> -M480DebugButtons <mask> -M480Landscape YES */
    NSString *autoPath = [ud stringForKey:@"M480AutoLoad"];
    EmuCore.shared.debugButtons = (uint32_t)[ud integerForKey:@"M480DebugButtons"];
    _forceLandscape = [ud boolForKey:@"M480Landscape"];
    if (autoPath.length) {
        NSString *err = nil;
        if (![EmuCore.shared loadROMAtPath:autoPath displayName:autoPath.lastPathComponent error:&err]) [self showToast:err];
    } else {
        [self openMostRecent];
    }
    [self refreshHome];
}

- (void)viewDidAppear:(BOOL)animated
{
    [super viewDidAppear:animated];
    if (_forceLandscape) {
        if (@available(iOS 16.0, *)) {
            [self setNeedsUpdateOfSupportedInterfaceOrientations];
            UIWindowScene *scene = self.view.window.windowScene;
            UIWindowSceneGeometryPreferencesIOS *p =
                [[UIWindowSceneGeometryPreferencesIOS alloc] initWithInterfaceOrientations:UIInterfaceOrientationMaskLandscapeRight];
            [scene requestGeometryUpdateWithPreferences:p errorHandler:nil];
        }
    }
}

- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    if (_forceLandscape) return UIInterfaceOrientationMaskLandscapeRight;
    return UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPad ? UIInterfaceOrientationMaskAll
                                                                                 : UIInterfaceOrientationMaskAllButUpsideDown;
}
- (BOOL)prefersStatusBarHidden { return YES; }
- (BOOL)prefersHomeIndicatorAutoHidden { return YES; }
- (UIRectEdge)preferredScreenEdgesDeferringSystemGestures { return UIRectEdgeAll; }

- (void)viewDidLayoutSubviews
{
    [super viewDidLayoutSubviews];
    CGRect b = self.view.bounds;
    UIEdgeInsets s = self.view.safeAreaInsets;
    BOOL portrait = b.size.height >= b.size.width;
    CGRect scr;
    if (portrait) {
        CGFloat top = MAX(s.top, 20) + 44;
        CGFloat w = b.size.width - s.left - s.right;
        CGFloat h = floor(w * 2 / 3);
        CGFloat maxH = (b.size.height - top) * 0.45;            /* leave room for the buttons on short/wide screens */
        if (h > maxH) { h = floor(maxH); w = floor(h * 1.5); }
        scr = CGRectMake(floor((b.size.width - w) / 2), top, w, h);
        _menuButton.frame = CGRectMake(b.size.width - s.right - 52, top - 46, 40, 40);
        _info.frame = CGRectMake(s.left + 12, top - 40, b.size.width * 0.7, 28);
    } else {
        CGFloat avW = b.size.width - s.left - s.right, avH = b.size.height - MAX(s.top, 0) - MAX(s.bottom, 0);
        CGFloat h = avH, w = floor(h * 1.5);
        if (w > avW * 0.62) { w = floor(avW * 0.62); h = floor(w * 2 / 3); }
        scr = CGRectMake(s.left + floor((avW - w) / 2), MAX(s.top, 0) + floor((avH - h) / 2), w, h);
        _menuButton.frame = CGRectMake(CGRectGetMaxX(scr) - 44, CGRectGetMinY(scr) + 4, 40, 40);
        _info.frame = CGRectMake(CGRectGetMinX(scr) + 6, CGRectGetMinY(scr) + 4, w * 0.8, 20);
    }
    _screen.frame = scr;
    _pad.frame = b;
    _pad.portrait = portrait;
    _pad.screenRect = scr;
    _home.frame = scr;
    CGSize ts = CGSizeMake(MIN(320, b.size.width - 40), 60);
    _toast.frame = CGRectMake((b.size.width - ts.width) / 2, CGRectGetMaxY(scr) - ts.height - 12, ts.width, ts.height);
}

#pragma mark - home (no ROM loaded)

- (void)buildHome
{
    _home = [UIView new];
    _home.backgroundColor = [UIColor colorWithRed:0.12 green:0.13 blue:0.18 alpha:1];

    UILabel *title = [UILabel new];
    title.text = @"M480 GBA";
    title.font = [UIFont systemFontOfSize:22 weight:UIFontWeightHeavy];
    title.textColor = UIColor.whiteColor;
    UILabel *sub = [UILabel new];
    sub.text = @"확장 롬(M480 매퍼) 지원 GBA 에뮬레이터";
    sub.font = [UIFont systemFontOfSize:12];
    sub.textColor = [UIColor colorWithWhite:0.75 alpha:1];
    sub.adjustsFontSizeToFitWidth = YES;

    UIButton *open = [UIButton buttonWithType:UIButtonTypeSystem];
    [open setTitle:@"  파일 앱에서 롬 열기  " forState:UIControlStateNormal];
    open.titleLabel.font = [UIFont systemFontOfSize:16 weight:UIFontWeightBold];
    [open setTitleColor:UIColor.whiteColor forState:UIControlStateNormal];
    open.backgroundColor = [UIColor colorWithRed:0.25 green:0.45 blue:0.95 alpha:1];
    open.layer.cornerRadius = 10;
    [open.heightAnchor constraintEqualToConstant:40].active = YES;
    [open addTarget:self action:@selector(pickROM) forControlEvents:UIControlEventTouchUpInside];

    _recentStack = [UIStackView new];
    _recentStack.axis = UILayoutConstraintAxisVertical;
    _recentStack.spacing = 4;

    UIStackView *v = [[UIStackView alloc] initWithArrangedSubviews:@[ title, sub, open, _recentStack ]];
    v.axis = UILayoutConstraintAxisVertical;
    v.alignment = UIStackViewAlignmentCenter;
    v.spacing = 8;
    v.translatesAutoresizingMaskIntoConstraints = NO;
    [_home addSubview:v];
    [NSLayoutConstraint activateConstraints:@[
        [v.centerXAnchor constraintEqualToAnchor:_home.centerXAnchor],
        [v.centerYAnchor constraintEqualToAnchor:_home.centerYAnchor],
        [v.widthAnchor constraintLessThanOrEqualToAnchor:_home.widthAnchor constant:-16],
    ]];
    [self.view insertSubview:_home aboveSubview:_screen];
}

- (void)refreshHome
{
    BOOL loaded = EmuCore.shared.loaded;
    _home.hidden = loaded;
    for (UIView *v in _recentStack.arrangedSubviews) [v removeFromSuperview];
    NSArray *recent = [NSUserDefaults.standardUserDefaults arrayForKey:kRecent];
    NSUInteger i = 0;
    for (NSDictionary *e in recent) {
        if (i >= 2) break;
        UIButton *b = [UIButton buttonWithType:UIButtonTypeSystem];
        [b setTitle:[NSString stringWithFormat:@"▶ %@", e[@"name"]] forState:UIControlStateNormal];
        b.titleLabel.font = [UIFont systemFontOfSize:13 weight:UIFontWeightSemibold];
        b.titleLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
        [b setTitleColor:[UIColor colorWithRed:0.7 green:0.85 blue:1 alpha:1] forState:UIControlStateNormal];
        b.tag = (NSInteger)i++;
        [b addTarget:self action:@selector(recentTapped:) forControlEvents:UIControlEventTouchUpInside];
        [_recentStack addArrangedSubview:b];
    }
}

- (void)recentTapped:(UIButton *)b { [self openRecentAtIndex:(NSUInteger)b.tag]; }

#pragma mark - ROM files (security-scoped bookmarks, never copied)

- (void)pickROM
{
    UIDocumentPickerViewController *p;
    if (@available(iOS 14.0, *)) {
        p = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeData, UTTypeItem ] asCopy:NO];
    } else {
        p = [[UIDocumentPickerViewController alloc] initWithDocumentTypes:@[ @"public.data" ] inMode:UIDocumentPickerModeOpen];
    }
    p.delegate = self;
    p.allowsMultipleSelection = NO;
    [self presentViewController:p animated:YES completion:nil];
}

- (void)documentPicker:(UIDocumentPickerViewController *)controller didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
    NSURL *url = urls.firstObject;
    if (!url) return;
    [self openURL:url bookmarkData:nil];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)controller { [self closeMenuResume]; }

- (BOOL)openURL:(NSURL *)url bookmarkData:(NSData *)existing
{
    BOOL started = [url startAccessingSecurityScopedResource];
    NSData *bm = existing;
    if (!bm) bm = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];

    NSString *err = nil;
    BOOL ok = [EmuCore.shared loadROMAtPath:url.path displayName:url.lastPathComponent error:&err];
    if (!ok) {
        if (started) [url stopAccessingSecurityScopedResource];
        [self showToast:err ?: @"롬을 열지 못했습니다."];
        [self refreshHome];
        _menuOpen = NO;
        return NO;
    }
    if (_accessURL && ![_accessURL isEqual:url]) [_accessURL stopAccessingSecurityScopedResource];
    _accessURL = started ? url : nil;
    if (bm) [self rememberName:url.lastPathComponent bookmark:bm];
    _menuOpen = NO;
    EmuCore.shared.paused = NO;
    [self refreshHome];
    [self showToast:[NSString stringWithFormat:@"%@\n%@", url.lastPathComponent,
                     EmuCore.shared.isExpandedROM ? @"확장 롬(M480 매퍼) 사용" : @"일반 GBA 롬"]];
    return YES;
}

- (void)rememberName:(NSString *)name bookmark:(NSData *)bm
{
    NSMutableArray *r = [[NSUserDefaults.standardUserDefaults arrayForKey:kRecent] mutableCopy] ?: [NSMutableArray array];
    for (NSInteger i = (NSInteger)r.count - 1; i >= 0; i--)
        if ([r[i][@"name"] isEqual:name]) [r removeObjectAtIndex:i];
    [r insertObject:@{ @"name" : name, @"bookmark" : bm } atIndex:0];
    while (r.count > 8) [r removeLastObject];
    [NSUserDefaults.standardUserDefaults setObject:r forKey:kRecent];
}

- (void)openRecentAtIndex:(NSUInteger)i
{
    NSArray *r = [NSUserDefaults.standardUserDefaults arrayForKey:kRecent];
    if (i >= r.count) return;
    NSDictionary *e = r[i];
    BOOL stale = NO;
    NSError *error = nil;
    NSURL *url = [NSURL URLByResolvingBookmarkData:e[@"bookmark"] options:0 relativeToURL:nil bookmarkDataIsStale:&stale error:&error];
    if (!url) {
        [self showToast:@"이전에 연 롬을 찾지 못했습니다. 파일 앱에서 다시 골라 주세요."];
        return;
    }
    NSData *bm = e[@"bookmark"];
    if (stale) {
        [url startAccessingSecurityScopedResource];
        bm = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil] ?: bm;
        [url stopAccessingSecurityScopedResource];
    }
    [self openURL:url bookmarkData:bm];
}

- (void)openMostRecent
{
    if ([NSUserDefaults.standardUserDefaults arrayForKey:kRecent].count) [self openRecentAtIndex:0];
}

#pragma mark - frame + controllers (main thread, every display refresh)

- (void)tick
{
    EmuCore *core = EmuCore.shared;
    [self pollControllers];
    if (!core.loaded) return;
    uint32_t seq = core.frameSeq;
    if (seq != _shownSeq) {
        _shownSeq = [core copyFrameTo:_pixels];
        CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
        CGContextRef ctx = CGBitmapContextCreate(_pixels, 240, 160, 8, 240 * 4, cs,
                                                 kCGBitmapByteOrder32Little | kCGImageAlphaNoneSkipFirst);
        CGImageRef img = CGBitmapContextCreateImage(ctx);
        [CATransaction begin];
        [CATransaction setDisableActions:YES];
        _screen.layer.contents = (__bridge id)img;
        [CATransaction commit];
        CGImageRelease(img);
        CGContextRelease(ctx);
        CGColorSpaceRelease(cs);
    }
    if (!_info.hidden && (seq % 15) == 0) {
        NSString *banks = core.bankInfo;
        _info.text = [NSString stringWithFormat:@"%.1f fps%@%@", core.fps, banks.length ? @"  " : @"", banks];
    }
}

- (void)pollControllers
{
    uint32_t b = 0;
    for (GCController *c in GCController.controllers) {
        GCExtendedGamepad *g = c.extendedGamepad;
        if (g) {
            if (g.dpad.up.pressed || g.leftThumbstick.yAxis.value > 0.5) b |= BTN_UP;
            if (g.dpad.down.pressed || g.leftThumbstick.yAxis.value < -0.5) b |= BTN_DOWN;
            if (g.dpad.left.pressed || g.leftThumbstick.xAxis.value < -0.5) b |= BTN_LEFT;
            if (g.dpad.right.pressed || g.leftThumbstick.xAxis.value > 0.5) b |= BTN_RIGHT;
            /* Nintendo layout by position: right face button = A, bottom = B */
            if (g.buttonB.pressed || g.buttonY.pressed) b |= BTN_A;
            if (g.buttonA.pressed || g.buttonX.pressed) b |= BTN_B;
            if (g.leftShoulder.pressed || g.leftTrigger.pressed) b |= BTN_L;
            if (g.rightShoulder.pressed || g.rightTrigger.pressed) b |= BTN_R;
            if (g.buttonMenu.pressed) b |= BTN_START;
            if (g.buttonOptions && g.buttonOptions.pressed) b |= BTN_SELECT;
            continue;
        }
        GCMicroGamepad *m = c.microGamepad;
        if (m) {
            if (m.dpad.up.pressed) b |= BTN_UP;
            if (m.dpad.down.pressed) b |= BTN_DOWN;
            if (m.dpad.left.pressed) b |= BTN_LEFT;
            if (m.dpad.right.pressed) b |= BTN_RIGHT;
            if (m.buttonX.pressed) b |= BTN_A;
            if (m.buttonA.pressed) b |= BTN_B;
            if (m.buttonMenu.pressed) b |= BTN_START;
        }
    }
    if (@available(iOS 14.0, *)) {
        GCKeyboardInput *k = GCKeyboard.coalescedKeyboard.keyboardInput;
        if (k) {
            if ([k buttonForKeyCode:GCKeyCodeUpArrow].pressed) b |= BTN_UP;
            if ([k buttonForKeyCode:GCKeyCodeDownArrow].pressed) b |= BTN_DOWN;
            if ([k buttonForKeyCode:GCKeyCodeLeftArrow].pressed) b |= BTN_LEFT;
            if ([k buttonForKeyCode:GCKeyCodeRightArrow].pressed) b |= BTN_RIGHT;
            if ([k buttonForKeyCode:GCKeyCodeKeyX].pressed) b |= BTN_A;
            if ([k buttonForKeyCode:GCKeyCodeKeyZ].pressed) b |= BTN_B;
            if ([k buttonForKeyCode:GCKeyCodeKeyA].pressed) b |= BTN_L;
            if ([k buttonForKeyCode:GCKeyCodeKeyS].pressed) b |= BTN_R;
            if ([k buttonForKeyCode:GCKeyCodeReturnOrEnter].pressed) b |= BTN_START;
            if ([k buttonForKeyCode:GCKeyCodeRightShift].pressed || [k buttonForKeyCode:GCKeyCodeDeleteOrBackspace].pressed) b |= BTN_SELECT;
        }
    }
    EmuCore.shared.padButtons = b;
}

- (void)controllersChanged
{
    NSUInteger n = GCController.controllers.count;
    if (n > _controllers) [self showToast:@"게임패드가 연결되었습니다. 화면 버튼을 숨깁니다."];
    else if (n < _controllers && n == 0) [self showToast:@"게임패드 연결이 끊겼습니다."];
    _controllers = n;
    [self applySettings];
}

#pragma mark - settings

- (void)applySettings
{
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    _pad.hidden = [ud boolForKey:kHidePad] || GCController.controllers.count > 0;
    _pad.opacity = [ud doubleForKey:kOpacity];
    _pad.haptics = [ud boolForKey:kHaptics];
    _info.hidden = ![ud boolForKey:kShowFps];
    NSString *filter = [ud boolForKey:kSmooth] ? kCAFilterLinear : kCAFilterNearest;
    _screen.layer.magnificationFilter = filter;
    _screen.layer.minificationFilter = filter;
}

- (void)toggleDefault:(NSString *)key
{
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    [ud setBool:![ud boolForKey:key] forKey:key];
    [self applySettings];
}

#pragma mark - menu

- (void)closeMenuResume
{
    _menuOpen = NO;
    if (_active) EmuCore.shared.paused = NO;
}

- (UIAlertController *)sheet:(NSString *)title message:(NSString *)msg
{
    UIAlertController *a = [UIAlertController alertControllerWithTitle:title message:msg preferredStyle:UIAlertControllerStyleActionSheet];
    a.popoverPresentationController.sourceView = _menuButton;
    a.popoverPresentationController.sourceRect = _menuButton.bounds;
    return a;
}

- (void)addCancel:(UIAlertController *)a
{
    __weak typeof(self) ws = self;
    [a addAction:[UIAlertAction actionWithTitle:@"닫기" style:UIAlertActionStyleCancel handler:^(UIAlertAction *x) { [ws closeMenuResume]; }]];
}

- (void)showMenu
{
    EmuCore *core = EmuCore.shared;
    _menuOpen = YES;
    core.paused = YES;
    [core flushSaveRAM];
    __weak typeof(self) ws = self;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    UIAlertController *a = [self sheet:core.loaded ? core.romName : @"M480 GBA" message:core.loaded ? @"게임 저장(SRAM)은 자동으로 저장됩니다." : nil];
    [a addAction:[UIAlertAction actionWithTitle:@"롬 열기 (파일 앱)" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws pickROM]; }]];
    if ([ud arrayForKey:kRecent].count > (core.loaded ? 1 : 0))
        [a addAction:[UIAlertAction actionWithTitle:@"최근에 연 롬" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws showRecent]; }]];
    if (core.loaded) {
        [a addAction:[UIAlertAction actionWithTitle:@"상태 저장" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws showSlots:YES]; }]];
        [a addAction:[UIAlertAction actionWithTitle:@"상태 불러오기" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws showSlots:NO]; }]];
        [a addAction:[UIAlertAction actionWithTitle:@"다시 시작 (리셋)" style:UIAlertActionStyleDestructive handler:^(UIAlertAction *x) {
            [EmuCore.shared reset];
            [ws closeMenuResume];
        }]];
    }
    [a addAction:[UIAlertAction actionWithTitle:@"설정" style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws showSettings]; }]];
    [self addCancel:a];
    [self presentViewController:a animated:YES completion:nil];
}

- (void)showRecent
{
    __weak typeof(self) ws = self;
    UIAlertController *a = [self sheet:@"최근에 연 롬" message:nil];
    NSArray *r = [NSUserDefaults.standardUserDefaults arrayForKey:kRecent];
    [r enumerateObjectsUsingBlock:^(NSDictionary *e, NSUInteger i, BOOL *stop) {
        [a addAction:[UIAlertAction actionWithTitle:e[@"name"] style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) {
            [ws openRecentAtIndex:i];
        }]];
    }];
    [self addCancel:a];
    [self presentViewController:a animated:YES completion:nil];
}

- (void)showSlots:(BOOL)save
{
    __weak typeof(self) ws = self;
    NSDateFormatter *df = [NSDateFormatter new];
    df.dateFormat = @"M월 d일 HH:mm";
    UIAlertController *a = [self sheet:save ? @"상태 저장" : @"상태 불러오기" message:@"지금 화면 그대로를 저장하고 불러옵니다. (확장 롬 뱅크 번호도 함께 저장)"];
    for (int slot = 1; slot <= 4; slot++) {
        NSDate *d = [EmuCore.shared stateDateForSlot:slot];
        NSString *t = [NSString stringWithFormat:@"%d번 칸 — %@", slot, d ? [df stringFromDate:d] : @"비어 있음"];
        UIAlertAction *act = [UIAlertAction actionWithTitle:t style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) {
            BOOL ok = save ? [EmuCore.shared saveStateToSlot:slot] : [EmuCore.shared loadStateFromSlot:slot];
            [ws showToast:[NSString stringWithFormat:@"%d번 칸 %@", slot,
                           ok ? (save ? @"저장했습니다" : @"불러왔습니다") : (save ? @"저장 실패" : @"불러오기 실패")]];
            [ws closeMenuResume];
        }];
        act.enabled = save || d != nil;
        [a addAction:act];
    }
    [self addCancel:a];
    [self presentViewController:a animated:YES completion:nil];
}

- (void)showSettings
{
    __weak typeof(self) ws = self;
    NSUserDefaults *ud = NSUserDefaults.standardUserDefaults;
    UIAlertController *a = [self sheet:@"설정" message:nil];
    [a addAction:[UIAlertAction actionWithTitle:[ud boolForKey:kHidePad] ? @"화면 버튼 보이기" : @"화면 버튼 숨기기"
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws toggleDefault:kHidePad]; [ws closeMenuResume]; }]];
    [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"버튼 투명도 (지금 %d%%)", (int)lround([ud doubleForKey:kOpacity] * 100)]
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws showOpacity]; }]];
    [a addAction:[UIAlertAction actionWithTitle:[ud boolForKey:kHaptics] ? @"버튼 진동 끄기" : @"버튼 진동 켜기"
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws toggleDefault:kHaptics]; [ws closeMenuResume]; }]];
    [a addAction:[UIAlertAction actionWithTitle:[ud boolForKey:kShowFps] ? @"FPS·뱅크 표시 끄기" : @"FPS·뱅크 표시 켜기"
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws toggleDefault:kShowFps]; [ws closeMenuResume]; }]];
    [a addAction:[UIAlertAction actionWithTitle:[ud boolForKey:kSmooth] ? @"화면: 선명하게(도트)" : @"화면: 부드럽게"
                                          style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) { [ws toggleDefault:kSmooth]; [ws closeMenuResume]; }]];
    [self addCancel:a];
    [self presentViewController:a animated:YES completion:nil];
}

- (void)showOpacity
{
    __weak typeof(self) ws = self;
    UIAlertController *a = [self sheet:@"버튼 투명도" message:nil];
    for (NSNumber *v in @[ @0.25, @0.4, @0.6, @0.8, @1.0 ]) {
        [a addAction:[UIAlertAction actionWithTitle:[NSString stringWithFormat:@"%d%%", (int)lround(v.doubleValue * 100)]
                                              style:UIAlertActionStyleDefault handler:^(UIAlertAction *x) {
            [NSUserDefaults.standardUserDefaults setDouble:v.doubleValue forKey:kOpacity];
            [ws applySettings];
            [ws closeMenuResume];
        }]];
    }
    [self addCancel:a];
    [self presentViewController:a animated:YES completion:nil];
}

- (void)showToast:(NSString *)msg
{
    if (!msg.length) return;
    _toast.text = msg;
    CGFloat w = _toast.frame.size.width;
    CGSize fit = [_toast sizeThatFits:CGSizeMake(w - 16, 200)];
    CGRect f = _toast.frame;
    f.size.height = fit.height + 20;
    _toast.frame = f;
    [UIView animateWithDuration:0.2 animations:^{ self->_toast.alpha = 1; }];
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(hideToast) object:nil];
    [self performSelector:@selector(hideToast) withObject:nil afterDelay:2.5];
}

- (void)hideToast { [UIView animateWithDuration:0.3 animations:^{ self->_toast.alpha = 0; }]; }

#pragma mark - app lifecycle

- (void)appWillResignActive
{
    _active = NO;
    EmuCore.shared.paused = YES;
    [EmuCore.shared flushSaveRAM];
}

- (void)appDidBecomeActive
{
    _active = YES;
    if (!_menuOpen && !self.presentedViewController) EmuCore.shared.paused = NO;
}

- (void)appDidEnterBackground
{
    EmuCore.shared.paused = YES;
    [EmuCore.shared flushSaveRAM];
    [EmuCore.shared stopAudio];
}

- (void)appWillEnterForeground { [EmuCore.shared startAudio]; }

@end
