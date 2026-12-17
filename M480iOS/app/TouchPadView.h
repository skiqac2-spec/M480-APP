#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

/* On-screen GBA buttons: d-pad, A, B, L, R, START, SELECT. Multi-touch, slide between buttons. */
@interface TouchPadView : UIView
@property (nonatomic) CGRect screenRect;      /* where the game picture is (controls avoid it) */
@property (nonatomic) BOOL portrait;
@property (nonatomic) CGFloat opacity;        /* 0.2 .. 1 */
@property (nonatomic) BOOL haptics;
@property (nonatomic, readonly) uint32_t buttons;
@property (nonatomic, copy, nullable) void (^onChange)(uint32_t buttons);
@end

NS_ASSUME_NONNULL_END
