/* M480Player - FFmpeg glue that does not depend on the window code.
 * Opens any container from a file, picks streams, opens a (fixed-point) decoder,
 * converts pictures to YUV 4:2:0 and sound to 16-bit stereo. */
#include "media.h"
#include <string.h>
#include <stdlib.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
#include <stdarg.h>

#ifdef _WIN32_WCE
#define snprintf _snprintf
#define vsnprintf _vsnprintf
#endif

/* append to out (never overflows, always terminated) */
static void apf(char *out, int len, int *n, const char *fmt, ...)
{
	va_list ap;
	int r;
	if (*n >= len - 1) return;
	va_start(ap, fmt);
	r = vsnprintf(out + *n, len - *n, fmt, ap);
	va_end(ap);
	if (r < 0 || r >= len - *n) *n = len - 1;
	else *n += r;
	out[len - 1] = 0;
}

#if defined(_WIN32) || defined(_WIN32_WCE)
#include <windows.h>
static CRITICAL_SECTION g_mcs;
static volatile LONG g_mcs_state;   /* 0 none, 1 initialising, 2 ready */
void media_lock(void)
{
	if (g_mcs_state != 2) {
		if (InterlockedExchange((LONG *)&g_mcs_state, 1) == 0) {
			InitializeCriticalSection(&g_mcs);
			g_mcs_state = 2;
		} else while (g_mcs_state != 2) Sleep(1);
	}
	EnterCriticalSection(&g_mcs);
}
void media_unlock(void) { LeaveCriticalSection(&g_mcs); }
#else
void media_lock(void) {}
void media_unlock(void) {}
#endif

/* ---------------- file I/O ---------------- */
typedef struct {
#if defined(_WIN32) || defined(_WIN32_WCE)
	HANDLE h;
#else
	FILE *f;
#endif
	int64_t size, pos;
} MFile;

static int mf_read(void *o, uint8_t *buf, int n)
{
	MFile *m = (MFile *)o;
#if defined(_WIN32) || defined(_WIN32_WCE)
	DWORD got = 0;
	if (!ReadFile(m->h, buf, (DWORD)n, &got, NULL)) return AVERROR(EIO);
#else
	size_t got = fread(buf, 1, (size_t)n, m->f);
#endif
	if (got == 0) return AVERROR_EOF;
	m->pos += got;
	return (int)got;
}

static int64_t mf_seek(void *o, int64_t off, int whence)
{
	MFile *m = (MFile *)o;
	int64_t t;
	if (whence & AVSEEK_SIZE) return m->size;
	whence &= ~AVSEEK_FORCE;
	if (whence == SEEK_SET) t = off;
	else if (whence == SEEK_CUR) t = m->pos + off;
	else if (whence == SEEK_END) t = m->size + off;
	else return AVERROR(EINVAL);
	if (t < 0) return AVERROR(EINVAL);
#if defined(_WIN32) || defined(_WIN32_WCE)
	{
		LONG hi = (LONG)(t >> 32);
		DWORD lo = SetFilePointer(m->h, (LONG)(t & 0xFFFFFFFF), &hi, FILE_BEGIN);
		if (lo == 0xFFFFFFFF && GetLastError() != NO_ERROR) return AVERROR(EIO);
	}
#else
	if (fseeko(m->f, (off_t)t, SEEK_SET) != 0) return AVERROR(EIO);
#endif
	m->pos = t;
	return t;
}

static void mf_close(MFile *m)
{
	if (!m) return;
#if defined(_WIN32) || defined(_WIN32_WCE)
	if (m->h != INVALID_HANDLE_VALUE) CloseHandle(m->h);
#else
	if (m->f) fclose(m->f);
#endif
	free(m);
}

#define IOBUF 65536

