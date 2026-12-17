#import <UIKit/UIKit.h>

@interface EmuViewController : UIViewController
- (void)appWillResignActive;
- (void)appDidBecomeActive;
- (void)appDidEnterBackground;
- (void)appWillEnterForeground;
@end
