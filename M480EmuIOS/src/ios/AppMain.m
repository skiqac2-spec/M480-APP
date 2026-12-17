// 앱 시작, 롬 목록 저장소
#import "App.h"
#include <unistd.h>

BOOL AppArgFlag(NSString *name)
{
    return [[NSProcessInfo processInfo].arguments containsObject:name];
}

NSString *AppArgValue(NSString *name)
{
    NSArray<NSString *> *a = [NSProcessInfo processInfo].arguments;
    NSUInteger i = [a indexOfObject:name];
    return (i != NSNotFound && i + 1 < a.count) ? a[i + 1] : nil;
}

// ------------------------------------------------------------------ RomEntry
@implementation RomEntry
- (NSString *)baseName
{
    NSString *b = self.name.stringByDeletingPathExtension;
    NSCharacterSet *bad = [NSCharacterSet characterSetWithCharactersInString:@"/\\:*?\"<>|"];
    b = [[b componentsSeparatedByCharactersInSet:bad] componentsJoinedByString:@"_"];
    return b.length ? b : @"game";
}
@end

// ------------------------------------------------------------------ RomStore
@implementation RomStore {
    NSMutableArray<RomEntry *> *_entries;
}

+ (instancetype)shared
{
    static RomStore *s;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ s = [RomStore new]; });
    return s;
}

- (instancetype)init
{
    if ((self = [super init])) {
        _entries = [NSMutableArray new];
        for (NSDictionary *d in [[NSUserDefaults standardUserDefaults] arrayForKey:@"roms"]) {
            RomEntry *e = [RomEntry new];
            e.ident = d[@"id"] ?: [NSUUID UUID].UUIDString;
            e.name = d[@"name"] ?: @"?";
            e.bookmark = d[@"bookmark"];
            e.size = [d[@"size"] longLongValue];
            if (e.bookmark) [_entries addObject:e];
        }
    }
    return self;
}

- (NSArray<RomEntry *> *)entries { return [_entries copy]; }

- (void)save
{
    NSMutableArray *a = [NSMutableArray new];
    for (RomEntry *e in _entries)
        [a addObject:@{@"id" : e.ident, @"name" : e.name, @"bookmark" : e.bookmark, @"size" : @(e.size)}];
    [[NSUserDefaults standardUserDefaults] setObject:a forKey:@"roms"];
}

- (RomEntry *)addURL:(NSURL *)url error:(NSError **)error
{
    BOOL access = [url startAccessingSecurityScopedResource];
    NSError *err = nil;
    NSData *bm = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:&err];
    NSNumber *size = nil;
    [url getResourceValue:&size forKey:NSURLFileSizeKey error:nil];
    if (access) [url stopAccessingSecurityScopedResource];
    if (!bm) {
        if (error) *error = err ?: AppError(@"파일 위치를 기억하지 못했습니다.");
        return nil;
    }
    // 같은 파일이 이미 있으면 위치만 새로 고친다
    for (RomEntry *e in _entries) {
        if ([e.name isEqualToString:url.lastPathComponent] && e.size == size.longLongValue) {
            e.bookmark = bm;
            [self save];
            return e;
        }
    }
    RomEntry *e = [RomEntry new];
    e.ident = [NSUUID UUID].UUIDString;
    e.name = url.lastPathComponent;
    e.bookmark = bm;
    e.size = size.longLongValue;
    [_entries insertObject:e atIndex:0];
    [self save];
    return e;
}

- (void)removeEntry:(RomEntry *)entry
{
    [_entries removeObject:entry];
    [self save];
}