AVFormatContext *media_open(const void *path, char *err, int errlen)
{
	MFile *m = (MFile *)calloc(1, sizeof(MFile));
	AVFormatContext *fc = NULL;
	AVIOContext *io = NULL;
	unsigned char *b;
	int r;
	if (err && errlen > 0) err[0] = 0;
	if (!m) return NULL;
#if defined(_WIN32) || defined(_WIN32_WCE)
	m->h = CreateFileW((const WCHAR *)path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (m->h == INVALID_HANDLE_VALUE) { if (err) _snprintf(err, errlen, "파일을 열 수 없음"); free(m); return NULL; }
	{
		DWORD hi = 0, lo = GetFileSize(m->h, &hi);
		m->size = ((int64_t)hi << 32) | lo;
	}
#else
	m->f = fopen((const char *)path, "rb");
	if (!m->f) { if (err) snprintf(err, errlen, "파일을 열 수 없음"); free(m); return NULL; }
	fseeko(m->f, 0, SEEK_END);
	m->size = ftello(m->f);
	fseeko(m->f, 0, SEEK_SET);
#endif
	b = (unsigned char *)av_malloc(IOBUF);
	if (b) io = avio_alloc_context(b, IOBUF, 0, m, mf_read, NULL, mf_seek);
	if (!io) { av_free(b); mf_close(m); return NULL; }
	fc = avformat_alloc_context();
	if (!fc) { av_freep(&io->buffer); avio_context_free(&io); mf_close(m); return NULL; }
	fc->pb = io;
	fc->flags |= AVFMT_FLAG_CUSTOM_IO | AVFMT_FLAG_GENPTS;
	fc->probesize = 2 * 1024 * 1024;
	media_lock();
	r = avformat_open_input(&fc, NULL, NULL, NULL);
	media_unlock();
	if (r < 0) {
		if (err) av_strerror(r, err, errlen);
		av_freep(&io->buffer);
		avio_context_free(&io);
		mf_close(m);
		return NULL;
	}
	/* fills in codec details for containers without a header (ts, raw h264, ...) */
	fc->max_analyze_duration = 3 * AV_TIME_BASE;
	media_lock();
	r = avformat_find_stream_info(fc, NULL);
	media_unlock();
	(void)r;
	return fc;
}

int64_t media_file_size(AVFormatContext *fc)
{
	return fc && fc->pb ? ((MFile *)fc->pb->opaque)->size : 0;
}

void media_close(AVFormatContext **fc)
{
	AVIOContext *io;
	MFile *m;
	if (!*fc) return;
	io = (*fc)->pb;
	m = io ? (MFile *)io->opaque : NULL;
	media_lock();
	avformat_close_input(fc);
	media_unlock();
	if (io) { av_freep(&io->buffer); avio_context_free(&io); }
	mf_close(m);
}

/* ---------------- streams / decoders ---------------- */
int media_pick_stream(AVFormatContext *fc, enum AVMediaType t)
{
	unsigned i;
	int idx = -1, best = -1;
	for (i = 0; i < fc->nb_streams; i++) {
		AVStream *st = fc->streams[i];
		int score;
		if (st->codecpar->codec_type != t) continue;
		if (t == AVMEDIA_TYPE_VIDEO && (st->disposition & AV_DISPOSITION_ATTACHED_PIC)) continue;
		if (!avcodec_find_decoder(st->codecpar->codec_id)) continue;
		score = (st->disposition & AV_DISPOSITION_DEFAULT) ? 2 : 1;
		if (t == AVMEDIA_TYPE_VIDEO) score += st->codecpar->width > 0;
		if (t == AVMEDIA_TYPE_AUDIO) score += st->codecpar->channels > 0;
		if (score > best) { best = score; idx = (int)i; }
	}
	if (idx < 0) {
		/* nothing decodable: still report a stream of that kind (for the message) */
		for (i = 0; i < fc->nb_streams; i++)
			if (fc->streams[i]->codecpar->codec_type == t &&
			    !(t == AVMEDIA_TYPE_VIDEO && (fc->streams[i]->disposition & AV_DISPOSITION_ATTACHED_PIC))) { idx = (int)i; break; }
	}
	for (i = 0; i < fc->nb_streams; i++)
		fc->streams[i]->discard = (int)i == idx ? AVDISCARD_DEFAULT : AVDISCARD_ALL;
	return idx;
}

AVCodecContext *media_open_decoder(AVStream *st, int screen_w, char *err, int errlen)
{
	const AVCodec *dec = NULL;
	AVCodecContext *cc;
	enum AVCodecID id = st->codecpar->codec_id;
	int r;
	if (id == AV_CODEC_ID_AAC) dec = avcodec_find_decoder_by_name("aac_fixed");
	else if (id == AV_CODEC_ID_AC3) dec = avcodec_find_decoder_by_name("ac3_fixed");
	if (!dec) dec = avcodec_find_decoder(id);
	if (!dec) {
		if (err) { snprintf(err, errlen, "지원하지 않는 코덱 (%s)", media_codec_name(id)); err[errlen - 1] = 0; }
		return NULL;
	}
	cc = avcodec_alloc_context3(dec);
	if (!cc) return NULL;
	if (avcodec_parameters_to_context(cc, st->codecpar) < 0) { avcodec_free_context(&cc); return NULL; }
	cc->thread_count = 1;
	cc->pkt_timebase = st->time_base;
	if (st->codecpar->codec_type == AVMEDIA_TYPE_VIDEO) {
		int lr = 0, w = st->codecpar->width;
		cc->flags2 |= AV_CODEC_FLAG2_FAST;
		if (screen_w > 0) while (lr < dec->max_lowres && (w >> (lr + 1)) >= screen_w) lr++;
		cc->lowres = lr;
	}
	if (st->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) cc->request_sample_fmt = AV_SAMPLE_FMT_S16;
	media_lock();
	r = avcodec_open2(cc, dec, NULL);
	media_unlock();
	if (r < 0) {
		if (err) {
			char e[64];
			av_strerror(r, e, sizeof e);
			snprintf(err, errlen, "%s 디코더를 열 수 없음 (%s)", media_codec_name(id), e);
			err[errlen - 1] = 0;
		}
		avcodec_free_context(&cc);
		return NULL;
	}
	return cc;
}

const char *media_codec_name(enum AVCodecID id)
{
	const AVCodecDescriptor *d = avcodec_descriptor_get(id);
	return d && d->name ? d->name : "?";
}

int media_rotation(AVStream *st)
{
	uint8_t *m = av_stream_get_side_data(st, AV_PKT_DATA_DISPLAYMATRIX, NULL);
	double th;
	int r;
	if (!m) {
		AVDictionaryEntry *e = av_dict_get(st->metadata, "rotate", NULL, 0);
		if (!e) return 0;
		r = atoi(e->value);
	} else {
		th = -av_display_rotation_get((const int32_t *)m);
		if (th != th) return 0;   /* NaN */
		r = (int)(th < 0 ? th - 0.5 : th + 0.5);
	}
	r %= 360;
	if (r < 0) r += 360;
	r = (r + 45) / 90 * 90 % 360;
	return r;
}

void media_display_size(AVStream *st, int fw, int fh, AVRational sar, int rot, int *dw, int *dh)
{
	int w = fw, h = fh;
	if (sar.num <= 0 || sar.den <= 0) sar = st->sample_aspect_ratio;
	if (sar.num <= 0 || sar.den <= 0) sar = st->codecpar->sample_aspect_ratio;
	if (w <= 0 || h <= 0) { *dw = 16; *dh = 9; return; }
	if (sar.num > 0 && sar.den > 0 && sar.num != sar.den) {
		/* keep the height, stretch/squeeze the width */
		w = (int)((int64_t)w * sar.num / sar.den);
		if (w < 1) w = 1;
	}
	if (rot == 90 || rot == 270) { *dw = h; *dh = w; }
	else { *dw = w; *dh = h; }
}

int64_t media_start(AVFormatContext *fc, AVStream *st)
{
	if (fc->start_time != AV_NOPTS_VALUE && fc->start_time > 0) return fc->start_time;
	if (st && st->start_time != AV_NOPTS_VALUE && st->start_time > 0)
		return av_rescale_q(st->start_time, st->time_base, AV_TIME_BASE_Q);
	return 0;
}

long media_ts_ms(AVStream *st, int64_t ts, int64_t start)
{
	if (ts == AV_NOPTS_VALUE) return -1;
	return (long)((av_rescale_q(ts, st->time_base, AV_TIME_BASE_Q) - start) / 1000);
}

long media_duration(AVFormatContext *fc)
{
	unsigned i;
	if (fc->duration > 0 && fc->duration != AV_NOPTS_VALUE) return (long)(fc->duration / 1000);
	for (i = 0; i < fc->nb_streams; i++) {
		AVStream *st = fc->streams[i];
		if (st->duration > 0 && st->duration != AV_NOPTS_VALUE)
			return (long)(av_rescale_q(st->duration, st->time_base, AV_TIME_BASE_Q) / 1000);
	}
	return 0;
}

int media_seek(AVFormatContext *fc, int sidx, long ms, long dur_ms, int64_t start)
{
	AVStream *st = fc->streams[sidx];
	int64_t t = av_rescale_q((int64_t)ms * 1000 + start, AV_TIME_BASE_Q, st->time_base);
	int r;
	if (ms <= 0) {
		/* the very beginning: plain byte 0 also works for files without an index */
		r = av_seek_frame(fc, sidx, av_rescale_q(start, AV_TIME_BASE_Q, st->time_base), AVSEEK_FLAG_BACKWARD);
		if (r < 0) { r = avio_seek(fc->pb, 0, SEEK_SET) < 0 ? -1 : 0; avformat_flush(fc); }
	} else {
		r = av_seek_frame(fc, sidx, t, AVSEEK_FLAG_BACKWARD);
		if (r < 0) r = avformat_seek_file(fc, sidx, INT64_MIN, t, t, 0);
		if (r < 0 && dur_ms > 0 && !(fc->iformat->flags & AVFMT_NO_BYTE_SEEK)) {
			/* no index and no timestamps to search: guess the byte position */
			int64_t sz = media_file_size(fc);
			if (sz > 0) r = av_seek_frame(fc, -1, (int64_t)((double)sz * ms / dur_ms), AVSEEK_FLAG_BYTE);
		}
	}
	if (fc->pb) { fc->pb->error = 0; fc->pb->eof_reached = 0; }
	return r < 0 ? -1 : 0;
}

/* ---------------- pictures ---------------- */
const AVFrame *media_to_yuv420(MediaConv *mc, const AVFrame *in)
{
	if (in->format == AV_PIX_FMT_YUV420P || in->format == AV_PIX_FMT_YUVJ420P) return in;
	if (in->width <= 0 || in->height <= 0) return NULL;
	if (!mc->tmp || mc->w != in->width || mc->h != in->height) {
		if (!mc->tmp) mc->tmp = av_frame_alloc();
		else av_frame_unref(mc->tmp);
		if (!mc->tmp) return NULL;
		mc->tmp->format = AV_PIX_FMT_YUV420P;
		mc->tmp->width = in->width;
		mc->tmp->height = in->height;
		if (av_frame_get_buffer(mc->tmp, 8) < 0) { av_frame_free(&mc->tmp); return NULL; }
		mc->w = in->width;
		mc->h = in->height;
	}
	{
		/* (re)creating a context sets up shared tables: one thread at a time */
		int fresh = !mc->sws || mc->fmt != in->format || mc->sw != in->width || mc->sh != in->height;
		if (fresh) media_lock();
		mc->sws = sws_getCachedContext(mc->sws, in->width, in->height, (enum AVPixelFormat)in->format,
		                               in->width, in->height, AV_PIX_FMT_YUV420P, SWS_POINT, NULL, NULL, NULL);
		if (fresh) { media_unlock(); mc->fmt = in->format; mc->sw = in->width; mc->sh = in->height; }
	}
	if (!mc->sws) return NULL;
	/* the previous picture may still be held by the caller */
	if (av_frame_make_writable(mc->tmp) < 0) return NULL;
	sws_scale(mc->sws, (const uint8_t * const *)in->data, in->linesize, 0, in->height, mc->tmp->data, mc->tmp->linesize);
	return mc->tmp;
}

void media_conv_free(MediaConv *mc)
{
	if (mc->sws) sws_freeContext(mc->sws);
	av_frame_free(&mc->tmp);
	memset(mc, 0, sizeof *mc);
}

/* ---------------- sound ---------------- */
static inline int clip16(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }

/* one sample of channel c as a 16-bit value */
static inline int sample_at(const AVFrame *f, int fmt, int planar, int nch, int c, int i)
{
	const uint8_t *p = planar ? f->extended_data[c] : f->extended_data[0];
	int k = planar ? i : i * nch + c;
	switch (fmt) {
	case AV_SAMPLE_FMT_U8: return ((int)p[k] - 128) << 8;
	case AV_SAMPLE_FMT_S16: return ((const int16_t *)p)[k];
	case AV_SAMPLE_FMT_S32: return ((const int32_t *)p)[k] >> 16;
	case AV_SAMPLE_FMT_S64: return (int)(((const int64_t *)p)[k] >> 48);
	case AV_SAMPLE_FMT_FLT: { float v = ((const float *)p)[k] * 32767.0f; return v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int)v; }
	case AV_SAMPLE_FMT_DBL: { double v = ((const double *)p)[k] * 32767.0; return v > 32767.0 ? 32767 : v < -32768.0 ? -32768 : (int)v; }
	}
	return 0;
}

