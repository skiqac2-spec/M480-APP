/* dec.h - AAC 디코더 (FFmpeg aac_fixed: FPU 없는 ARM 에서도 정수 연산) */
#ifndef M480R_DEC_H
#define M480R_DEC_H

typedef struct Dec Dec;

Dec *dec_new(void);
void dec_free(Dec *d);
void dec_flush(Dec *d);
/* ADTS 프레임 하나 디코딩. 성공하면 프레임 수(채널당 샘플 수), out 은 16bit 인터리브.
 * 0 = 아직 출력 없음, <0 = 오류 */
int  dec_frame(Dec *d, const unsigned char *f, int n, const short **out, int *rate, int *ch);

#endif
