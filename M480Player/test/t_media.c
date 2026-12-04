/* PC test of src/media.c: opens each file given, decodes all video and audio
 * through the same conversions the phone uses, checks a seek to the middle.
 * build: make -C test   (needs ../ffmpeg-host from ./build_ffmpeg.sh host) */
#include "../src/media.h"
#include <stdlib.h>
#include <string.h>

static int run(const char *path)
{
	char err[128], info[600];
	AVFormatContext *fc = media_open(path, err, sizeof err);
	int vi, ai, rot = 0, dw = 0, dh = 0, vframes = 0, conv_ok = 0, afr = 0, bad = 0;
	long asamples = 0, dur, seek_pts = -1;
	int64_t start;
	AVCodecContext *vc = NULL, *ac = NULL;
	AVPacket *pkt = av_packet_alloc();
	AVFrame *fr = av_frame_alloc();
	MediaConv mc;
	static short abuf[1 << 18];
	memset(&mc, 0, sizeof mc);
	if (!fc) { printf("%-18s OPEN FAILED: %s\n", path, err); return 1; }
	media_describe(fc, info, sizeof info);
	dur = media_duration(fc);
	vi = media_pick_stream(fc, AVMEDIA_TYPE_VIDEO);
	ai = -1;
	{
		/* pick_stream discards the others; pick audio without discarding video */
		unsigned i;
		for (i = 0; i < fc->nb_streams; i++) if (fc->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO) { ai = (int)i; fc->streams[i]->discard = AVDISCARD_DEFAULT; break; }
	}
	start = media_start(fc, vi >= 0 ? fc->streams[vi] : NULL);
	if (vi >= 0) {
		vc = media_open_decoder(fc->streams[vi], 0, err, sizeof err);
		if (!vc) { printf("%-18s video decoder: %s\n", path, err); bad = 1; }
		rot = media_rotation(fc->streams[vi]);
	}
	if (ai >= 0) {
		ac = media_open_decoder(fc->streams[ai], 0, err, sizeof err);
		if (!ac) { printf("%-18s audio decoder: %s\n", path, err); bad = 1; }
	}
	while (av_read_frame(fc, pkt) >= 0) {
		if (vc && pkt->stream_index == vi && avcodec_send_packet(vc, pkt) >= 0) {
			while (avcodec_receive_frame(vc, fr) == 0) {
				const AVFrame *y = media_to_yuv420(&mc, fr);
				vframes++;
				if (y && (y->format == AV_PIX_FMT_YUV420P || y->format == AV_PIX_FMT_YUVJ420P)) conv_ok++;
				if (!dw) media_display_size(fc->streams[vi], fr->width, fr->height, fr->sample_aspect_ratio, rot, &dw, &dh);
				av_frame_unref(fr);
			}
		} else if (ac && pkt->stream_index == ai && avcodec_send_packet(ac, pkt) >= 0) {
			while (avcodec_receive_frame(ac, fr) == 0) {
				if (fr->nb_samples <= (int)(sizeof abuf / 4)) {
					int n = media_audio_s16(fr, abuf);
					if (n > 0) { asamples += n; afr = fr->sample_rate; }
				}
				av_frame_unref(fr);
			}
		}
		av_packet_unref(pkt);
	}
	/* seek to the middle and look at the first frame */
	if (vc && dur > 2000) {
		int si = vi;
		avcodec_flush_buffers(vc);
		if (media_seek(fc, si, dur / 2, dur, start) == 0) {
			while (seek_pts < 0 && av_read_frame(fc, pkt) >= 0) {
				if (pkt->stream_index == vi && avcodec_send_packet(vc, pkt) >= 0)
					while (avcodec_receive_frame(vc, fr) == 0) {
						if (seek_pts < 0) seek_pts = media_ts_ms(fc->streams[vi], fr->best_effort_timestamp, start);
						av_frame_unref(fr);
					}
				av_packet_unref(pkt);
			}
		}
	}
	printf("%-18s %-8s dur=%5ld  video=%4d frames conv=%4d disp=%dx%d rot=%d  audio=%6ld samples @%d  seek(%ld)->%ld\n",
	       path, fc->iformat->name, dur, vframes, conv_ok, dw, dh, rot, asamples, afr, dur / 2, seek_pts);
	if (getenv("INFO")) printf("%s\n", info);
	if ((vi >= 0 && (vframes == 0 || conv_ok != vframes)) || (ai >= 0 && asamples == 0)) bad = 1;
	media_conv_free(&mc);
	avcodec_free_context(&vc);
	avcodec_free_context(&ac);
	av_frame_free(&fr);
	av_packet_free(&pkt);
	media_close(&fc);
	return bad;
}

int main(int argc, char **argv)
{
	int i, bad = 0;
	av_log_set_level(AV_LOG_ERROR);
	for (i = 1; i < argc; i++) bad += run(argv[i]);
	printf("%d file(s) with problems\n", bad);
	return bad != 0;
}
