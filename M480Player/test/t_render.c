/* PC test of src/yuv565.c: draws the 30th frame of a file into a screen-sized
 * picture the way the phone does (fit or fill), writes a BMP.
 * usage: t_render file out.bmp screenW screenH fill */
#include "../src/media.h"
#include "../src/yuv565.h"
#include <stdlib.h>
#include <string.h>

static void put32(FILE *f, unsigned v) { fputc(v & 255, f); fputc(v >> 8 & 255, f); fputc(v >> 16 & 255, f); fputc(v >> 24, f); }

int main(int argc, char **argv)
{
	char err[128];
	AVFormatContext *fc;
	AVCodecContext *cc;
	AVPacket *pkt = av_packet_alloc();
	AVFrame *fr = av_frame_alloc();
	MediaConv mc;
	int vi, rot, SW, SH, fill, n = 0, dw, dh, vw, vh, x, y;
	unsigned short *scr;
	FILE *f;
	if (argc < 6) return 2;
	SW = atoi(argv[3]); SH = atoi(argv[4]); fill = atoi(argv[5]);
	memset(&mc, 0, sizeof mc);
	fc = media_open(argv[1], err, sizeof err);
	if (!fc) { printf("open: %s\n", err); return 1; }
	vi = media_pick_stream(fc, AVMEDIA_TYPE_VIDEO);
	cc = media_open_decoder(fc->streams[vi], 0, err, sizeof err);
	rot = media_rotation(fc->streams[vi]);
	scr = calloc((size_t)SW * SH, 2);
	while (av_read_frame(fc, pkt) >= 0) {
		if (pkt->stream_index == vi && avcodec_send_packet(cc, pkt) >= 0)
			while (avcodec_receive_frame(cc, fr) == 0) {
				if (++n == 30) {
					const AVFrame *y4 = media_to_yuv420(&mc, fr);
					media_display_size(fc->streams[vi], fr->width, fr->height, fr->sample_aspect_ratio, rot, &dw, &dh);
					/* box: largest with the picture's shape (fit) or the whole screen (fill) */
					if (fill) { vw = SW; vh = SH; }
					else { vw = SW; vh = SW * dh / dw; if (vh > SH) { vh = SH; vw = SH * dw / dh; } }
					yuv565_draw((const unsigned char *const *)y4->data, y4->linesize, y4->width, y4->height,
					            scr + (SH - vh) / 2 * SW + (SW - vw) / 2, vw, vh, SW, rot, fill, dw, dh);
					printf("frame %dx%d fmt %d rot %d display %dx%d box %dx%d\n", fr->width, fr->height, fr->format, rot, dw, dh, vw, vh);
				}
				av_frame_unref(fr);
			}
		av_packet_unref(pkt);
		if (n >= 30) break;
	}
	f = fopen(argv[2], "wb");
	fputc('B', f); fputc('M', f); put32(f, 54 + 12 + SW * SH * 2); put32(f, 0); put32(f, 54 + 12);
	put32(f, 40); put32(f, SW); put32(f, (unsigned)-SH); fputc(1, f); fputc(0, f); fputc(16, f); fputc(0, f); put32(f, 3);
	put32(f, SW * SH * 2); put32(f, 2835); put32(f, 2835); put32(f, 0); put32(f, 0);
	put32(f, 0xF800); put32(f, 0x07E0); put32(f, 0x001F);
	for (y = 0; y < SH; y++) for (x = 0; x < SW; x++) { fputc(scr[y * SW + x] & 255, f); fputc(scr[y * SW + x] >> 8, f); }
	fclose(f);
	media_close(&fc);
	return 0;
}
