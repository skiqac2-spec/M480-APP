// 소리 출력: 코어(65536Hz) → 기기 샘플레이트로 선형 보간 변환.
// 링버퍼 양에 따라 변환 비율을 ±0.5% 안에서 조절해 끊김과 밀림을 막는다.
#import "App.h"
#import "emu_core.h"
#import <AVFoundation/AVFoundation.h>

#define INBUF 4096

typedef struct {
    int16_t in[INBUF * 2];
    size_t len, pos;      // 프레임 단위
    double frac;
    double in_rate, out_rate;
    int primed;
} Resampler;

static Resampler g_rs;

static void rs_fill(Resampler *rs, float *L, float *R, unsigned frames)
{
    size_t target = (size_t)(rs->in_rate * 0.06);       // 60ms 쯤 쌓아 둔다
    size_t avail = emu_audio_available() + (rs->len - rs->pos);
    unsigned i;

    if (!rs->primed) {
        if (avail < target) {
            memset(L, 0, frames * sizeof(float));
            memset(R, 0, frames * sizeof(float));
            return;
        }
        rs->primed = 1;
    }
    if (avail > target * 4) {                            // 너무 밀렸으면 버린다
        int16_t junk[1024 * 2];
        size_t drop = avail - target;
        rs->pos = rs->len = 0;
        while (drop) {
            size_t n = emu_audio_read(junk, drop > 1024 ? 1024 : drop);
            if (!n) break;
            drop -= n;
        }
        avail = target;
    }
    double adj = ((double)avail - (double)target) / (double)target * 0.005;
    if (adj > 0.005) adj = 0.005;
    if (adj < -0.005) adj = -0.005;
    double step = rs->in_rate / rs->out_rate * (1.0 + adj);

    for (i = 0; i < frames; i++) {
        if (rs->pos + 1 >= rs->len) {
            size_t keep = rs->len - rs->pos;
            memmove(rs->in, rs->in + rs->pos * 2, keep * 2 * sizeof(int16_t));
            rs->len = keep;
            rs->pos = 0;
            rs->len += emu_audio_read(rs->in + rs->len * 2, INBUF - rs->len);
            if (rs->len < 2) {                           // 모자람: 조용히 하고 다시 쌓는다
                for (; i < frames; i++) L[i] = R[i] = 0;
                rs->primed = 0;
                return;
            }
        }
        const int16_t *a = rs->in + rs->pos * 2, *b = a + 2;
        float f = (float)rs->frac;
        L[i] = (a[0] + (b[0] - a[0]) * f) * (1.0f / 32768.0f);
        R[i] = (a[1] + (b[1] - a[1]) * f) * (1.0f / 32768.0f);
        rs->frac += step;
        while (rs->frac >= 1.0) { rs->frac -= 1.0; rs->pos++; }
    }
}

@implementation AudioOut {
    AVAudioEngine *_engine;
    AVAudioSourceNode *_node;
    id _obs;
}

- (void)start
{
    AVAudioSession *ses = [AVAudioSession sharedInstance];
    [ses setCategory:AVAudioSessionCategoryPlayback error:nil];
    [ses setPreferredIOBufferDuration:0.01 error:nil];
    [ses setActive:YES error:nil];

    _engine = [AVAudioEngine new];
    double rate = [_engine.outputNode outputFormatForBus:0].sampleRate;
    if (rate < 8000) rate = 48000;
    memset(&g_rs, 0, sizeof g_rs);
    g_rs.in_rate = emu_sample_rate();
    g_rs.out_rate = rate;

    AVAudioFormat *fmt = [[AVAudioFormat alloc] initStandardFormatWithSampleRate:rate channels:2];
    _node = [[AVAudioSourceNode alloc] initWithFormat:fmt
                                          renderBlock:^OSStatus(BOOL *silence, const AudioTimeStamp *ts,
                                                                AVAudioFrameCount n, AudioBufferList *abl) {
                                              float *L = abl->mBuffers[0].mData;
                                              float *R = abl->mNumberBuffers > 1 ? abl->mBuffers[1].mData : L;
                                              rs_fill(&g_rs, L, R, n);
                                              return noErr;
                                          }];
    [_engine attachNode:_node];
    [_engine connect:_node to:_engine.mainMixerNode format:fmt];
    [_engine prepare];
    [_engine startAndReturnError:nil];

    __weak AudioOut *weakSelf = self;
    _obs = [[NSNotificationCenter defaultCenter]
        addObserverForName:AVAudioSessionInterruptionNotification object:nil queue:[NSOperationQueue mainQueue]
                usingBlock:^(NSNotification *note) {
                    AudioOut *me = weakSelf;
                    if (!me) return;
                    NSUInteger type = [note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue];
                    if (type == AVAudioSessionInterruptionTypeEnded) {
                        [[AVAudioSession sharedInstance] setActive:YES error:nil];
                        [me->_engine startAndReturnError:nil];
                    }
                }];
}

- (void)stop
{
    if (_obs) [[NSNotificationCenter defaultCenter] removeObserver:_obs];
    _obs = nil;
    [_engine stop];
    _engine = nil;
    _node = nil;
}
@end
