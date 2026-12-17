#import <UIKit/UIKit.h>
#import "EmuViewController.h"

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@property (nonatomic, strong) EmuViewController *emu;
@end

@implementation AppDelegate

- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)opts
{
    self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
    self.emu = [EmuViewController new];
    self.window.rootViewController = self.emu;
    self.window.backgroundColor = UIColor.blackColor;
    [self.window makeKeyAndVisible];
    return YES;
}

- (void)applicationWillResignActive:(UIApplication *)app { [self.emu appWillResignActive]; }
- (void)applicationDidBecomeActive:(UIApplication *)app { [self.emu appDidBecomeActive]; }
- (void)applicationDidEnterBackground:(UIApplication *)app { [self.emu appDidEnterBackground]; }
- (void)applicationWillEnterForeground:(UIApplication *)app { [self.emu appWillEnterForeground]; }
- (void)applicationWillTerminate:(UIApplication *)app { [self.emu appDidEnterBackground]; }

@end

int main(int argc, char *argv[])
{
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([AppDelegate class]));
    }
}