- (NSURL *)openEntry:(RomEntry *)entry error:(NSError **)error
{
    BOOL stale = NO;
    NSError *err = nil;
    NSURL *url = [NSURL URLByResolvingBookmarkData:entry.bookmark options:0 relativeToURL:nil
                               bookmarkDataIsStale:&stale error:&err];
    if (!url) {
        if (error) *error = AppError(@"롬 파일을 찾지 못했습니다. 파일을 옮기거나 지웠다면 목록에서 지우고 다시 추가해 주세요.");
        return nil;
    }
    [url startAccessingSecurityScopedResource];
    if (stale) {
        NSData *bm = [url bookmarkDataWithOptions:0 includingResourceValuesForKeys:nil relativeToURL:nil error:nil];
        if (bm) { entry.bookmark = bm; [self save]; }
    }
    // iCloud Drive 에만 있고 아직 내려받지 않은 파일
    NSString *status = nil;
    [url getResourceValue:&status forKey:NSURLUbiquitousItemDownloadingStatusKey error:nil];
    if (status && ![status isEqualToString:NSURLUbiquitousItemDownloadingStatusCurrent]) {
        [[NSFileManager defaultManager] startDownloadingUbiquitousItemAtURL:url error:nil];
        [url stopAccessingSecurityScopedResource];
        if (error) *error = AppError(@"이 파일은 iCloud Drive 에 있고 아직 iPhone 에 내려받지 않았습니다. 내려받기를 시작했으니 잠시 뒤 다시 눌러 주세요. 315MB 롬은 '나의 iPhone' 에 두는 것을 권합니다.");
        return nil;
    }
    if (access(url.fileSystemRepresentation, R_OK) != 0) {
        [url stopAccessingSecurityScopedResource];
        if (error) *error = AppError(@"롬 파일을 읽을 권한이 없습니다. 목록에서 지우고 '+' 로 다시 추가해 주세요.");
        return nil;
    }
    return url;
}

+ (NSString *)folder:(NSString *)name
{
    NSString *docs = NSSearchPathForDirectoriesInDomains(NSDocumentDirectory, NSUserDomainMask, YES).firstObject;
    NSString *p = [docs stringByAppendingPathComponent:name];
    [[NSFileManager defaultManager] createDirectoryAtPath:p withIntermediateDirectories:YES attributes:nil error:nil];
    return p;
}
@end

// ------------------------------------------------------------------ 회전을 맨 위 화면에 맡기는 내비게이션
@interface NavController : UINavigationController
@end
@implementation NavController
- (UIInterfaceOrientationMask)supportedInterfaceOrientations
{
    return self.topViewController ? self.topViewController.supportedInterfaceOrientations
                                  : UIInterfaceOrientationMaskAllButUpsideDown;
}
@end

// ------------------------------------------------------------------ AppDelegate
@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation AppDelegate
- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)opts
{
    // 세이브·상태·BIOS 폴더를 미리 만들어 '파일' 앱에서 보이게 한다
    [RomStore folder:@"Saves"];
    [RomStore folder:@"States"];
    NSString *bios = [RomStore folder:@"BIOS"];
    NSString *readme = [bios stringByAppendingPathComponent:@"여기에 gba_bios.bin 을 넣으면 정품 BIOS 사용 (없어도 됨).txt"];
    if (![[NSFileManager defaultManager] fileExistsAtPath:readme])
        [@"정품 GBA BIOS 파일(gba_bios.bin)을 이 폴더에 넣으면 그것을 씁니다. 없으면 내장 BIOS 로 실행합니다.\n"
            writeToFile:readme atomically:YES encoding:NSUTF8StringEncoding error:nil];

    // 시뮬레이터 시험용: -addrom <경로>
    NSString *add = AppArgValue(@"-addrom");
    if (add) {
        NSError *e = nil;
        RomEntry *r = [[RomStore shared] addURL:[NSURL fileURLWithPath:add] error:&e];
        fprintf(stderr, "[M480] addrom %s -> %s (%lu roms)\n", add.UTF8String,
                r ? "ok" : e.localizedDescription.UTF8String, (unsigned long)[RomStore shared].entries.count);
        [[NSUserDefaults standardUserDefaults] synchronize];
    }

    self.window = [[UIWindow alloc] initWithFrame:[UIScreen mainScreen].bounds];
    self.window.rootViewController = [[NavController alloc] initWithRootViewController:[LibraryViewController new]];
    self.window.tintColor = [UIColor colorWithRed:0.55 green:0.35 blue:0.95 alpha:1];
    [self.window makeKeyAndVisible];
    return YES;
}
@end

int main(int argc, char *argv[])
{
    @autoreleasepool {
        return UIApplicationMain(argc, argv, nil, NSStringFromClass([AppDelegate class]));
    }
}
