/* dec.c - AAC 디코더 (FFmpeg aac_fixed) */
#include <stdlib.h>
#include <string.h>
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include "dec.h"

struct Dec {
    AVCodecContext *cc;
    AVPacket *pkt;
    AVFrame *fr;
    short *pcm;
    int pcmCap;
    int errors;
};

static int open_codec(Dec *d)
{
    const AVCodec *c = avcodec_find_decoder_by_name("aac_fixed");
    if (!c) c = avcodec_find_decoder(AV_CODEC_ID_AAC);
    if (!c) return 0;
    d->cc = avcodec_alloc_context3(c);
    if (!d->cc) return 0;
    if (avcodec_open2(d->cc, c, NULL) < 0) { avcodec_free_context(&d->cc); return 0; }
    return 1;
}

Dec *dec_new(void)
{
    Dec *d = (Dec *)calloc(1, sizeof(Dec));
    if (!d) return NULL;
    av_log_set_level(AV_LOG_QUIET);
    d->pkt = av_packet_alloc();
    d->fr = av_frame_alloc();
    if (!d->pkt || !d->fr || !open_codec(d)) { dec_free(d); return NULL; }
    return d;
}

void dec_free(Dec *d)
{
    if (!d) return;
    if (d->cc) avcodec_free_context(&d->cc);
    if (d->pkt) av_packet_free(&d->pkt);
    if (d->fr) av_frame_free(&d->fr);
    free(d->pcm);
    free(d);
}

void dec_flush(Dec *d)
{
    /* 채널 수/샘플레이트가 바뀔 수 있으므로 새로 열기 */
    if (d->cc) avcodec_free_context(&d->cc);
    open_codec(d);
}

int dec_frame(Dec *d, const unsigned char *f, int n, const short **out, int *rate, int *ch)
{
    AVFrame *fr = d->fr;
    int r, ns, nc, i, k;
    if (!d->cc) return -1;
    av_packet_unref(d->pkt);
    if (av_new_packet(d->pkt, n) < 0) return -1;
    memcpy(d->pkt->data, f, (size_t)n);
    r = avcodec_send_packet(d->cc, d->pkt);
    av_packet_unref(d->pkt);
    if (r < 0) { d->errors++; if (d->errors > 50) { dec_flush(d); d->errors = 0; } return -1; }
    r = avcodec_receive_frame(d->cc, fr);
    if (r < 0) return 0;
    ns = fr->nb_samples;
#if LIBAVCODEC_VERSION_MAJOR >= 60
    nc = fr->ch_layout.nb_channels;
#else
    nc = fr->channels;
#endif
    if (nc < 1 || ns <= 0) { av_frame_unref(fr); return 0; }
    if (nc > 2) nc = 2;                       /* 5.1 등은 앞 두 채널만 */
    if (d->pcmCap < ns * nc) {
        free(d->pcm);
        d->pcmCap = ns * nc;
        d->pcm = (short *)malloc(sizeof(short) * (size_t)d->pcmCap);
        if (!d->pcm) { d->pcmCap = 0; av_frame_unref(fr); return -1; }
    }
    for (k = 0; k < nc; k++) {
        const void *src = fr->extended_data[k];
        short *o = d->pcm + k;
        switch (fr->format) {
        case AV_SAMPLE_FMT_S32P:
            for (i = 0; i < ns; i++) o[i * nc] = (short)(((const int *)src)[i] >> 16);
            break;
        case AV_SAMPLE_FMT_S16P:
            for (i = 0; i < ns; i++) o[i * nc] = ((const short *)src)[i];
            break;
        case AV_SAMPLE_FMT_FLTP:
            for (i = 0; i < ns; i++) {
                int v = (int)(((const float *)src)[i] * 32767.0f);
                o[i * nc] = (short)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
            }
            break;
        default:
            av_frame_unref(fr);
            return -1;
        }
    }
    *rate = fr->sample_rate;
    *ch = nc;
    *out = d->pcm;
    d->errors = 0;
    av_frame_unref(fr);
    return ns;
}
