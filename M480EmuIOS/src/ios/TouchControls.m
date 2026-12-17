// 화면 터치 버튼: 방향키, A, B, L, R, START, SELECT, 메뉴. 세로/가로 배치.
#import "App.h"
#import "emu_core.h"

typedef struct {
    CGRect r;
    uint32_t mask;          // 0 = 메뉴 버튼
    __unsafe_unretained NSString *label;
    BOOL round;
} Btn;

enum { NBTN = 7 };

@implementation TouchControlsView {
    Btn _btn[NBTN];
    CGPoint _dpadC;
    CGFloat _dpadR;
    CGRect _gameRect;
    NSMapTable<UITouch *, NSNumber *> *_dpadTouches;   // 방향키에서 시작한 손가락
    uint32_t _mask;
    UIImpactFeedbackGenerator *_haptic;
}

- (instancetype)initWithFrame:(CGRect)f
{
    if ((self = [super initWithFrame:f])) {
        self.multipleTouchEnabled = YES;
        self.opaque = NO;
        self.backgroundColor = [UIColor clearColor];
        self.contentMode = UIViewContentModeRedraw;
        _dpadTouches = [NSMapTable weakToStrongObjectsMapTable];
        _haptic = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    }
    return self;
}

- (uint32_t)mask { return _mask; }
- (CGRect)gameRect { return _gameRect; }

- (void)layoutSubviews
{
    [super layoutSubviews];
    [self relayout];
}

- (void)relayout
{
    CGRect b = self.bounds;
    UIEdgeInsets s = self.safeAreaInsets;
    CGFloat W = b.size.width, H = b.size.height;
    if (W <= 0 || H <= 0) return;

    if (W > H) {   // ---------------- 가로
        CGFloat availW = W - s.left - s.right, availH = H - s.top - s.bottom;
        CGFloat gh = availH, gw = gh * 1.5;
        if (gw > availW) { gw = availW; gh = gw / 1.5; }
        _gameRect = CGRectMake(floor(s.left + (availW - gw) / 2), floor(s.top + (availH - gh) / 2), floor(gw), floor(gh));

        CGFloat side = MAX(s.left, 8), sideR = MAX(s.right, 8);
        _dpadR = MIN(H * 0.21, 78);
        _dpadC = CGPointMake(side + _dpadR + 14, H * 0.58);
        CGFloat d = MIN(H * 0.19, 70);
        CGFloat ax = W - sideR - d * 0.6 - 10, ay = H * 0.50;
        _btn[0] = (Btn){CGRectMake(ax - d / 2, ay - d / 2, d, d), EMU_A, @"A", YES};
        _btn[1] = (Btn){CGRectMake(ax - d * 1.15 - d / 2, ay + d * 0.55 - d / 2, d, d), EMU_B, @"B", YES};
        _btn[2] = (Btn){CGRectMake(side + 4, MAX(s.top, 6) + 4, 96, 40), EMU_L, @"L", NO};
        _btn[3] = (Btn){CGRectMake(W - sideR - 100, MAX(s.top, 6) + 4, 96, 40), EMU_R, @"R", NO};
        _btn[4] = (Btn){CGRectMake(side + 4, H - MAX(s.bottom, 6) - 40, 84, 32), EMU_SELECT, @"SELECT", NO};
        _btn[5] = (Btn){CGRectMake(W - sideR - 88, H - MAX(s.bottom, 6) - 40, 84, 32), EMU_START, @"START", NO};
        _btn[6] = (Btn){CGRectMake(side + 4, H * 0.5 - _dpadR - 62, 44, 34), 0, @"≡", NO};
    } else {       // ---------------- 세로
        CGFloat gw = W, gh = floor(W / 1.5);
        _gameRect = CGRectMake(0, s.top + 8, gw, gh);
        CGFloat top = CGRectGetMaxY(_gameRect), bottom = H - MAX(s.bottom, 8);
        CGFloat ch = bottom - top;
        _dpadR = MIN(MIN(W * 0.2, ch * 0.24), 84);
        CGFloat cy = top + ch * 0.52;
        _dpadC = CGPointMake(18 + _dpadR, cy);
        CGFloat d = MIN(_dpadR * 0.95, 76);
        CGFloat ax = W - 18 - d / 2;
        _btn[0] = (Btn){CGRectMake(ax - d / 2, cy - d * 0.55 - d / 2, d, d), EMU_A, @"A", YES};
        _btn[1] = (Btn){CGRectMake(ax - d * 1.2 - d / 2, cy + d * 0.25 - d / 2, d, d), EMU_B, @"B", YES};
        _btn[2] = (Btn){CGRectMake(10, top + 14, 100, 40), EMU_L, @"L", NO};
        _btn[3] = (Btn){CGRectMake(W - 110, top + 14, 100, 40), EMU_R, @"R", NO};
        _btn[4] = (Btn){CGRectMake(W / 2 - 92, bottom - 44, 84, 32), EMU_SELECT, @"SELECT", NO};
        _btn[5] = (Btn){CGRectMake(W / 2 + 8, bottom - 44, 84, 32), EMU_START, @"START", NO};
        _btn[6] = (Btn){CGRectMake(W / 2 - 24, top + 17, 48, 34), 0, @"≡", NO};
    }
    [self setNeedsDisplay];
}

