#ifndef M480CAP_JPEG_H
#define M480CAP_JPEG_H
/* RGB565 화면 → JPEG. half=1 이면 가로세로 절반. 성공 시 바이트 수, 실패(공간 부족) 0 */
int jpeg_encode565(const unsigned short *src, int sw, int sh, int stride,
                   int half, int quality, unsigned char *out, int cap);
#endif
