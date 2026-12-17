#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

/* GBA button bits = libretro joypad ids */
enum {
    BTN_B = 1 << 0, BTN_SELECT = 1 << 2, BTN_START = 1 << 3,
    BTN_UP = 1 << 4, BTN_DOWN = 1 << 5, BTN_LEFT = 1 << 6, BTN_RIGHT = 1 << 7,
    BTN_A = 1 << 8, BTN_L = 1 << 10, BTN_R = 1 << 11,
};

/* Runs libretro gpSP (interpreter, with the M480 expanded-ROM mapper) on its own thread. */
@interface EmuCore : NSObject

+ (instancetype)shared;

@property (nonatomic, readonly) BOOL loaded;
@property (nonatomic, readonly, copy, nullable) NSString *romName;   /* file name without extension */
@property (atomic) uint32_t touchButtons;
@property (atomic) uint32_t padButtons;
@property (atomic) uint32_t debugButtons;
@property (atomic) BOOL paused;
@property (atomic, readonly) double fps;
@property (atomic, readonly) uint32_t frameSeq;

- (BOOL)loadROMAtPath:(NSString *)path displayName:(NSString *)name error:(NSString *_Nullable *_Nullable)err;
- (void)unload;
- (void)reset;
- (BOOL)saveStateToSlot:(int)slot;
- (BOOL)loadStateFromSlot:(int)slot;
- (nullable NSDate *)stateDateForSlot:(int)slot;
- (void)flushSaveRAM;
- (void)startAudio;
- (void)stopAudio;

/* Copies the latest frame (240x160, 32-bit BGRA little-endian) into dst. Returns the frame sequence. */
- (uint32_t)copyFrameTo:(uint32_t *)dst;

/* the 4 expanded-ROM bank numbers (for the info line) */
- (NSString *)bankInfo;
- (BOOL)isExpandedROM;

+ (NSString *)documentsDir;

@end

NS_ASSUME_NONNULL_END
