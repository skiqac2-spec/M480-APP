/* M480Player - FFmpeg glue that does not depend on Windows (tested on the PC in test/) */
#ifndef M480_MEDIA_H
#define M480_MEDIA_H

#include <stdio.h>
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>

/* FFmpeg here is built without thread support: (de)muxer/codec open & close
   must not run in two threads at once */
void media_lock(void);
void media_unlock(void);

/* open a container file (own I/O: Unicode paths and files over 2 GB work on CE).
   path is a WCHAR* on Windows, a char* elsewhere */
AVFormatContext *media_open(const void *path, char *err, int errlen);
/* file size of an open context (bytes) */
int64_t media_file_size(AVFormatContext *fc);
void media_close(AVFormatContext **fc);

/* the stream to play of this type, or -1. Others are discarded.
   Video: cover pictures (album art) are skipped. */
int media_pick_stream(AVFormatContext *fc, enum AVMediaType t);

/* decoder for a stream: fixed-point versions preferred (no FPU).
   screen_w > 0: big pictures are decoded at 1/2, 1/4 size where the codec can (lowres)
   as long as they stay at least that wide */
AVCodecContext *media_open_decoder(AVStream *st, int screen_w, char *err, int errlen);

/* clockwise rotation needed to show the stream upright: 0, 90, 180 or 270 */
int media_rotation(AVStream *st);

/* shape to show the picture in (pixel aspect and rotation applied) */
void media_display_size(AVStream *st, int fw, int fh, AVRational frame_sar, int rot, int *dw, int *dh);

/* 0-based millisecond time of a timestamp; start = media_start(fc) */
int64_t media_start(AVFormatContext *fc, AVStream *st);
long media_ts_ms(AVStream *st, int64_t ts, int64_t start);

/* seek so that the next frames are at or before ms (keyframe); tries index, then
   timestamps, then a byte position estimate. 0 ok */
int media_seek(AVFormatContext *fc, int sidx, long ms, long dur_ms, int64_t start);

/* duration in ms (0 unknown) */
long media_duration(AVFormatContext *fc);

/* any picture format -> YUV 4:2:0 8 bit (as is when it already is) */
typedef struct {
	struct SwsContext *sws;
	AVFrame *tmp;
	int w, h, fmt, sw, sh;
} MediaConv;
const AVFrame *media_to_yuv420(MediaConv *mc, const AVFrame *in);
void media_conv_free(MediaConv *mc);

/* any sample format / channel count -> interleaved 16-bit stereo. out holds nb_samples*2.
   returns samples written (0 unknown format) */
int media_audio_s16(const AVFrame *f, short *out);

/* short readable summary: container, codecs, size (UTF-8) */
void media_describe(AVFormatContext *fc, char *out, int len);

const char *media_codec_name(enum AVCodecID id);

#endif