int media_audio_s16(const AVFrame *f, short *out)
{
	int fmt = f->format, planar, nch = f->channels, ns = f->nb_samples, i;
	if (fmt < 0 || nch <= 0 || ns <= 0) return 0;
	planar = av_sample_fmt_is_planar((enum AVSampleFormat)fmt);
	fmt = av_get_packed_sample_fmt((enum AVSampleFormat)fmt);
	if (fmt == AV_SAMPLE_FMT_S16 && !planar && nch == 2) { memcpy(out, f->extended_data[0], (size_t)ns * 4); return ns; }
	if (nch == 1) {
		for (i = 0; i < ns; i++) out[2 * i] = out[2 * i + 1] = (short)sample_at(f, fmt, planar, 1, 0, i);
	} else if (nch == 2) {
		for (i = 0; i < ns; i++) {
			out[2 * i] = (short)sample_at(f, fmt, planar, 2, 0, i);
			out[2 * i + 1] = (short)sample_at(f, fmt, planar, 2, 1, i);
		}
	} else {
		/* surround -> stereo. FFmpeg order: FL FR FC LFE BL BR SL SR ... (LFE left out) */
		for (i = 0; i < ns; i++) {
			int l = sample_at(f, fmt, planar, nch, 0, i), r = sample_at(f, fmt, planar, nch, 1, i);
			int c = nch >= 3 ? sample_at(f, fmt, planar, nch, 2, i) : 0;
			int bl = nch >= 6 ? sample_at(f, fmt, planar, nch, 4, i) : 0;
			int br = nch >= 6 ? sample_at(f, fmt, planar, nch, 5, i) : 0;
			if (nch == 3 || nch == 4) { bl = nch == 4 ? sample_at(f, fmt, planar, nch, 3, i) : 0; br = bl; }
			/* L = 0.5 FL + 0.35 C + 0.35 BL  (keeps loud centre dialogue from clipping) */
			out[2 * i] = (short)clip16((l * 16 + c * 11 + bl * 11) >> 5);
			out[2 * i + 1] = (short)clip16((r * 16 + c * 11 + br * 11) >> 5);
		}
	}
	return ns;
}

