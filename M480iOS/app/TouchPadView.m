#import "TouchPadView.h"
#import "EmuCore.h"

@implementation TouchPadView {
    CGPoint _dpadC; CGFloat _dpadR;
    CGPoint _aC, _bC; CGFloat _abR;
    CGRect _lR, _rR, _startR, _selectR;
    NSMutableSet<UITouch *> *_touches;
    UIImpactFeedbackGenerator *_haptic;
}

- (instancetype)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.multipleTouchEnabled = YES;
        self.opaque = NO;
        self.backgroundColor = UIColor.clearColor;
        self.contentMode = UIViewContentModeRedraw;
        _opacity = 0.6;
        _haptics = YES;
        _touches = [NSMutableSet set];
        _haptic = [[UIImpactFeedbackGenerator alloc] initWithStyle:UIImpactFeedbackStyleLight];
    }
    return self;
}

- (void)setOpacity:(CGFloat)o { _opacity = o; [self setNeedsDisplay]; }
- (void)setScreenRect:(CGRect)r { _screenRect = r; [self setNeedsLayout]; }
- (void)setPortrait:(BOOL)p { _portrait = p; [self setNeedsLayout]; }

static CGRect centered(CGPoint c, CGFloat w, CGFloat h) { return CGRectMake(c.x - w / 2, c.y - h / 2, w, h); }

- (void)layoutSubviews
{
    [super layoutSubviews];
    CGRect b = self.bounds;
    UIEdgeInsets safe = self.safeAreaInsets;
    CGFloat W = b.size.width;
    if (_portrait) {
        CGFloat top = CGRectGetMaxY(_screenRect), bottom = b.size.height - MAX(safe.bottom, 8);
        CGFloat h = bottom - top;
        CGFloat midY = top + h * 0.52;
        CGFloat s = MIN(h * 0.50, W * 0.40);
        CGFloat shoulderW = MIN(110, W * 0.28);
        _lR = CGRectMake(12, top + 14, shoulderW, 42);
        _rR = CGRectMake(W - 12 - shoulderW, top + 14, shoulderW, 42);
        _dpadR = s / 2;
        _dpadC = CGPointMake(MAX(W * 0.25, _dpadR + 16), midY);
        _abR = s * 0.21;
        _aC = CGPointMake(W - MAX(W * 0.13, _abR + 16), midY - s * 0.13);
        _bC = CGPointMake(_aC.x - s * 0.52, midY + s * 0.17);
        CGFloat py = MIN(bottom - 24, midY + s / 2 + 44);
        _selectR = centered(CGPointMake(W * 0.5 - 50, py), 84, 32);
        _startR = centered(CGPointMake(W * 0.5 + 50, py), 84, 32);
    } else {
        CGFloat x0 = safe.left + 4, x1 = CGRectGetMinX(_screenRect) - 4;
        CGFloat x2 = CGRectGetMaxX(_screenRect) + 4, x3 = W - safe.right - 4;
        CGFloat top = MAX(safe.top, 8), bottom = b.size.height - MAX(safe.bottom, 8);
        CGFloat colL = x1 - x0, colR = x3 - x2, h = bottom - top;
        CGFloat s = MIN(MIN(colL, colR) * 0.86, h * 0.46);
        _lR = CGRectMake(x0 + 6, top + 6, colL - 12, 44);
        _rR = CGRectMake(x2 + 6, top + 6, colR - 12, 44);
        _dpadR = s / 2;
        _dpadC = CGPointMake((x0 + x1) / 2, top + h * 0.56);
        _abR = s * 0.23;
        CGFloat cx = (x2 + x3) / 2, cy = top + h * 0.56;
        _aC = CGPointMake(cx + s * 0.25, cy - s * 0.14);
        _bC = CGPointMake(cx - s * 0.25, cy + s * 0.16);
        CGFloat pw = MIN(84, colL - 16);
        _selectR = centered(CGPointMake((x0 + x1) / 2, bottom - 20), pw, 32);
        _startR = centered(CGPointMake((x2 + x3) / 2, bottom - 20), MIN(84, colR - 16), 32);
    }
    [self setNeedsDisplay];
}

#pragma mark - drawing