// ------------------------------------------------------------------ drawing
- (void)drawRect:(CGRect)rect
{
    UIColor *line = [UIColor colorWithWhite:1 alpha:0.45];
    UIColor *fillUp = [UIColor colorWithWhite:1 alpha:0.12];
    UIColor *fillDown = [UIColor colorWithWhite:1 alpha:0.42];
    NSDictionary *font = @{
        NSFontAttributeName : [UIFont systemFontOfSize:15 weight:UIFontWeightBold],
        NSForegroundColorAttributeName : [UIColor colorWithWhite:1 alpha:0.8]
    };

    // 방향키: 십자 모양
    CGFloat r = _dpadR, w = r * 0.62;
    UIBezierPath *cross = [UIBezierPath bezierPath];
    CGFloat x = _dpadC.x, y = _dpadC.y, h = w / 2;
    [cross moveToPoint:CGPointMake(x - h, y - r)];
    [cross addLineToPoint:CGPointMake(x + h, y - r)];
    [cross addLineToPoint:CGPointMake(x + h, y - h)];
    [cross addLineToPoint:CGPointMake(x + r, y - h)];
    [cross addLineToPoint:CGPointMake(x + r, y + h)];
    [cross addLineToPoint:CGPointMake(x + h, y + h)];
    [cross addLineToPoint:CGPointMake(x + h, y + r)];
    [cross addLineToPoint:CGPointMake(x - h, y + r)];
    [cross addLineToPoint:CGPointMake(x - h, y + h)];
    [cross addLineToPoint:CGPointMake(x - r, y + h)];
    [cross addLineToPoint:CGPointMake(x - r, y - h)];
    [cross addLineToPoint:CGPointMake(x - h, y - h)];
    [cross closePath];
    [fillUp setFill];
    [cross fill];
    cross.lineWidth = 2;
    [line setStroke];
    [cross stroke];
    [fillDown setFill];
    if (_mask & EMU_UP) UIRectFill(CGRectMake(x - h, y - r, w, r - h));
    if (_mask & EMU_DOWN) UIRectFill(CGRectMake(x - h, y + h, w, r - h));
    if (_mask & EMU_LEFT) UIRectFill(CGRectMake(x - r, y - h, r - h, w));
    if (_mask & EMU_RIGHT) UIRectFill(CGRectMake(x + h, y - h, r - h, w));

    for (int i = 0; i < NBTN; i++) {
        Btn *bt = &_btn[i];
        UIBezierPath *p = bt->round ? [UIBezierPath bezierPathWithOvalInRect:bt->r]
                                    : [UIBezierPath bezierPathWithRoundedRect:bt->r cornerRadius:bt->r.size.height / 2];
        [(bt->mask && (_mask & bt->mask)) ? fillDown : fillUp setFill];
        [p fill];
        p.lineWidth = 2;
        [line setStroke];
        [p stroke];
        NSDictionary *f = font;
        if (bt->label.length > 2)
            f = @{NSFontAttributeName : [UIFont systemFontOfSize:12 weight:UIFontWeightBold],
                  NSForegroundColorAttributeName : font[NSForegroundColorAttributeName]};
        CGSize ts = [bt->label sizeWithAttributes:f];
        [bt->label drawAtPoint:CGPointMake(CGRectGetMidX(bt->r) - ts.width / 2, CGRectGetMidY(bt->r) - ts.height / 2)
                withAttributes:f];
    }
}