/* ---------------- info ---------------- */
void media_describe(AVFormatContext *fc, char *out, int len)
{
	unsigned i;
	int n = 0;
	long d = media_duration(fc);
	int64_t sz = media_file_size(fc);
	out[0] = 0;
	apf(out, len, &n, "형식: %s\n길이: %ld:%02ld:%02ld\n크기: %ld.%ld MB\n",
	    fc->iformat ? fc->iformat->name : "?", d / 3600000, d / 60000 % 60, d / 1000 % 60,
	    (long)(sz / 1048576), (long)(sz % 1048576 * 10 / 1048576));
	for (i = 0; i < fc->nb_streams; i++) {
		AVCodecParameters *cp = fc->streams[i]->codecpar;
		int ok = avcodec_find_decoder(cp->codec_id) != NULL;
		if (cp->codec_type == AVMEDIA_TYPE_VIDEO) {
			AVRational fr = fc->streams[i]->avg_frame_rate;
			int rot = media_rotation(fc->streams[i]);
			apf(out, len, &n, "영상: %s %dx%d", media_codec_name(cp->codec_id), cp->width, cp->height);
			if (fr.num > 0 && fr.den > 0) apf(out, len, &n, " %d.%dfps", fr.num / fr.den, (int)((long long)fr.num * 10 / fr.den % 10));
			if (rot) apf(out, len, &n, " (%d도 회전)", rot);
			if (fc->streams[i]->disposition & AV_DISPOSITION_ATTACHED_PIC) apf(out, len, &n, " (표지 그림)");
		} else if (cp->codec_type == AVMEDIA_TYPE_AUDIO) {
			apf(out, len, &n, "소리: %s %dHz %dch", media_codec_name(cp->codec_id), cp->sample_rate, cp->channels);
		} else if (cp->codec_type == AVMEDIA_TYPE_SUBTITLE) {
			apf(out, len, &n, "자막: %s", media_codec_name(cp->codec_id));
			ok = 1;
		} else continue;
		apf(out, len, &n, "%s\n", ok ? "" : " - 재생 못 함");
	}
}
