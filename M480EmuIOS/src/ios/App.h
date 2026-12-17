// M480 GBA (iOS) - 공용 선언
#import <UIKit/UIKit.h>

NS_ASSUME_NONNULL_BEGIN

// '파일' 앱에서 고른 롬 하나 (security-scoped bookmark 로 기억, 앱 안으로 복사하지 않음)
@interface RomEntry : NSObject
@property (nonatomic, copy) NSString *ident;
@property (nonatomic, copy) NSString *name;       // 파일 이름 (확장자 포함)
@property (nonatomic, strong) NSData *bookmark;
@property (nonatomic) long long size;
@property (nonatomic, readonly) NSString *baseName; // 세이브 파일 이름에 쓰는 이름
@end

@interface RomStore : NSObject
+ (instancetype)shared;
@property (nonatomic, readonly) NSArray<RomEntry *> *entries;
- (nullable RomEntry *)addURL:(NSURL *)url error:(NSError **)error;
- (void)removeEntry:(RomEntry *)entry;
// 접근을 시작한 URL 을 돌려준다. 다 쓰면 stopAccessingSecurityScopedResource 를 불러야 한다.
- (nullable NSURL *)openEntry:(RomEntry *)entry error:(NSError **)error;
+ (NSString *)folder:(NSString *)name;   // Documents/<name> (없으면 만든다)
@end

@interface GameViewController : UIViewController
- (instancetype)initWithEntry:(RomEntry *)entry;
@end

@interface LibraryViewController : UITableViewController
@end

@interface TouchControlsView : UIView
@property (atomic, readonly) uint32_t mask;          // EMU_* 비트
@property (nonatomic, copy, nullable) void (^onMenu)(void);
@property (nonatomic, readonly) CGRect gameRect;     // 게임 화면이 들어갈 자리
- (void)relayout;
@end

@interface AudioOut : NSObject
- (void)start;
- (void)stop;
@end

// 실행 인자 (시뮬레이터 시험용)
BOOL AppArgFlag(NSString *name);
NSString *_Nullable AppArgValue(NSString *name);

static inline NSError *AppError(NSString *msg)
{
    return [NSError errorWithDomain:@"M480GBA" code:1 userInfo:@{NSLocalizedDescriptionKey : msg}];
}

NS_ASSUME_NONNULL_END