- (void)drawLabel:(NSString *)t center:(CGPoint)c size:(CGFloat)sz alpha:(CGFloat)a
{
    NSDictionary *attr = @{ NSFontAttributeName : [UIFont systemFontOfSize:sz weight:UIFontWeightBold],
                            NSForegroundColorAttributeName : [UIColor colorWithWhite:1 alpha:a] };
    CGSize ts = [t sizeWithAttributes:attr];
    [t drawAtPoint:CGPointMake(c.x - ts.width / 2, c.y - ts.height / 2) withAttributes:attr];
}

- (void)fill:(UIBezierPath *)p pressed:(BOOL)pressed
{
    CGFloat a = _opacity;
    [[UIColor colorWithWhite:pressed ? 0.85 : 0.25 alpha:(pressed ? 0.75 : 0.45) * a] setFill];
    [[UIColor colorWithWhite:1 alpha:0.8 * a] setStroke];
    p.lineWidth = 2;
    [p fill];
    [p stroke];
}

- (void)drawRect:(CGRect)rect
{
    uint32_t b = _buttons;
    CGFloat a = _opacity;
    /* d-pad: a plus shape */
    CGFloat r = _dpadR, t = r * 0.36;
    UIBezierPath *plus = [UIBezierPath bezierPath];
    CGFloat x = _dpadC.x, y = _dpadC.y;
    [plus moveToPoint:CGPointMake(x - t, y - r)];
    [plus addLineToPoint:CGPointMake(x + t, y - r)];
    [plus addLineToPoint:CGPointMake(x + t, y - t)];
    [plus addLineToPoint:CGPointMake(x + r, y - t)];
    [plus addLineToPoint:CGPointMake(x + r, y + t)];
    [plus addLineToPoint:CGPointMake(x + t, y + t)];
    [plus addLineToPoint:CGPointMake(x + t, y + r)];
    [plus addLineToPoint:CGPointMake(x - t, y + r)];
    [plus addLineToPoint:CGPointMake(x - t, y + t)];
    [plus addLineToPoint:CGPointMake(x - r, y + t)];
    [plus addLineToPoint:CGPointMake(x - r, y - t)];
    [plus addLineToPoint:CGPointMake(x - t, y - t)];
    [plus closePath];
    [self fill:plus pressed:NO];
    UIColor *hi = [UIColor colorWithWhite:1 alpha:0.7 * a];
    [hi setFill];
    if (b & BTN_UP)    [[UIBezierPath bezierPathWithRect:CGRectMake(x - t, y - r, 2 * t, r - t)] fill];
    if (b & BTN_DOWN)  [[UIBezierPath bezierPathWithRect:CGRectMake(x - t, y + t, 2 * t, r - t)] fill];
    if (b & BTN_LEFT)  [[UIBezierPath bezierPathWithRect:CGRectMake(x - r, y - t, r - t, 2 * t)] fill];
    if (b & BTN_RIGHT) [[UIBezierPath bezierPathWithRect:CGRectMake(x + t, y - t, r - t, 2 * t)] fill];
    /* little arrows */
    [[UIColor colorWithWhite:1 alpha:0.85 * a] setFill];
    CGFloat ar = t * 0.45, d = r * 0.72;
    for (int i = 0; i < 4; i++) {
        CGFloat ang = i * M_PI_2;
        CGPoint tip = CGPointMake(x + cos(ang) * (d + ar), y + sin(ang) * (d + ar));
        CGPoint b1 = CGPointMake(x + cos(ang) * d + cos(ang + M_PI_2) * ar, y + sin(ang) * d + sin(ang + M_PI_2) * ar);
        CGPoint b2 = CGPointMake(x + cos(ang) * d - cos(ang + M_PI_2) * ar, y + sin(ang) * d - sin(ang + M_PI_2) * ar);
        UIBezierPath *tri = [UIBezierPath bezierPath];
        [tri moveToPoint:tip]; [tri addLineToPoint:b1]; [tri addLineToPoint:b2]; [tri closePath];
        [tri fill];
    }

    [self fill:[UIBezierPath bezierPathWithOvalInRect:centered(_aC, _abR * 2, _abR * 2)] pressed:(b & BTN_A) != 0];
    [self drawLabel:@"A" center:_aC size:_abR * 0.8 alpha:a];
    [self fill:[UIBezierPath bezierPathWithOvalInRect:centered(_bC, _abR * 2, _abR * 2)] pressed:(b & BTN_B) != 0];
    [self drawLabel:@"B" center:_bC size:_abR * 0.8 alpha:a];

    [self fill:[UIBezierPath bezierPathWithRoundedRect:_lR cornerRadius:12] pressed:(b & BTN_L) != 0];
    [self drawLabel:@"L" center:CGPointMake(CGRectGetMidX(_lR), CGRectGetMidY(_lR)) size:18 alpha:a];
    [self fill:[UIBezierPath bezierPathWithRoundedRect:_rR cornerRadius:12] pressed:(b & BTN_R) != 0];
    [self drawLabel:@"R" center:CGPointMake(CGRectGetMidX(_rR), CGRectGetMidY(_rR)) size:18 alpha:a];

    [self fill:[UIBezierPath bezierPathWithRoundedRect:_selectR cornerRadius:16] pressed:(b & BTN_SELECT) != 0];
    [self drawLabel:@"SELECT" center:CGPointMake(CGRectGetMidX(_selectR), CGRectGetMidY(_selectR)) size:12 alpha:a];
    [self fill:[UIBezierPath bezierPathWithRoundedRect:_startR cornerRadius:16] pressed:(b & BTN_START) != 0];
    [self drawLabel:@"START" center:CGPointMake(CGRectGetMidX(_startR), CGRectGetMidY(_startR)) size:12 alpha:a];
}

