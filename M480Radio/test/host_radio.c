/* host_radio.c - 리눅스에서 엔진 시험: 채널마다 실제로 받아서 디코딩, 소리 크기/끊김 확인
 *   make hosttest && ./hosttest [초] [채널번호...]
 *   첫 채널 소리는 /tmp/m480radio_test.wav 로 저장 */
#include <stdio.h>
#include <math.h>
#include "../src/os.h"
#include "../src/engine.h"

static void wav_header(FILE *f, int rate, int ch, long frames)
{
    long data = frames * ch * 2;
    unsigned char h[44];
    memcpy(h, "RIFF", 4);
    h[4] = (unsigned char)((36 + data)); h[5] = (unsigned char)((36 + data) >> 8); h[6] = (unsigned char)((36 + data) >> 16); h[7] = (unsigned char)((36 + data) >> 24);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16; h[17] = h[18] = h[19] = 0;
    h[20] = 1; h[21] = 0; h[22] = (unsigned char)ch; h[23] = 0;
    h[24] = (unsigned char)rate; h[25] = (unsigned char)(rate >> 8); h[26] = (unsigned char)(rate >> 16); h[27] = 0;
    { long br = rate * ch * 2; h[28] = (unsigned char)br; h[29] = (unsigned char)(br >> 8); h[30] = (unsigned char)(br >> 16); h[31] = 0; }
    h[32] = (unsigned char)(ch * 2); h[33] = 0; h[34] = 16; h[35] = 0;
    memcpy(h + 36, "data", 4);
    h[40] = (unsigned char)data; h[41] = (unsigned char)(data >> 8); h[42] = (unsigned char)(data >> 16); h[43] = (unsigned char)(data >> 24);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
}

int main(int argc, char **argv)
{
    static ChanList cl;
    int secs = argc > 1 ? atoi(argv[1]) : 12, i, k, pass = 0, tested = 0;
    Engine *e = en_new();
    FILE *wav = NULL;
    chan_parse(chan_builtin(), &cl);
    printf("채널 %d개 (목록 판 %d)\n", cl.n, cl.ver);
    for (i = 0; i < cl.n; i++) {
        EnCfg cfg = { 22050, 2, 60, 90, 2500, 200000 };
        EnStatus st;
        short buf[2205 * 2];
        unsigned long t0, firstSound = 0;
        double sum = 0;
        long frames = 0, gaps = 0;
        int want = argc <= 2;
        for (k = 2; k < argc; k++) if (atoi(argv[k]) == i) want = 1;
        if (!want) continue;
        tested++;
        if (!wav) { wav = fopen("/tmp/m480radio_test.wav", "wb"); fseek(wav, 44, SEEK_SET); }
        en_play(e, &cl.ch[i], &cfg);
        t0 = os_ms();
        /* 실제 재생처럼 100ms 마다 2205 프레임 꺼냄 (처음 연결 시간은 따로 셈) */
        while (os_ms() - t0 < (unsigned long)(secs + 8) * 1000) {
            int n = en_read(e, buf, 2205), j;
            en_status(e, &st);
            if (st.state == EN_ERROR) break;
            if (n > 0) {
                if (!firstSound) firstSound = os_ms() - t0;
                for (j = 0; j < n * 2; j++) sum += (double)buf[j] * buf[j];
                frames += n;
                if (wav && tested == 1) fwrite(buf, 2, (size_t)n * 2, wav);
                if (n < 2205) gaps++;
                if (frames >= (long)secs * 22050) break;
            }
            os_sleep(100);
        }
        en_status(e, &st);
        {
            double rms = frames ? sqrt(sum / (frames * 2.0)) : 0;
            int ok = frames >= (long)secs * 22050 * 9 / 10 && rms > 100;
            pass += ok;
            printf("%-2d %-6s %-22s %s  첫소리 %.1fs  들은 %.1fs  RMS %5.0f  %dHz %dch %dkbps  끊김 %d  재연결 %d  부하 %d%%  %s\n",
                   i, cl.ch[i].group, cl.ch[i].name, ok ? "OK " : "실패",
                   firstSound / 1000.0, frames / 22050.0, rms, st.srcRate, st.srcCh, st.kbps,
                   st.underruns, st.retries, st.loadPct, st.msg);
            fflush(stdout);
        }
        en_stop(e);
        if (wav && tested == 1) { wav_header(wav, 22050, 2, frames); fclose(wav); wav = (FILE *)1; }
    }
    en_free(e);
    printf("결과: %d/%d 채널 정상\n", pass, tested);
    return pass == tested ? 0 : 1;
}
