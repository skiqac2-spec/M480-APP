#ifndef M480CAP_PNG_H
#define M480CAP_PNG_H
#include <stddef.h>
void *png_make(const unsigned char *rgb, int w, int h, size_t *len);
void png_free(void *p);
#endif