#pragma mark - touches

- (uint32_t)buttonsAt:(CGPoint)p
{
    uint32_t b = 0;
    CGFloat dx = p.x - _dpadC.x, dy = p.y - _dpadC.y, dist = hypot(dx, dy);
    if (dist < _dpadR * 1.4 && dist > _dpadR * 0.18) {
        CGFloat ang = atan2(dy, dx) * 180 / M_PI;     /* 0 = right, 90 = down */
        if (ang > -67.5 && ang < 67.5) b |= BTN_RIGHT;
        if (ang > 22.5 && ang < 157.5) b |= BTN_DOWN;
        if (ang > 112.5 || ang < -112.5) b |= BTN_LEFT;
        if (ang > -157.5 && ang < -22.5) b |= BTN_UP;
        return b;
    }
    CGFloat da = hypot(p.x - _aC.x, p.y - _aC.y), db = hypot(p.x - _bC.x, p.y - _bC.y);
    CGFloat hit = _abR * 1.35;
    if (da < hit && db < hit) {
        /* the gap between A and B presses both */
        if (fabs(da - db) < _abR * 0.5) return BTN_A | BTN_B;
        return da < db ? BTN_A : BTN_B;
    }
    if (da < hit) return BTN_A;
    if (db < hit) return BTN_B;
    if (CGRectContainsPoint(CGRectInset(_lR, -12, -12), p)) return BTN_L;
    if (CGRectContainsPoint(CGRectInset(_rR, -12, -12), p)) return BTN_R;
    if (CGRectContainsPoint(CGRectInset(_startR, -10, -10), p)) return BTN_START;
    if (CGRectContainsPoint(CGRectInset(_selectR, -10, -10), p)) return BTN_SELECT;
    return 0;
}

- (void)update
{
    uint32_t b = 0;
    for (UITouch *t in _touches) b |= [self buttonsAt:[t locationInView:self]];
    if (b == _buttons) return;
    if (_haptics && (b & ~_buttons)) [_haptic impactOccurred];
    _buttons = b;
    if (_onChange) _onChange(b);
    [self setNeedsDisplay];
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [_touches unionSet:touches];
    [_haptic prepare];
    [self update];
}
- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event { [self update]; }
- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [_touches minusSet:touches];
    [self update];
}
- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
    [_touches minusSet:touches];
    [self update];
}

- (void)setHidden:(BOOL)hidden
{
    [super setHidden:hidden];
    if (hidden) { [_touches removeAllObjects]; [self update]; }
}

@end