// ------------------------------------------------------------------ touches
static uint32_t dpad_dir(CGPoint p, CGPoint c, CGFloat r)
{
    CGFloat dx = p.x - c.x, dy = p.y - c.y;
    if (dx * dx + dy * dy < (r * 0.18) * (r * 0.18)) return 0;   // 가운데는 중립
    double a = atan2(-dy, dx) * 180 / M_PI;                       // 0 = 오른쪽, 90 = 위
    if (a < 0) a += 360;
    int sector = (int)((a + 22.5) / 45) % 8;                       // 8방향
    static const uint32_t dirs[8] = {
        EMU_RIGHT, EMU_RIGHT | EMU_UP, EMU_UP, EMU_UP | EMU_LEFT,
        EMU_LEFT, EMU_LEFT | EMU_DOWN, EMU_DOWN, EMU_DOWN | EMU_RIGHT};
    return dirs[sector];
}

- (void)update:(UIEvent *)event began:(NSSet<UITouch *> *)began
{
    uint32_t m = 0;
    for (UITouch *t in began) {
        CGPoint p = [t locationInView:self];
        CGFloat dx = p.x - _dpadC.x, dy = p.y - _dpadC.y;
        if (dx * dx + dy * dy <= (_dpadR * 1.3) * (_dpadR * 1.3))
            [_dpadTouches setObject:@YES forKey:t];
        else if (CGRectContainsPoint(CGRectInset(_btn[6].r, -6, -6), p) && self.onMenu)
            dispatch_async(dispatch_get_main_queue(), self.onMenu);
    }
    for (UITouch *t in event.allTouches) {
        if (t.view != self) continue;
        if (t.phase == UITouchPhaseEnded || t.phase == UITouchPhaseCancelled) continue;
        CGPoint p = [t locationInView:self];
        if ([_dpadTouches objectForKey:t]) {
            m |= dpad_dir(p, _dpadC, _dpadR);
            continue;
        }
        for (int i = 0; i < NBTN; i++) {
            if (!_btn[i].mask) continue;
            CGRect hit = CGRectInset(_btn[i].r, _btn[i].round ? -10 : -8, _btn[i].round ? -10 : -8);
            if (CGRectContainsPoint(hit, p)) m |= _btn[i].mask;
        }
    }
    for (UITouch *t in event.allTouches)
        if (t.phase == UITouchPhaseEnded || t.phase == UITouchPhaseCancelled)
            [_dpadTouches removeObjectForKey:t];
    if (m != _mask) {
        if (m & ~_mask) [_haptic impactOccurred];
        _mask = m;
        [self setNeedsDisplay];
    }
}

- (void)touchesBegan:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self update:e began:t]; }
- (void)touchesMoved:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self update:e began:nil]; }
- (void)touchesEnded:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e { [self update:e began:nil]; }
- (void)touchesCancelled:(NSSet<UITouch *> *)t withEvent:(UIEvent *)e
{
    [_dpadTouches removeAllObjects];
    _mask = 0;
    [self setNeedsDisplay];
}
@end
